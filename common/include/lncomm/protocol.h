// Protocolo UDP compartilhado entre servidor e cliente.
// Todos os inteiros trafegam em little-endian. Visão geral:
//
//   C -> S  Hello      hdr | keyId | clientNonce | padding(16) | mac
//   S -> C  Challenge  hdr | clientNonce | serverNonce | mac
//   C -> S  Auth       hdr | keyId | clientNonce | serverNonce | mac
//   S -> C  Welcome    (primeiro pacote cifrado da sessão)
//   S -> C  Reject     hdr | clientNonce | motivo   (sem autenticação: só um aviso)
//
// Depois disso, todos os pacotes são cifrados:
//   hdr(4) | sessionId(4) | counter(8) | ChaCha20-Poly1305(payload) | tag(16)
// O cabeçalho de 16 bytes é autenticado (AAD). Overhead total: 32 bytes.
//
// A chave de acesso nunca trafega: o cliente prova que a possui via HMAC, e
// cada sessão usa chaves próprias (uma por direção) derivadas dos dois nonces.
#pragma once

#include "lncomm/crypto.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lncomm {

using crypto::Bytes;
using crypto::Key;
using crypto::MutableBytes;

inline constexpr std::uint8_t kMagic = 0xA7;
inline constexpr std::uint8_t kVersion = 1;

inline constexpr std::uint16_t kDefaultPort = 45000;
inline constexpr std::size_t kMinAccessKeyLength = 16;
inline constexpr std::size_t kMaxNameLength = 64; // bytes em UTF-8

inline constexpr std::size_t kMaxPacket = 1400; // evita fragmentação IP
inline constexpr std::size_t kPlainHeaderSize = 4;
inline constexpr std::size_t kSecureHeaderSize = 16;
inline constexpr std::size_t kSecureOverhead = kSecureHeaderSize + crypto::kTagSize;
inline constexpr std::size_t kMaxPayload = kMaxPacket - kSecureOverhead;

inline constexpr int kKeepAliveIntervalMs = 1000;
inline constexpr int kClientTimeoutMs = 5000;  // cliente desiste do servidor
inline constexpr int kSessionTimeoutMs = 8000; // servidor descarta o cliente

// Áudio: PCM mono de 16 bits a 16 kHz, quadros de 20 ms. A voz pode ser
// transmitida com uma taxa menor, indicada pelo codec.
inline constexpr int kSampleRate = 16000;
inline constexpr std::size_t kFrameSamples = 320;

enum class PacketType : std::uint8_t {
    Hello = 1,
    Challenge = 2,
    Auth = 3,
    Reject = 4,

    Welcome = 16,   // S->C  userId u16 | admin u8 | nome str8
    KeepAlive = 17, // C->S  canal u16 | rosterRev u32 | channelsRev u32
    Pong = 18,      // S->C  (vazio)
    Channels = 19,  // S->C  página de: id u16 | nome str8
    Roster = 20,    // S->C  página de: userId u16 | admin u8 | nome str8
    Audio = 21,     // C->S  canal u16 | AudioHeader | dados
                    // S->C  canal u16 | userId u16 | AudioHeader | dados
    Bye = 22,       // C->S  (vazio)
    Kick = 23,      // S->C  KickReason u8
};

enum class RejectReason : std::uint8_t { UnknownKey = 1 };
enum class KickReason : std::uint8_t { Replaced = 1, Revoked = 2, Shutdown = 3 };

// Codecs. O servidor repassa o áudio sem interpretá-lo, e os clientes ignoram os
// que não conhecem. Só o primeiro é entendido por todas as versões.
inline constexpr std::uint8_t kCodecImaAdpcm = 1;        // 16 kHz
inline constexpr std::uint8_t kCodecAdaptiveAdpcm8k = 2; // 8 kHz
inline constexpr std::uint8_t kCodecAdaptiveAdpcm12k = 3; // 12 kHz
inline constexpr std::uint8_t kAudioFlagLast = 0x01; // último quadro da transmissão
inline constexpr std::size_t kAudioHeaderSize = 6;   // seq u32 | flags u8 | codec u8
inline constexpr std::size_t kMaxAudioData = 1024;

inline constexpr std::size_t kHandshakeMacSize = 16;
inline constexpr std::size_t kHelloPadding = 16; // resposta nunca maior que o pedido
using KeyId = std::array<std::uint8_t, 8>;
using HandshakeNonce = std::array<std::uint8_t, 16>;
using HandshakeMac = std::array<std::uint8_t, kHandshakeMacSize>;

inline constexpr std::size_t kHelloSize = kPlainHeaderSize + 8 + 16 + kHelloPadding + 16;
inline constexpr std::size_t kChallengeSize = kPlainHeaderSize + 16 + 16 + 16;
inline constexpr std::size_t kAuthSize = kPlainHeaderSize + 8 + 16 + 16 + 16;
inline constexpr std::size_t kRejectSize = kPlainHeaderSize + 16 + 1;

// ---------------------------------------------------------------------------
// Serialização com verificação de limites

