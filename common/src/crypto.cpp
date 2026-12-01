#include "lncomm/crypto.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// bcrypt.h depende de windows.h e precisa vir depois dele.
#include <bcrypt.h>
#elif defined(__linux__)
#include <cerrno>
#include <sys/random.h>
#else
#include <cstdlib>
#endif

namespace lncomm::crypto {
namespace {

std::uint32_t load32le(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16
        | std::uint32_t(p[3]) << 24;
}

void store32le(std::uint8_t* p, std::uint32_t v)
{
    p[0] = std::uint8_t(v);
    p[1] = std::uint8_t(v >> 8);
    p[2] = std::uint8_t(v >> 16);
    p[3] = std::uint8_t(v >> 24);
}

void store64le(std::uint8_t* p, std::uint64_t v)
{
    store32le(p, std::uint32_t(v));
    store32le(p + 4, std::uint32_t(v >> 32));
}

std::uint32_t load32be(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8
        | std::uint32_t(p[3]);
}

void store32be(std::uint8_t* p, std::uint32_t v)
{
    p[0] = std::uint8_t(v >> 24);
    p[1] = std::uint8_t(v >> 16);
    p[2] = std::uint8_t(v >> 8);
    p[3] = std::uint8_t(v);
}

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

class ChaCha20 {
public:
    ChaCha20(const Key& key, const AeadNonce& nonce)
    {
        state_[0] = 0x61707865;
        state_[1] = 0x3320646e;
        state_[2] = 0x79622d32;
        state_[3] = 0x6b206574;
        for (std::size_t i = 0; i < 8; ++i)
            state_[4 + i] = load32le(key.data() + 4 * i);
        state_[12] = 0;
        for (std::size_t i = 0; i < 3; ++i)
            state_[13 + i] = load32le(nonce.data() + 4 * i);
    }

    // Gera o próximo bloco de 64 bytes e avança o contador.
    void nextBlock(std::uint8_t* out)
    {
        auto x = state_;
        for (int round = 0; round < 10; ++round) {
            quarter(x[0], x[4], x[8], x[12]);
            quarter(x[1], x[5], x[9], x[13]);
            quarter(x[2], x[6], x[10], x[14]);
            quarter(x[3], x[7], x[11], x[15]);
            quarter(x[0], x[5], x[10], x[15]);
            quarter(x[1], x[6], x[11], x[12]);
            quarter(x[2], x[7], x[8], x[13]);
            quarter(x[3], x[4], x[9], x[14]);
        }
        for (std::size_t i = 0; i < 16; ++i)
            store32le(out + 4 * i, x[i] + state_[i]);
        ++state_[12];
    }

    void applyKeystream(Bytes in, std::uint8_t* out)
    {
        std::array<std::uint8_t, 64> block;
        for (std::size_t offset = 0; offset < in.size(); offset += block.size()) {
            nextBlock(block.data());
            const std::size_t n = std::min(block.size(), in.size() - offset);
            for (std::size_t i = 0; i < n; ++i)
                out[offset + i] = in[offset + i] ^ block[i];
        }
    }

private:
    static void quarter(std::uint32_t& a, std::uint32_t& b, std::uint32_t& c, std::uint32_t& d)
    {
        a += b; d = std::rotl(d ^ a, 16);
        c += d; b = std::rotl(b ^ c, 12);
        a += b; d = std::rotl(d ^ a, 8);
        c += d; b = std::rotl(b ^ c, 7);
    }

    std::array<std::uint32_t, 16> state_;
};

// Poly1305 com limbs de 26 bits. No AEAD toda a entrada é completada com
// zeros até múltiplos de 16 bytes, portanto só existem blocos inteiros.
class Poly1305 {
public:
    explicit Poly1305(const std::uint8_t* key)
    {
        r_[0] = load32le(key) & 0x3ffffff;
        r_[1] = (load32le(key + 3) >> 2) & 0x3ffff03;
        r_[2] = (load32le(key + 6) >> 4) & 0x3ffc0ff;
        r_[3] = (load32le(key + 9) >> 6) & 0x3f03fff;
        r_[4] = (load32le(key + 12) >> 8) & 0x00fffff;
        for (std::size_t i = 0; i < 4; ++i)
            pad_[i] = load32le(key + 16 + 4 * i);
    }

