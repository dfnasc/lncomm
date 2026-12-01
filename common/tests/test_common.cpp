#include "lncomm/adpcm.h"
#include "lncomm/crypto.h"
#include "lncomm/protocol.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using namespace lncomm;

namespace {

int failures = 0;

void check(bool condition, const char* name)
{
    std::printf("%s %s\n", condition ? "[ ok ]" : "[FAIL]", name);
    if (!condition)
        ++failures;
}

Bytes asBytes(std::string_view text)
{
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

std::string toHex(Bytes data)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const auto byte : data) {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

void testHash()
{
    crypto::Sha256 sha; // FIPS 180-4
    sha.update(asBytes("abc"));
    check(toHex(sha.finish())
              == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "SHA-256 (FIPS 180-4)");

    // RFC 4231, caso 2; a mensagem é dividida para exercitar "parts".
    const auto mac = crypto::hmacSha256(
        asBytes("Jefe"), {asBytes("what do ya want "), asBytes("for nothing?")});
    check(toHex(mac) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
          "HMAC-SHA-256 (RFC 4231)");
}

void testAead()
{
    // RFC 8439, seção 2.8.2
    Key key;
    for (std::size_t i = 0; i < key.size(); ++i)
        key[i] = std::uint8_t(0x80 + i);
    const crypto::AeadNonce nonce = {0x07, 0, 0, 0, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47};
    const std::array<std::uint8_t, 12> aad = {0x50, 0x51, 0x52, 0x53, 0xc0, 0xc1,
                                              0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7};
    const std::string_view text =
        "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the "
        "future, sunscreen would be it.";

    std::vector<std::uint8_t> sealed(text.size() + crypto::kTagSize);
    crypto::aeadSeal(key, nonce, aad, asBytes(text), sealed.data());
    check(toHex(Bytes(sealed).first(16)) == "d31a8d34648e60db7b86afbc53ef7ec2",
          "ChaCha20 (RFC 8439)");
    check(toHex(Bytes(sealed).last(16)) == "1ae10b594f09e26a7e902ecbd0600691",
          "Poly1305 (RFC 8439)");

    std::vector<std::uint8_t> opened(text.size());
    check(crypto::aeadOpen(key, nonce, aad, sealed, opened.data())
              && std::string(opened.begin(), opened.end()) == text,
          "AEAD abre o que cifrou");
    sealed[3] ^= 1;
    check(!crypto::aeadOpen(key, nonce, aad, sealed, opened.data()), "AEAD rejeita adulteracao");
}

void testSecureLink()
{
    const auto secrets = deriveAccessSecrets("uma-chave-de-teste-qualquer");
    const auto other = deriveAccessSecrets("outra-chave-de-teste-qualquer");
    check(secrets.id != other.id, "chaves diferentes geram ids diferentes");

    HandshakeNonce clientNonce;
    HandshakeNonce serverNonce;
    crypto::randomBytes(clientNonce);
    crypto::randomBytes(serverNonce);
    const auto keys = deriveSessionKeys(secrets.session, clientNonce, serverNonce);
    SecureLink client(7, keys.clientToServer, keys.serverToClient);
    SecureLink server(7, keys.serverToClient, keys.clientToServer);

    std::vector<std::vector<std::uint8_t>> packets;
    for (int i = 0; i < 100; ++i) {
        std::vector<std::uint8_t> packet(kMaxPacket);
        const std::uint8_t payload[] = {std::uint8_t(i)};
        packet.resize(client.seal(PacketType::Audio, payload, packet));
        packets.push_back(std::move(packet));
    }

    std::array<std::uint8_t, kMaxPacket> buffer;
    const auto first = server.open(packets[1], buffer);
    check(first && first->type == PacketType::Audio && first->payload.size() == 1
              && first->payload[0] == 1,
          "SecureLink entrega o conteudo");
    check(!server.open(packets[1], buffer), "SecureLink rejeita repeticao");
    check(server.open(packets[0], buffer).has_value(), "SecureLink aceita fora de ordem");
    check(!server.open(packets[0], buffer), "SecureLink rejeita repeticao fora de ordem");

    auto tampered = packets[99];
    tampered[2] = std::uint8_t(PacketType::Bye);
    check(!server.open(tampered, buffer), "SecureLink autentica o cabecalho");
    check(server.open(packets[99], buffer).has_value(), "pacote forjado nao avanca a janela");
    check(!server.open(packets[10], buffer), "SecureLink rejeita pacote antigo demais");
    check(!client.open(packets[50], buffer), "SecureLink rejeita reflexao");
}

void testHandshakeMac()
{
    const auto secrets = deriveAccessSecrets("uma-chave-de-teste-qualquer");
    std::array<std::uint8_t, 64> buffer;
    Writer writer(buffer);
    writer.header(PacketType::Hello);
    writer.bytes(secrets.id);
    appendMac(writer, secrets.auth);
    check(writer.ok() && verifyMac(writer.written(), secrets.auth), "MAC do handshake valido");
    buffer[5] ^= 1;
    check(!verifyMac(writer.written(), secrets.auth), "MAC do handshake detecta alteracao");
}

void testPages()
{
    std::vector<std::vector<std::uint8_t>> entries;
    std::vector<std::uint8_t> expected;
    for (int i = 0; i < 200; ++i) {
        entries.emplace_back(40, std::uint8_t(i));
        expected.insert(expected.end(), entries.back().begin(), entries.back().end());
    }
    const auto pages = buildPages(5, 3, entries);
    check(pages.size() > 1, "lista longa gera varias paginas");

    PageAssembler assembler;
    std::optional<PagedList> result;
    bool early = false;
    for (std::size_t i = pages.size(); i-- > 0;) { // ordem invertida
        check(pages[i].size() <= kMaxPayload, "pagina respeita o limite");
        result = assembler.add(pages[i]);
        early |= result.has_value() && i != 0;
    }
    check(!early && result && result->body == expected && result->revision == 5
              && result->scope == 3,
          "lista remontada fora de ordem");
    check(!assembler.add(buildPages(4, 3, {})[0]), "revisao antiga e ignorada");
    const auto empty = assembler.add(buildPages(6, 3, {})[0]);
    check(empty && empty->body.empty(), "lista vazia e valida");

    const std::uint8_t truncated[] = {1, 2, 3};
    check(!assembler.add(truncated), "pagina truncada e rejeitada");
}

void testReader()
{
    const std::uint8_t data[] = {10, 'a', 'b'};
    Reader reader(data);
    check(reader.str8().empty() && !reader.ok(), "Reader nao ultrapassa o buffer");
}

void testAdpcm()
{
    AdpcmEncoder encoder;
    double signal = 0;
    double noise = 0;
    for (int frame = 0; frame < 20; ++frame) {
        PcmFrame pcm;
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            const double t = double(std::size_t(frame) * pcm.size() + i) / kSampleRate;
            pcm[i] = std::int16_t(12000 * std::sin(2 * 3.14159265358979 * 440 * t));
        }
        PcmFrame decoded;
        // Cada quadro é decodificado isoladamente, como após perda de pacotes.
        if (!adpcmDecode(encoder.encode(pcm), decoded)) {
            check(false, "ADPCM decodifica");
            return;
        }
        if (frame == 0)
            continue; // adaptação inicial do passo
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            signal += double(pcm[i]) * pcm[i];
            noise += std::pow(double(pcm[i]) - decoded[i], 2);
        }
    }
    check(10 * std::log10(signal / (noise + 1e-9)) > 20, "ADPCM com SNR acima de 20 dB");

