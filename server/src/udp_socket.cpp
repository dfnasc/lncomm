#include "udp_socket.h"

#include <cerrno>
#include <cstring>
#include <stdexcept>

#include <netdb.h>
#include <netinet/in.h>
#include <unistd.h>

namespace lncomm {

bool Endpoint::operator==(const Endpoint& other) const
{
    if (address.ss_family != other.address.ss_family)
        return false;
    if (address.ss_family == AF_INET) {
        const auto& a = reinterpret_cast<const sockaddr_in&>(address);
        const auto& b = reinterpret_cast<const sockaddr_in&>(other.address);
        return a.sin_port == b.sin_port && a.sin_addr.s_addr == b.sin_addr.s_addr;
    }
    if (address.ss_family == AF_INET6) {
        const auto& a = reinterpret_cast<const sockaddr_in6&>(address);
        const auto& b = reinterpret_cast<const sockaddr_in6&>(other.address);
        return a.sin6_port == b.sin6_port && a.sin6_scope_id == b.sin6_scope_id
            && std::memcmp(&a.sin6_addr, &b.sin6_addr, sizeof(a.sin6_addr)) == 0;
    }
    return false;
}

std::string Endpoint::toString() const
{
    char host[NI_MAXHOST];
    char service[NI_MAXSERV];
    if (getnameinfo(reinterpret_cast<const sockaddr*>(&address), length, host, sizeof(host),
                    service, sizeof(service), NI_NUMERICHOST | NI_NUMERICSERV)
        != 0) {
        return "?";
    }
    return "[" + std::string(host) + "]:" + service;
}

UdpSocket::UdpSocket(const std::string& bindAddress, std::uint16_t port)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICSERV;

    addrinfo* list = nullptr;
    const std::string service = std::to_string(port);
    const int status = getaddrinfo(bindAddress.c_str(), service.c_str(), &hints, &list);
    if (status != 0)
        throw std::runtime_error("endereço '" + bindAddress + "' inválido: " + gai_strerror(status));

    int lastError = 0;
    for (const addrinfo* item = list; item != nullptr && fd_ < 0; item = item->ai_next) {
        const int fd = socket(item->ai_family, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            lastError = errno;
            continue;
        }
        if (item->ai_family == AF_INET6) {
            const int off = 0; // "::" também atende IPv4
            setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
        }
        // Absorve rajadas. O kernel limita a net.core.{r,w}mem_max.
        const int bufferSize = 4 * 1024 * 1024;
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &bufferSize, sizeof(bufferSize));
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &bufferSize, sizeof(bufferSize));
        // Marca os pacotes como voz (DSCP EF); best effort.
        const int tos = 0xb8;
        setsockopt(fd, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));
        if (item->ai_family == AF_INET6)
            setsockopt(fd, IPPROTO_IPV6, IPV6_TCLASS, &tos, sizeof(tos));

        if (bind(fd, item->ai_addr, item->ai_addrlen) == 0) {
            fd_ = fd;
        } else {
            lastError = errno;
            close(fd);
        }
    }
    freeaddrinfo(list);
    if (fd_ < 0) {
        throw std::runtime_error("não foi possível abrir " + bindAddress + " porta " + service
                                 + "/udp: " + std::strerror(lastError));
    }

    for (std::size_t i = 0; i < kBatch; ++i) {
        rxVectors_[i] = {rxBuffers_[i].data(), rxBuffers_[i].size()};
        rxHeaders_[i].msg_hdr.msg_iov = &rxVectors_[i];
        rxHeaders_[i].msg_hdr.msg_iovlen = 1;
        rxHeaders_[i].msg_hdr.msg_name = &rxPeers_[i].address;

        txVectors_[i].iov_base = txBuffers_[i].data();
        txHeaders_[i].msg_hdr.msg_iov = &txVectors_[i];
        txHeaders_[i].msg_hdr.msg_iovlen = 1;
        txHeaders_[i].msg_hdr.msg_name = &txPeers_[i].address;
    }
}

UdpSocket::~UdpSocket()
{
    if (fd_ >= 0)
        close(fd_);
}

std::size_t UdpSocket::receiveBatch()
{
    for (auto& header : rxHeaders_)
        header.msg_hdr.msg_namelen = sizeof(sockaddr_storage); // sobrescrito pelo kernel

    for (;;) {
        const int count = recvmmsg(fd_, rxHeaders_.data(), kBatch, MSG_DONTWAIT, nullptr);
        if (count >= 0)
            return std::size_t(count);
        if (errno != EINTR)
            return 0;
    }
}

MutableBytes UdpSocket::txSlot()
{
    if (txCount_ == kBatch)
        flush();
    return txBuffers_[txCount_];
}

void UdpSocket::commit(std::size_t size, const Endpoint& peer)
{
    if (size == 0)
        return;
    txPeers_[txCount_] = peer;
    txVectors_[txCount_].iov_len = size;
    txHeaders_[txCount_].msg_hdr.msg_namelen = peer.length;
    ++txCount_;
}

void UdpSocket::flush()
{
    std::size_t sent = 0;
    while (sent < txCount_) {
        const int count =
            sendmmsg(fd_, txHeaders_.data() + sent, unsigned(txCount_ - sent), MSG_DONTWAIT);
        if (count > 0) {
            sent += std::size_t(count);
        } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS) {
            break; // fila cheia: em áudio ao vivo é melhor descartar que atrasar
        } else if (errno != EINTR) {
            ++sent; // destino inalcançável: ignora só este pacote
        }
    }
    txCount_ = 0;
}

} // namespace lncomm