    void absorbPadded(Bytes data)
    {
        std::size_t offset = 0;
        for (; offset + 16 <= data.size(); offset += 16)
            block(data.data() + offset);
        if (offset < data.size()) {
            std::array<std::uint8_t, 16> last{};
            std::memcpy(last.data(), data.data() + offset, data.size() - offset);
            block(last.data());
        }
    }

    void finish(std::uint8_t* tag)
    {
        auto [h0, h1, h2, h3, h4] = h_;
        std::uint32_t c;

        c = h1 >> 26; h1 &= kMask; h2 += c;
        c = h2 >> 26; h2 &= kMask; h3 += c;
        c = h3 >> 26; h3 &= kMask; h4 += c;
        c = h4 >> 26; h4 &= kMask; h0 += c * 5;
        c = h0 >> 26; h0 &= kMask; h1 += c;

        // g = h - p; usa g se h >= p, sem desvios dependentes de dados.
        std::uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= kMask;
        std::uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= kMask;
        std::uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= kMask;
        std::uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= kMask;
        const std::uint32_t g4 = h4 + c - (1u << 26);

        const std::uint32_t useG = (g4 >> 31) - 1;
        h0 = (h0 & ~useG) | (g0 & useG);
        h1 = (h1 & ~useG) | (g1 & useG);
        h2 = (h2 & ~useG) | (g2 & useG);
        h3 = (h3 & ~useG) | (g3 & useG);
        h4 = (h4 & ~useG) | (g4 & useG);

        const std::array<std::uint32_t, 4> words = {
            h0 | (h1 << 26),
            (h1 >> 6) | (h2 << 20),
            (h2 >> 12) | (h3 << 14),
            (h3 >> 18) | (h4 << 8),
        };
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            carry += std::uint64_t(words[i]) + pad_[i];
            store32le(tag + 4 * i, std::uint32_t(carry));
            carry >>= 32;
        }
    }

private:
    static constexpr std::uint32_t kMask = 0x3ffffff;

    void block(const std::uint8_t* m)
    {
        using u64 = std::uint64_t;
        const u64 r0 = r_[0], r1 = r_[1], r2 = r_[2], r3 = r_[3], r4 = r_[4];
        const u64 s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;

        const u64 h0 = h_[0] + (load32le(m) & kMask);
        const u64 h1 = h_[1] + ((load32le(m + 3) >> 2) & kMask);
        const u64 h2 = h_[2] + ((load32le(m + 6) >> 4) & kMask);
        const u64 h3 = h_[3] + (load32le(m + 9) >> 6);
        const u64 h4 = h_[4] + ((load32le(m + 12) >> 8) | (1u << 24));

        u64 d0 = h0 * r0 + h1 * s4 + h2 * s3 + h3 * s2 + h4 * s1;
        u64 d1 = h0 * r1 + h1 * r0 + h2 * s4 + h3 * s3 + h4 * s2;
        u64 d2 = h0 * r2 + h1 * r1 + h2 * r0 + h3 * s4 + h4 * s3;
        u64 d3 = h0 * r3 + h1 * r2 + h2 * r1 + h3 * r0 + h4 * s4;
        u64 d4 = h0 * r4 + h1 * r3 + h2 * r2 + h3 * r1 + h4 * r0;

        d1 += d0 >> 26;
        d2 += d1 >> 26;
        d3 += d2 >> 26;
        d4 += d3 >> 26;
        const u64 low = (d0 & kMask) + (d4 >> 26) * 5;

        h_[0] = std::uint32_t(low & kMask);
        h_[1] = std::uint32_t((d1 & kMask) + (low >> 26));
        h_[2] = std::uint32_t(d2 & kMask);
        h_[3] = std::uint32_t(d3 & kMask);
        h_[4] = std::uint32_t(d4 & kMask);
    }

    std::array<std::uint32_t, 5> r_;
    std::array<std::uint32_t, 5> h_{};
    std::array<std::uint32_t, 4> pad_;
};

void computeTag(const std::uint8_t* polyKey, Bytes aad, Bytes ciphertext, std::uint8_t* tag)
{
    Poly1305 mac(polyKey);
    mac.absorbPadded(aad);
    mac.absorbPadded(ciphertext);
    std::array<std::uint8_t, 16> lengths;
    store64le(lengths.data(), aad.size());
    store64le(lengths.data() + 8, ciphertext.size());
    mac.absorbPadded(lengths);
    mac.finish(tag);
}

} // namespace

Sha256::Sha256()
    : state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
             0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}
{
}

