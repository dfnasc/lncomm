#include "lncomm/protocol.h"

#include <algorithm>

namespace lncomm {
namespace {

constexpr std::size_t kPageHeaderSize = 8;

Bytes asBytes(std::string_view text)
{
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

crypto::AeadNonce makeNonce(std::uint64_t counter)
{
    crypto::AeadNonce nonce{};
    for (std::size_t i = 0; i < 8; ++i)
        nonce[4 + i] = std::uint8_t(counter >> (8 * i));
    return nonce;
}

} // namespace

void Writer::integer(std::uint64_t v, std::size_t width)
{
    if (!ok_ || buffer_.size() - pos_ < width) {
        ok_ = false;
        return;
    }
    for (std::size_t i = 0; i < width; ++i)
        buffer_[pos_++] = std::uint8_t(v >> (8 * i));
}

void Writer::bytes(Bytes data)
{
    if (!ok_ || buffer_.size() - pos_ < data.size()) {
        ok_ = false;
        return;
    }
    std::copy(data.begin(), data.end(), buffer_.begin() + std::ptrdiff_t(pos_));
    pos_ += data.size();
}

void Writer::str8(std::string_view text)
{
    if (text.size() > 255) {
        ok_ = false;
        return;
    }
    u8(std::uint8_t(text.size()));
    bytes(asBytes(text));
}

void Writer::header(PacketType type)
{
    u8(kMagic);
    u8(kVersion);
    u8(std::uint8_t(type));
    u8(0);
}

std::uint64_t Reader::integer(std::size_t width)
{
    const Bytes src = bytes(width);
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < src.size(); ++i)
        v |= std::uint64_t(src[i]) << (8 * i);
    return v;
}

Bytes Reader::bytes(std::size_t count)
{
    if (!ok_ || data_.size() < count) {
        ok_ = false;
        return {};
    }
    const Bytes out = data_.first(count);
    data_ = data_.subspan(count);
    return out;
}

std::string Reader::str8()
{
    const Bytes src = bytes(u8());
    return std::string(src.begin(), src.end());
}

std::optional<PacketType> packetType(Bytes packet)
{
    if (packet.size() < kPlainHeaderSize || packet[0] != kMagic || packet[1] != kVersion)
        return std::nullopt;
    return PacketType(packet[2]);
}

AccessSecrets deriveAccessSecrets(std::string_view accessKey)
{
    const Key root =
        crypto::hmacSha256(asBytes("lncomm v1 access key"), {asBytes(accessKey)});

    AccessSecrets secrets;
    const crypto::Digest id = crypto::hmacSha256(root, {asBytes("id")});
    std::copy_n(id.begin(), secrets.id.size(), secrets.id.begin());
    secrets.auth = crypto::hmacSha256(root, {asBytes("auth")});
    secrets.session = crypto::hmacSha256(root, {asBytes("session")});
    return secrets;
}

SessionKeys deriveSessionKeys(const Key& sessionRoot, const HandshakeNonce& clientNonce,
                              const HandshakeNonce& serverNonce)
{
    return {
        crypto::hmacSha256(sessionRoot, {asBytes("c2s"), clientNonce, serverNonce}),
        crypto::hmacSha256(sessionRoot, {asBytes("s2c"), clientNonce, serverNonce}),
    };
}

HandshakeMac handshakeMac(const Key& authKey, Bytes message)
{
    const crypto::Digest digest = crypto::hmacSha256(authKey, {message});
    HandshakeMac mac;
    std::copy_n(digest.begin(), mac.size(), mac.begin());
    return mac;
}

void appendMac(Writer& writer, const Key& authKey)
{
    const HandshakeMac mac = handshakeMac(authKey, writer.written());
    writer.bytes(mac);
}

bool verifyMac(Bytes packet, const Key& authKey)
{
    if (packet.size() < kHandshakeMacSize)
        return false;
    const HandshakeMac expected =
        handshakeMac(authKey, packet.first(packet.size() - kHandshakeMacSize));
    return crypto::constantTimeEqual(expected, packet.last(kHandshakeMacSize));
}

SecureLink::SecureLink(std::uint32_t sessionId, const Key& txKey, const Key& rxKey)
    : sessionId_(sessionId), txKey_(txKey), rxKey_(rxKey)
{
}

std::size_t SecureLink::seal(PacketType type, Bytes payload, MutableBytes out)
{
    const std::size_t total = payload.size() + kSecureOverhead;
    if (payload.size() > kMaxPayload || out.size() < total)
        return 0;

    const std::uint64_t counter = ++txCounter_;
    Writer header(out.first(kSecureHeaderSize));
    header.header(type);
    header.u32(sessionId_);
    header.u64(counter);

    crypto::aeadSeal(txKey_, makeNonce(counter), header.written(), payload,
                     out.data() + kSecureHeaderSize);
    return total;
}

std::optional<SecureLink::Message> SecureLink::open(Bytes packet, MutableBytes out)
{
    const auto type = packetType(packet);
    if (!type || packet.size() < kSecureOverhead || packet.size() > kMaxPacket
        || out.size() < packet.size() - kSecureOverhead) {
        return std::nullopt;
    }

    Reader reader(packet.subspan(kPlainHeaderSize));
    const std::uint32_t id = reader.u32();
    const std::uint64_t counter = reader.u64();
    if (id != sessionId_ || isReplay(counter))
        return std::nullopt;

    if (!crypto::aeadOpen(rxKey_, makeNonce(counter), packet.first(kSecureHeaderSize),
                          packet.subspan(kSecureHeaderSize), out.data())) {
        return std::nullopt;
    }

    // Só altera a janela depois que o pacote foi autenticado.
    markReceived(counter);
    return Message{*type, counter, out.first(packet.size() - kSecureOverhead)};
}

std::optional<std::uint32_t> SecureLink::peekSessionId(Bytes packet)
{
    if (packet.size() < kSecureOverhead)
        return std::nullopt;
    return Reader(packet.subspan(kPlainHeaderSize)).u32();
}

bool SecureLink::isReplay(std::uint64_t counter) const
{
    if (counter == 0)
        return true;
    if (counter > rxHighest_)
        return false;
    const std::uint64_t age = rxHighest_ - counter;
    return age >= 64 || ((rxWindow_ >> age) & 1) != 0;
}

void SecureLink::markReceived(std::uint64_t counter)
{
    if (counter > rxHighest_) {
        const std::uint64_t shift = counter - rxHighest_;
        rxWindow_ = shift >= 64 ? 0 : rxWindow_ << shift;
        rxWindow_ |= 1;
        rxHighest_ = counter;
    } else {
        rxWindow_ |= std::uint64_t(1) << (rxHighest_ - counter);
    }
}

std::vector<std::vector<std::uint8_t>>
buildPages(std::uint32_t revision, std::uint16_t scope,
           const std::vector<std::vector<std::uint8_t>>& entries)
{
    std::vector<std::vector<std::uint8_t>> bodies(1);
    for (const auto& entry : entries) {
        if (kPageHeaderSize + bodies.back().size() + entry.size() > kMaxPayload) {
            if (bodies.size() == 255)
                break; // limite do protocolo: dezenas de milhares de nomes
            bodies.emplace_back();
        }
        bodies.back().insert(bodies.back().end(), entry.begin(), entry.end());
    }

    std::vector<std::vector<std::uint8_t>> pages;
    pages.reserve(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        std::vector<std::uint8_t> page(kPageHeaderSize + bodies[i].size());
        Writer writer(page);
        writer.u32(revision);
        writer.u16(scope);
        writer.u8(std::uint8_t(i));
        writer.u8(std::uint8_t(bodies.size()));
        writer.bytes(bodies[i]);
        pages.push_back(std::move(page));
    }
    return pages;
}

std::optional<PagedList> PageAssembler::add(Bytes payload)
{
    Reader reader(payload);
    const std::uint32_t revision = reader.u32();
    const std::uint16_t scope = reader.u16();
    const std::uint8_t index = reader.u8();
    const std::uint8_t total = reader.u8();
    if (!reader.ok() || total == 0 || index >= total)
        return std::nullopt;

    if (pages_.size() != total || scope != scope_ || revision != revision_) {
        if (!pages_.empty() && scope == scope_ && revision < revision_)
            return std::nullopt; // página atrasada de uma revisão antiga
        revision_ = revision;
        scope_ = scope;
        pages_.assign(total, std::nullopt);
    }

    const Bytes body = reader.rest();
    pages_[index] = std::vector<std::uint8_t>(body.begin(), body.end());
    if (!std::all_of(pages_.begin(), pages_.end(), [](const auto& p) { return p.has_value(); }))
        return std::nullopt;

    PagedList list{revision_, scope_, {}};
    for (const auto& page : pages_)
        list.body.insert(list.body.end(), page->begin(), page->end());
    return list;
}

void PageAssembler::reset()
{
    revision_ = 0;
    scope_ = 0;
    pages_.clear();
}

} // namespace lncomm
