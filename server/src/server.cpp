#include "server.h"

#include "log.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <limits>
#include <stdexcept>

#include <sys/epoll.h>
#include <sys/signalfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

namespace lncomm {
namespace {

constexpr auto kHandshakeTimeout = std::chrono::seconds(5);
constexpr auto kSessionTimeout = std::chrono::milliseconds(kSessionTimeoutMs);

// São 50 quadros/s por transmissor; a folga tolera rajadas causadas por jitter.
constexpr int kAudioPacketsPerSecond = 100;

[[noreturn]] void throwErrno(const char* what)
{
    throw std::runtime_error(std::string(what) + ": " + std::strerror(errno));
}

std::uint16_t stableId(std::unordered_map<std::string, std::uint16_t>& ids,
                       const std::string& name)
{
    const auto existing = ids.find(name);
    if (existing != ids.end())
        return existing->second;
    if (ids.size() >= std::numeric_limits<std::uint16_t>::max())
        throw ConfigError("ids esgotados; reinicie o servidor");
    const auto id = std::uint16_t(ids.size() + 1); // 0 significa "nenhum"
    ids.emplace(name, id);
    return id;
}

} // namespace

Server::Server(std::filesystem::path configPath, const Config& config)
    : configPath_(std::move(configPath))
    , bind_(config.bind)
    , port_(config.port)
    , socket_(std::make_unique<UdpSocket>(config.bind, config.port))
{
    applyConfig(config);
}

Server::~Server()
{
    for (const int fd : {epollFd_, signalFd_, timerFd_}) {
        if (fd >= 0)
            close(fd);
    }
}

void Server::run()
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGHUP);

    // Criados aqui, e não no construtor, para pertencerem ao processo final
    // quando o modo --daemon faz fork.
    signalFd_ = signalfd(-1, &signals, SFD_NONBLOCK | SFD_CLOEXEC);
    if (signalFd_ < 0)
        throwErrno("signalfd");
    timerFd_ = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (timerFd_ < 0)
        throwErrno("timerfd_create");
    itimerspec interval{};
    interval.it_interval.tv_sec = 1;
    interval.it_value.tv_sec = 1;
    if (timerfd_settime(timerFd_, 0, &interval, nullptr) < 0)
        throwErrno("timerfd_settime");
    epollFd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epollFd_ < 0)
        throwErrno("epoll_create1");
    for (const int fd : {socket_->fd(), signalFd_, timerFd_}) {
        epoll_event event{};
        event.events = EPOLLIN;
        event.data.fd = fd;
        if (epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd, &event) < 0)
            throwErrno("epoll_ctl");
    }

    logMessage(LOG_INFO, "escutando em %s porta %u/udp (%zu canais, %zu usuários)", bind_.c_str(),
               unsigned(port_), channels_.size(), users_.size());

    bool running = true;
    while (running) {
        std::array<epoll_event, 3> events;
        const int count = epoll_wait(epollFd_, events.data(), int(events.size()), -1);
        if (count < 0) {
            if (errno == EINTR)
                continue;
            throwErrno("epoll_wait");
        }

        for (int i = 0; i < count; ++i) {
            const int fd = events[std::size_t(i)].data.fd;
            if (fd == socket_->fd()) {
                // Um lote por volta: se sobrar algo, o epoll avisa de novo, e
                // sinais e timer não ficam sem atendimento sob carga.
                socket_->receive(
                    [this](Bytes packet, const Endpoint& from) { onDatagram(packet, from); });
            } else if (fd == timerFd_) {
                std::uint64_t expirations = 0;
                if (read(timerFd_, &expirations, sizeof(expirations)) > 0)
                    onTimer();
            } else {
                signalfd_siginfo info{};
                while (read(signalFd_, &info, sizeof(info)) == ssize_t(sizeof(info))) {
                    if (info.ssi_signo == SIGHUP)
                        reload();
                    else
                        running = false;
                }
            }
        }
        socket_->flush();
    }

    logMessage(LOG_INFO, "encerrando");
    for (auto& [id, session] : sessions_)
        kick(*session, KickReason::Shutdown);
    socket_->flush();
}

// ---------------------------------------------------------------------------
// Configuração

void Server::applyConfig(const Config& config)
{
    // Monta tudo antes de trocar: se algo falhar, o estado atual é mantido.
    std::vector<std::pair<std::uint16_t, std::string>> channels;
    for (const std::string& name : config.channels)
        channels.emplace_back(stableId(channelIds_, name), name);

    std::unordered_map<std::uint16_t, User> users;
    std::map<KeyId, std::uint16_t> userByKey;
    for (const UserConfig& source : config.users) {
        User user{source.name, source.secrets, source.admin, {}};
        for (const std::string& channel : source.channels)
            user.channels.insert(channelIds_.at(channel));
        const std::uint16_t id = stableId(userIds_, source.name);
        userByKey.emplace(source.secrets.id, id);
        users.emplace(id, std::move(user));
    }

    channels_ = std::move(channels);
    users_ = std::move(users);
    userByKey_ = std::move(userByKey);
    ++channelsRevision_;
    pending_.clear();
}

