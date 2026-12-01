#pragma once

#include "lncomm/protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include <sys/socket.h>

namespace lncomm {

struct Endpoint {
    sockaddr_storage address{};
    socklen_t length = 0;

    bool operator==(const Endpoint& other) const;
    std::string toString() const;
};

// Socket UDP não bloqueante com entrada e saída em lote: uma única chamada de
// sistema recebe ou distribui até kBatch pacotes.
class UdpSocket {
public:
    static constexpr std::size_t kBatch = 64;

    // Lança std::runtime_error se não conseguir abrir o endereço.
    UdpSocket(const std::string& bindAddress, std::uint16_t port);
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    int fd() const { return fd_; }

    // Recebe um lote e chama fn(Bytes, const Endpoint&) para cada pacote.
    // Retorna a quantidade de pacotes lidos (0 = nada disponível).
    template <typename Fn>
    std::size_t receive(Fn&& fn)
    {
        const std::size_t count = receiveBatch();
        for (std::size_t i = 0; i < count; ++i) {
            if (rxHeaders_[i].msg_hdr.msg_flags & MSG_TRUNC)
                continue; // maior que qualquer pacote válido
            rxPeers_[i].length = rxHeaders_[i].msg_hdr.msg_namelen;
            fn(Bytes(rxBuffers_[i].data(), rxHeaders_[i].msg_len), rxPeers_[i]);
        }
        return count;
    }

    // Uso: escreve o pacote em txSlot() e o confirma com commit().
    // Os pacotes são enviados quando o lote enche ou em flush().
    MutableBytes txSlot();
    void commit(std::size_t size, const Endpoint& peer);
    void flush();

private:
    using Buffer = std::array<std::uint8_t, kMaxPacket>;

    std::size_t receiveBatch();

    int fd_ = -1;

    std::array<Buffer, kBatch> rxBuffers_;
    std::array<Endpoint, kBatch> rxPeers_;
    std::array<iovec, kBatch> rxVectors_{};
    std::array<mmsghdr, kBatch> rxHeaders_{};

    std::array<Buffer, kBatch> txBuffers_;
    std::array<Endpoint, kBatch> txPeers_;
    std::array<iovec, kBatch> txVectors_{};
    std::array<mmsghdr, kBatch> txHeaders_{};
    std::size_t txCount_ = 0;
};

} // namespace lncomm