    AdpcmFrame invalid{};
    invalid[2] = 89;
    PcmFrame out;
    check(!adpcmDecode(invalid, out), "ADPCM rejeita indice invalido");
    check(encoder.encode(out)[3] == 0, "ADPCM comum usa sempre o preditor IMA");
}

// SNR de um sinal com várias frequências. Cada quadro é decodificado
// isoladamente. Retorna -1 se a decodificação falhar.
double adaptiveSnr(int sampleRate, bool adaptive)
{
    const std::size_t count = std::size_t(sampleRate / 50);
    AdpcmEncoder encoder;
    std::vector<std::int16_t> pcm(count);
    std::vector<std::int16_t> decoded(count);
    std::vector<std::uint8_t> data(adpcmSize(count));
    double signal = 0;
    double noise = 0;
    for (int frame = 0; frame < 50; ++frame) {
        for (std::size_t i = 0; i < count; ++i) {
            const double t = double(std::size_t(frame) * count + i) / sampleRate;
            const double phase = 2 * 3.14159265358979 * t;
            pcm[i] = std::int16_t(6000 * std::sin(220 * phase) + 5000 * std::sin(900 * phase)
                                  + 2000 * std::sin(2300 * phase));
        }
        if (adaptive) {
            encoder.encodeAdaptive(pcm, data);
        } else {
            PcmFrame full{};
            std::copy(pcm.begin(), pcm.end(), full.begin());
            const AdpcmFrame encoded = encoder.encode(full);
            std::copy_n(encoded.begin(), data.size(), data.begin());
        }
        if (!adpcmDecode(data, decoded))
            return -1;
        if (frame == 0)
            continue;
        for (std::size_t i = 0; i < count; ++i) {
            signal += double(pcm[i]) * pcm[i];
            noise += std::pow(double(pcm[i]) - decoded[i], 2);
        }
    }
    return 10 * std::log10(signal / (noise + 1e-9));
}

void testAdaptiveAdpcm()
{
    check(adpcmSize(160) == 84 && adpcmSize(240) == 124 && adpcmSize(320) == kAdpcmFrameSize,
          "ADPCM com o tamanho esperado em cada taxa");
    check(adaptiveSnr(8000, true) > adaptiveSnr(8000, false) + 3,
          "ADPCM adaptativo reduz o ruido em 8 kHz");
    check(adaptiveSnr(12000, true) > 20, "ADPCM adaptativo em 12 kHz");

    // Extremos não podem estourar, com qualquer preditor recebido da rede.
    std::vector<std::int16_t> pcm(160);
    for (std::size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = (i / 3) % 2 ? 32767 : -32768;
    std::vector<std::uint8_t> data(adpcmSize(pcm.size()));
    AdpcmEncoder encoder;
    encoder.encodeAdaptive(pcm, data);
    bool decoded = true;
    for (int predictor = 0; predictor < 256; ++predictor) {
        data[3] = std::uint8_t(predictor);
        decoded = decoded && adpcmDecode(data, pcm);
    }
    check(decoded, "ADPCM aceita todos os preditores");

    pcm.resize(240);
    check(!adpcmDecode(data, pcm), "ADPCM rejeita tamanho de outra taxa");
}

} // namespace

int main()
{
    testHash();
    testAead();
    testSecureLink();
    testHandshakeMac();
    testPages();
    testReader();
    testAdpcm();
    testAdaptiveAdpcm();
    std::printf("\n%d falha(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