void Server::reload()
{
    try {
        const Config config = loadConfig(configPath_);
        if (config.bind != bind_ || config.port != port_)
            logMessage(LOG_WARNING, "mudanças em bind/port só valem após reiniciar o serviço");
        applyConfig(config);
    } catch (const std::exception& error) {
        logMessage(LOG_ERR, "configuração não recarregada: %s", error.what());
        return;
    }

    std::vector<std::uint32_t> ids;
    for (const auto& [id, session] : sessions_)
        ids.push_back(id);
    // Primeiro remove quem perdeu o acesso, para que as listas enviadas em
    // seguida já considerem apenas usuários existentes.
    for (const std::uint32_t id : ids) {
        Session& session = *sessions_.at(id);
        const auto user = users_.find(session.userId);
        if (user == users_.end() || user->second.secrets.id != session.keyId) {
            kick(session, KickReason::Revoked);
            removeSession(id, "acesso revogado");
        }
    }
    for (const auto& [id, session] : sessions_) {
        if (!canAccess(*session, session->channel))
            moveToChannel(*session, 0);
        sendChannels(*session);
    }
    // O tipo de um usuário (administrador/comum) pode ter mudado.
    for (const auto& channel : channels_)
        broadcastRoster(channel.first);

    logMessage(LOG_INFO, "configuração recarregada (%zu canais, %zu usuários)", channels_.size(),
               users_.size());
}

void Server::onTimer()
{
    const auto now = Clock::now();
    std::erase_if(pending_, [&](const auto& item) { return item.second.expires <= now; });

    std::vector<std::uint32_t> expired;
    for (auto& [id, session] : sessions_) {
        session->audioBudget = kAudioPacketsPerSecond;
        if (now - session->lastSeen > kSessionTimeout)
            expired.push_back(id);
    }
    for (const std::uint32_t id : expired)
        removeSession(id, "tempo esgotado");
}

// ---------------------------------------------------------------------------
// Recepção

void Server::onDatagram(Bytes packet, const Endpoint& from)
{
    const auto type = packetType(packet);
    if (!type)
        return;
    switch (*type) {
    case PacketType::Hello:
        onHello(packet, from);
        break;
    case PacketType::Auth:
        onAuth(packet, from);
        break;
    default:
        onSecure(packet, from);
        break;
    }
}

void Server::onHello(Bytes packet, const Endpoint& from)
{
    if (packet.size() != kHelloSize)
        return;
    Reader reader(packet.subspan(kPlainHeaderSize));
    const auto keyId = reader.array<sizeof(KeyId)>();
    const auto clientNonce = reader.array<sizeof(HandshakeNonce)>();

    const auto entry = userByKey_.find(keyId);
    if (entry == userByKey_.end()) {
        Writer writer(socket_->txSlot());
        writer.header(PacketType::Reject);
        writer.bytes(clientNonce);
        writer.u8(std::uint8_t(RejectReason::UnknownKey));
        socket_->commit(writer.size(), from);
        return;
    }
    const std::uint16_t userId = entry->second;
    const User& user = users_.at(userId);
    if (!verifyMac(packet, user.secrets.auth))
        return;

    // Um Hello retransmitido recebe o mesmo desafio.
    PendingHandshake& pending = pending_[userId];
    if (!(pending.peer == from) || pending.clientNonce != clientNonce) {
        pending.peer = from;
        pending.clientNonce = clientNonce;
        crypto::randomBytes(pending.serverNonce);
    }
    pending.expires = Clock::now() + kHandshakeTimeout;

    Writer writer(socket_->txSlot());
    writer.header(PacketType::Challenge);
    writer.bytes(clientNonce);
    writer.bytes(pending.serverNonce);
    appendMac(writer, user.secrets.auth);
    socket_->commit(writer.size(), from);
}

