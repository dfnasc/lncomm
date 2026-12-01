// Primitivas criptográficas usadas pelo protocolo:
//   - ChaCha20-Poly1305 (RFC 8439): cifra + autenticação dos pacotes
//   - SHA-256 / HMAC-SHA-256: derivação de chaves e autenticação do handshake
// São algoritmos padronizados, rápidos mesmo sem aceleração por hardware, e
// verificados com os vetores de teste oficiais em tests/test_common.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>

namespace lncomm::crypto {

using Bytes = std::span<const std::uint8_t>;
using MutableBytes = std::span<std::uint8_t>;
using Key = std::array<std::uint8_t, 32>;
using Digest = std::array<std::uint8_t, 32>;
using AeadNonce = std::array<std::uint8_t, 12>;

inline constexpr std::size_t kTagSize = 16;

class Sha256 {
public:
    Sha256();
    void update(Bytes data);
    Digest finish();

private:
    void compress(const std::uint8_t* block);

    std::array<std::uint32_t, 8> state_;
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t total_ = 0;
};

// HMAC sobre a concatenação de "parts".
Digest hmacSha256(Bytes key, std::initializer_list<Bytes> parts);

// Escreve plaintext.size() + kTagSize bytes em "out".
void aeadSeal(const Key& key, const AeadNonce& nonce, Bytes aad, Bytes plaintext,
              std::uint8_t* out);

// "sealed" = texto cifrado + tag. Só escreve em "out" se a tag for válida.
[[nodiscard]] bool aeadOpen(const Key& key, const AeadNonce& nonce, Bytes aad, Bytes sealed,
                            std::uint8_t* out);

[[nodiscard]] bool constantTimeEqual(Bytes a, Bytes b);

// Bytes aleatórios do sistema operacional. Encerra o processo se o gerador
// falhar, pois não há como continuar de forma segura.
void randomBytes(MutableBytes out);

} // namespace lncomm::crypto