void Sha256::update(Bytes data)
{
    total_ += data.size();
    while (!data.empty()) {
        const std::size_t n = std::min(buffer_.size() - buffered_, data.size());
        std::memcpy(buffer_.data() + buffered_, data.data(), n);
        buffered_ += n;
        data = data.subspan(n);
        if (buffered_ == buffer_.size()) {
            compress(buffer_.data());
            buffered_ = 0;
        }
    }
}

Digest Sha256::finish()
{
    const std::uint64_t bits = total_ * 8;
    buffer_[buffered_++] = 0x80;
    if (buffered_ > 56) {
        std::fill(buffer_.begin() + std::ptrdiff_t(buffered_), buffer_.end(), std::uint8_t(0));
        compress(buffer_.data());
        buffered_ = 0;
    }
    std::fill(buffer_.begin() + std::ptrdiff_t(buffered_), buffer_.end(), std::uint8_t(0));
    store32be(buffer_.data() + 56, std::uint32_t(bits >> 32));
    store32be(buffer_.data() + 60, std::uint32_t(bits));
    compress(buffer_.data());

    Digest digest;
    for (std::size_t i = 0; i < state_.size(); ++i)
        store32be(digest.data() + 4 * i, state_[i]);
    return digest;
}

void Sha256::compress(const std::uint8_t* block)
{
    std::array<std::uint32_t, 64> w;
    for (std::size_t i = 0; i < 16; ++i)
        w[i] = load32be(block + 4 * i);
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 =
            std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 =
            std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t t1 = h + s1 + ((e & f) ^ (~e & g)) + kSha256K[i] + w[i];
        const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

Digest hmacSha256(Bytes key, std::initializer_list<Bytes> parts)
{
    std::array<std::uint8_t, 64> block{};
    if (key.size() > block.size()) {
        Sha256 keyHash;
        keyHash.update(key);
        const Digest digest = keyHash.finish();
        std::copy(digest.begin(), digest.end(), block.begin());
    } else {
        std::copy(key.begin(), key.end(), block.begin());
    }

    for (auto& byte : block)
        byte ^= 0x36;
    Sha256 inner;
    inner.update(block);
    for (const Bytes part : parts)
        inner.update(part);
    const Digest innerDigest = inner.finish();

    for (auto& byte : block)
        byte ^= 0x36 ^ 0x5c;
    Sha256 outer;
    outer.update(block);
    outer.update(innerDigest);
    return outer.finish();
}

void aeadSeal(const Key& key, const AeadNonce& nonce, Bytes aad, Bytes plaintext,
              std::uint8_t* out)
{
    ChaCha20 cipher(key, nonce);
    std::array<std::uint8_t, 64> polyKey; // bloco 0: só os 32 primeiros bytes são usados
    cipher.nextBlock(polyKey.data());
    cipher.applyKeystream(plaintext, out);
    computeTag(polyKey.data(), aad, Bytes(out, plaintext.size()), out + plaintext.size());
}

bool aeadOpen(const Key& key, const AeadNonce& nonce, Bytes aad, Bytes sealed, std::uint8_t* out)
{
    if (sealed.size() < kTagSize)
        return false;
    const Bytes ciphertext = sealed.first(sealed.size() - kTagSize);

    ChaCha20 cipher(key, nonce);
    std::array<std::uint8_t, 64> polyKey;
    cipher.nextBlock(polyKey.data());

    std::array<std::uint8_t, kTagSize> tag;
    computeTag(polyKey.data(), aad, ciphertext, tag.data());
    if (!constantTimeEqual(tag, sealed.last(kTagSize)))
        return false;

    cipher.applyKeystream(ciphertext, out);
    return true;
}

bool constantTimeEqual(Bytes a, Bytes b)
{
    if (a.size() != b.size())
        return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        diff |= unsigned(a[i] ^ b[i]);
    return diff == 0;
}

void randomBytes(MutableBytes out)
{
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, out.data(), ULONG(out.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)
        == 0) {
        return;
    }
#elif defined(__linux__)
    std::size_t done = 0;
    while (done < out.size()) {
        const ssize_t n = getrandom(out.data() + done, out.size() - done, 0);
        if (n > 0)
            done += std::size_t(n);
        else if (errno != EINTR)
            break;
    }
    if (done == out.size())
        return;
#else
    arc4random_buf(out.data(), out.size());
    return;
#endif
    std::fputs("lncomm: falha no gerador de numeros aleatorios do sistema\n", stderr);
    std::abort();
}

} // namespace lncomm::crypto