void Server::onAuth(Bytes packet, const Endpoint& from)
{
    if (packet.size() != kAuthSize)
        return;
    Reader reader(packet.subspan(kPlainHeaderSize));
    const auto keyId = reader.array<sizeof(KeyId)>();
    const auto clientNonce = reader.array<sizeof(HandshakeNonce)>();
    const auto serverNonce = reader.array<sizeof(HandshakeNonce)>();

    const auto entry = userByKey_.find(keyId);
    if (entry == userByKey_.end())
        return;
    const std::uint16_t userId = entry->second;
    if (!verifyMac(packet, users_.at(userId).secrets.auth))
        return;

    // Auth repetido (o Welcome se perdeu): reenvia sem recriar a sessão. Isso
    // é essencial, pois recriá-la reiniciaria os contadores com as mesmas
    // chaves e repetiria nonces da cifra.
    const auto current = sessionByUser_.find(userId);
    if (current != sessionByUser_.end()) {
        Session& session = *sessions_.at(current->second);
        if (session.clientNonce == clientNonce && session.serverNonce == serverNonce) {
            if (session.peer == from)
                sendWelcome(session);
            return;
        }
    }

    // O desafio é aleatório e de uso único: um Auth gravado não serve depois.
    const auto pending = pending_.find(userId);
    if (pending == pending_.end() || !(pending->second.peer == from)
        || pending->second.clientNonce != clientNonce
        || pending->second.serverNonce != serverNonce
        || pending->second.expires <= Clock::now()) {
        return;
    }
    const PendingHandshake handshake = pending->second;
    pending_.erase(pending);
    createSession(userId, handshake);
}

void Server::onSecure(Bytes packet, const Endpoint& from)
{
    const auto id = SecureLink::peekSessionId(packet);
    if (!id)
        return;
    const auto entry = sessions_.find(*id);
    if (entry == sessions_.end())
        return;
    Session& session = *entry->second;

    std::array<std::uint8_t, kMaxPayload> buffer;
    const auto message = session.link.open(packet, buffer);
    if (!message)
        return;

    // Pacote autêntico: acompanha mudanças de endereço (NAT, troca de rede).
    session.peer = from;
    session.lastSeen = Clock::now();

    switch (message->type) {
    case PacketType::KeepAlive:
        onKeepAlive(session, message->counter, message->payload);
        break;
    case PacketType::Audio:
        onAudio(session, message->counter, message->payload);
        break;
    case PacketType::Bye:
        removeSession(*id, "desconectou");
        break;
    default:
        break;
    }
}

void Server::onKeepAlive(Session& session, std::uint64_t counter, Bytes payload)
{
    Reader reader(payload);
    const std::uint16_t channel = reader.u16();
    const std::uint32_t rosterRevision = reader.u32();
    const std::uint32_t channelsRevision = reader.u32();
    if (!reader.ok())
        return;

    // O cliente informa as revisões que possui; o que faltar é reenviado. Com
    // isso as listas sobrevivem à perda de pacotes sem confirmações extras.
    const bool changed = selectChannel(session, counter, channel);
    if (!changed && session.channel != 0 && rosterRevision != rosterRevisions_[session.channel])
        sendPages(session, PacketType::Roster, rosterPages(session.channel));
    if (channelsRevision != channelsRevision_)
        sendChannels(session);
    sendSecure(session, PacketType::Pong, {});
}

void Server::onAudio(Session& session, std::uint64_t counter, Bytes payload)
{
    Reader reader(payload);
    const std::uint16_t channel = reader.u16();
    const Bytes audio = reader.rest(); // AudioHeader + dados, repassados como estão
    if (!reader.ok() || channel == 0 || audio.size() <= kAudioHeaderSize
        || audio.size() > kAudioHeaderSize + kMaxAudioData || session.audioBudget <= 0) {
        return;
    }
    --session.audioBudget;

    selectChannel(session, counter, channel);
    if (session.channel != channel)
        return;

    std::array<std::uint8_t, kMaxPayload> buffer;
    Writer writer(buffer);
    writer.u16(channel);
    writer.u16(session.userId);
    writer.bytes(audio);
    for (Session* member : members_[channel]) {
        if (member != &session)
            sendSecure(*member, PacketType::Audio, writer.written());
    }
}

// ---------------------------------------------------------------------------
// Sessões e canais

void Server::createSession(std::uint16_t userId, const PendingHandshake& handshake)
{
    const auto previous = sessionByUser_.find(userId);
    if (previous != sessionByUser_.end()) {
        const std::uint32_t previousId = previous->second;
        kick(*sessions_.at(previousId), KickReason::Replaced);
        removeSession(previousId, "substituído por uma nova conexão");
    }

    std::uint32_t id = 0;
    while (id == 0 || sessions_.contains(id)) {
        std::array<std::uint8_t, 4> random;
        crypto::randomBytes(random);
        id = Reader(random).u32();
    }

    const User& user = users_.at(userId);
    const SessionKeys keys = deriveSessionKeys(user.secrets.session, handshake.clientNonce,
                                               handshake.serverNonce);
    auto session = std::make_unique<Session>(Session{
        .userId = userId,
        .keyId = user.secrets.id,
        .peer = handshake.peer,
        .clientNonce = handshake.clientNonce,
        .serverNonce = handshake.serverNonce,
        .link = SecureLink(id, keys.serverToClient, keys.clientToServer),
        .lastSeen = Clock::now(),
        .audioBudget = kAudioPacketsPerSecond,
    });
    Session& created = *session;
    sessions_.emplace(id, std::move(session));
    sessionByUser_[userId] = id;

    logMessage(LOG_INFO, "'%s' conectou de %s", user.name.c_str(),
               handshake.peer.toString().c_str());
    sendWelcome(created);
}

