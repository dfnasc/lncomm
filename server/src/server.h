#pragma once

#include "config.h"
#include "udp_socket.h"

#include "lncomm/protocol.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace lncomm {

// Servidor de thread única: um laço epoll atende o socket UDP, os sinais
// (SIGTERM/SIGINT encerram, SIGHUP recarrega) e um timer de manutenção.
class Server {
public:
    Server(std::filesystem::path configPath, const Config& config);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Requer SIGTERM, SIGINT e SIGHUP já bloqueados no processo.
    // Retorna após um pedido de encerramento.
    void run();

private:
    using Clock = std::chrono::steady_clock;

    struct User {
        std::string name;
        AccessSecrets secrets;
        bool admin = false;
        std::unordered_set<std::uint16_t> channels;
    };

    struct PendingHandshake {
        Endpoint peer;
        HandshakeNonce clientNonce{};
        HandshakeNonce serverNonce{};
        Clock::time_point expires;
    };

    struct Session {
        std::uint16_t userId;
        KeyId keyId; // detecta troca de chave ao recarregar a configuração
        Endpoint peer;
        HandshakeNonce clientNonce;
        HandshakeNonce serverNonce;
        SecureLink link;
        Clock::time_point lastSeen;
        std::uint16_t channel = 0; // 0 = nenhum
        std::uint64_t lastSelection = 0;
        int audioBudget = 0;
    };

    void applyConfig(const Config& config);
    void reload();
    void onTimer();

    void onDatagram(Bytes packet, const Endpoint& from);
    void onHello(Bytes packet, const Endpoint& from);
    void onAuth(Bytes packet, const Endpoint& from);
    void onSecure(Bytes packet, const Endpoint& from);
    void onKeepAlive(Session& session, std::uint64_t counter, Bytes payload);
    void onAudio(Session& session, std::uint64_t counter, Bytes payload);

    void createSession(std::uint16_t userId, const PendingHandshake& handshake);
    void removeSession(std::uint32_t sessionId, const char* reason);
    void kick(Session& session, KickReason reason);

    bool canAccess(const Session& session, std::uint16_t channel) const;
    // Aplica a seleção de canal mais recente, ignorando pacotes atrasados.
    // Retorna true se o canal mudou (a lista de participantes já foi enviada).
    bool selectChannel(Session& session, std::uint64_t counter, std::uint16_t channel);
    bool moveToChannel(Session& session, std::uint16_t channel);

    void sendSecure(Session& session, PacketType type, Bytes payload);
    void sendPages(Session& session, PacketType type,
                   const std::vector<std::vector<std::uint8_t>>& pages);
    void sendWelcome(Session& session);
    void sendChannels(Session& session);
    std::vector<std::vector<std::uint8_t>> rosterPages(std::uint16_t channel) const;
    void broadcastRoster(std::uint16_t channel); // gera uma nova revisão

    std::filesystem::path configPath_;
    std::string bind_;
    std::uint16_t port_;
    std::unique_ptr<UdpSocket> socket_; // grande demais para ficar na pilha
    int epollFd_ = -1;
    int signalFd_ = -1;
    int timerFd_ = -1;

    // Os ids são estáveis por nome enquanto o processo existir e nunca são
    // reaproveitados, para que recarregar a configuração não troque canais.
    std::unordered_map<std::string, std::uint16_t> channelIds_;
    std::unordered_map<std::string, std::uint16_t> userIds_;

    std::vector<std::pair<std::uint16_t, std::string>> channels_; // ordem do arquivo
    std::unordered_map<std::uint16_t, User> users_;
    std::map<KeyId, std::uint16_t> userByKey_;
    std::uint32_t channelsRevision_ = 0;

    std::unordered_map<std::uint16_t, PendingHandshake> pending_; // um por usuário
    std::unordered_map<std::uint32_t, std::unique_ptr<Session>> sessions_;
    std::unordered_map<std::uint16_t, std::uint32_t> sessionByUser_;
    std::unordered_map<std::uint16_t, std::vector<Session*>> members_;
    std::unordered_map<std::uint16_t, std::uint32_t> rosterRevisions_;
    std::uint32_t lastRosterRevision_ = 0;
};

} // namespace lncomm