class Writer {
public:
    explicit Writer(MutableBytes buffer) : buffer_(buffer) {}

    void u8(std::uint8_t v) { integer(v, 1); }
    void u16(std::uint16_t v) { integer(v, 2); }
    void u32(std::uint32_t v) { integer(v, 4); }
    void u64(std::uint64_t v) { integer(v, 8); }
    void bytes(Bytes data);
    void str8(std::string_view text); // tamanho em u8 + bytes
    void header(PacketType type);     // cabeçalho comum de 4 bytes

    bool ok() const { return ok_; }
    std::size_t size() const { return pos_; }
    Bytes written() const { return buffer_.first(pos_); }

private:
    void integer(std::uint64_t v, std::size_t width);

    MutableBytes buffer_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

class Reader {
public:
    explicit Reader(Bytes data) : data_(data) {}

    std::uint8_t u8() { return std::uint8_t(integer(1)); }
    std::uint16_t u16() { return std::uint16_t(integer(2)); }
    std::uint32_t u32() { return std::uint32_t(integer(4)); }
    std::uint64_t u64() { return integer(8); }
    Bytes bytes(std::size_t count);
    std::string str8();
    Bytes rest() { return bytes(data_.size()); }

    template <std::size_t N>
    std::array<std::uint8_t, N> array()
    {
        std::array<std::uint8_t, N> out{};
        const Bytes src = bytes(N);
        for (std::size_t i = 0; i < src.size(); ++i)
            out[i] = src[i];
        return out;
    }

    bool ok() const { return ok_; }
    bool atEnd() const { return data_.empty(); }

private:
    std::uint64_t integer(std::size_t width);

    Bytes data_;
    bool ok_ = true;
};

// Retorna o tipo se o cabeçalho comum (magic/versão) for válido.
std::optional<PacketType> packetType(Bytes packet);

// ---------------------------------------------------------------------------
// Derivação de chaves e handshake

struct AccessSecrets {
    KeyId id{};    // identifica o usuário sem revelar a chave
    Key auth{};    // autentica o handshake
    Key session{}; // raiz das chaves de sessão
};

struct SessionKeys {
    Key clientToServer{};
    Key serverToClient{};
};

AccessSecrets deriveAccessSecrets(std::string_view accessKey);
SessionKeys deriveSessionKeys(const Key& sessionRoot, const HandshakeNonce& clientNonce,
                              const HandshakeNonce& serverNonce);

HandshakeMac handshakeMac(const Key& authKey, Bytes message);

// Acrescenta o MAC de tudo que já foi escrito em "writer".
void appendMac(Writer& writer, const Key& authKey);
// Confere o MAC nos últimos 16 bytes do pacote.
[[nodiscard]] bool verifyMac(Bytes packet, const Key& authKey);

// ---------------------------------------------------------------------------
// Canal cifrado de uma sessão (um por ponta)

class SecureLink {
public:
    struct Message {
        PacketType type;
        std::uint64_t counter;
        Bytes payload; // aponta para o buffer passado em open()
    };

    SecureLink(std::uint32_t sessionId, const Key& txKey, const Key& rxKey);

    std::uint32_t sessionId() const { return sessionId_; }

    // Retorna o tamanho do pacote, ou 0 se não couber em "out".
    std::size_t seal(PacketType type, Bytes payload, MutableBytes out);

    // Decifra, autentica e rejeita pacotes repetidos (janela de 64 pacotes).
    std::optional<Message> open(Bytes packet, MutableBytes out);

    // Lê o sessionId sem autenticar; serve apenas para localizar a sessão.
    static std::optional<std::uint32_t> peekSessionId(Bytes packet);

private:
    bool isReplay(std::uint64_t counter) const;
    void markReceived(std::uint64_t counter);

    std::uint32_t sessionId_;
    Key txKey_;
    Key rxKey_;
    std::uint64_t txCounter_ = 0;
    std::uint64_t rxHighest_ = 0; // contadores começam em 1
    std::uint64_t rxWindow_ = 0;
};

// ---------------------------------------------------------------------------
// Listas paginadas (canais e participantes), para caber sempre em kMaxPacket.
// Página: rev u32 | escopo u16 | índice u8 | total u8 | entradas...
// O escopo é o id do canal no Roster e 0 em Channels.

std::vector<std::vector<std::uint8_t>>
buildPages(std::uint32_t revision, std::uint16_t scope,
           const std::vector<std::vector<std::uint8_t>>& entries);

struct PagedList {
    std::uint32_t revision = 0;
    std::uint16_t scope = 0;
    std::vector<std::uint8_t> body;
};

class PageAssembler {
public:
    // Retorna a lista quando todas as páginas da mesma revisão chegarem.
    std::optional<PagedList> add(Bytes payload);
    void reset();

private:
    std::uint32_t revision_ = 0;
    std::uint16_t scope_ = 0;
    std::vector<std::optional<std::vector<std::uint8_t>>> pages_;
};

} // namespace lncomm