void Server::removeSession(std::uint32_t sessionId, const char* reason)
{
    const auto entry = sessions_.find(sessionId);
    if (entry == sessions_.end())
        return;
    Session& session = *entry->second;

    const auto user = users_.find(session.userId);
    logMessage(LOG_INFO, "'%s' saiu: %s",
               user != users_.end() ? user->second.name.c_str() : "(usuário removido)", reason);

    moveToChannel(session, 0);
    sessionByUser_.erase(session.userId);
    sessions_.erase(entry);
}

void Server::kick(Session& session, KickReason reason)
{
    // Não há confirmação; três cópias reduzem a chance de o aviso se perder.
    const std::uint8_t payload[] = {std::uint8_t(reason)};
    for (int i = 0; i < 3; ++i)
        sendSecure(session, PacketType::Kick, payload);
}

bool Server::canAccess(const Session& session, std::uint16_t channel) const
{
    if (channel == 0)
        return true;
    const bool exists = std::any_of(channels_.begin(), channels_.end(),
                                    [&](const auto& item) { return item.first == channel; });
    const auto user = users_.find(session.userId);
    return exists && user != users_.end()
        && (user->second.admin || user->second.channels.contains(channel));
}

bool Server::selectChannel(Session& session, std::uint64_t counter, std::uint16_t channel)
{
    if (counter < session.lastSelection)
        return false;
    session.lastSelection = counter;
    if (channel == session.channel)
        return false;
    return moveToChannel(session, canAccess(session, channel) ? channel : 0);
}

bool Server::moveToChannel(Session& session, std::uint16_t channel)
{
    const std::uint16_t previous = session.channel;
    if (previous == channel)
        return false;

    session.channel = channel;
    if (previous != 0) {
        std::erase(members_[previous], &session);
        broadcastRoster(previous);
    }
    if (channel != 0) {
        members_[channel].push_back(&session);
        broadcastRoster(channel);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Envio

void Server::sendSecure(Session& session, PacketType type, Bytes payload)
{
    const std::size_t size = session.link.seal(type, payload, socket_->txSlot());
    socket_->commit(size, session.peer);
}

void Server::sendPages(Session& session, PacketType type,
                       const std::vector<std::vector<std::uint8_t>>& pages)
{
    for (const auto& page : pages)
        sendSecure(session, type, page);
}

void Server::sendWelcome(Session& session)
{
    const User& user = users_.at(session.userId);
    std::array<std::uint8_t, 4 + kMaxNameLength> buffer;
    Writer writer(buffer);
    writer.u16(session.userId);
    writer.u8(user.admin ? 1 : 0);
    writer.str8(user.name);
    sendSecure(session, PacketType::Welcome, writer.written());
}

void Server::sendChannels(Session& session)
{
    std::vector<std::vector<std::uint8_t>> entries;
    for (const auto& [id, name] : channels_) {
        if (!canAccess(session, id))
            continue;
        std::vector<std::uint8_t> entry(3 + name.size());
        Writer writer(entry);
        writer.u16(id);
        writer.str8(name);
        entries.push_back(std::move(entry));
    }
    sendPages(session, PacketType::Channels, buildPages(channelsRevision_, 0, entries));
}

std::vector<std::vector<std::uint8_t>> Server::rosterPages(std::uint16_t channel) const
{
    std::vector<std::vector<std::uint8_t>> entries;
    const auto members = members_.find(channel);
    if (members != members_.end()) {
        for (const Session* member : members->second) {
            const auto user = users_.find(member->userId);
            if (user == users_.end())
                continue;
            std::vector<std::uint8_t> entry(4 + user->second.name.size());
            Writer writer(entry);
            writer.u16(member->userId);
            writer.u8(user->second.admin ? 1 : 0);
            writer.str8(user->second.name);
            entries.push_back(std::move(entry));
        }
    }
    const auto revision = rosterRevisions_.find(channel);
    return buildPages(revision != rosterRevisions_.end() ? revision->second : 0, channel, entries);
}

void Server::broadcastRoster(std::uint16_t channel)
{
    rosterRevisions_[channel] = ++lastRosterRevision_;
    const auto pages = rosterPages(channel);
    for (Session* member : members_[channel])
        sendPages(*member, PacketType::Roster, pages);
}

} // namespace lncomm
