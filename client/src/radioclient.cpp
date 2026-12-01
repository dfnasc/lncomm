#include "radioclient.h"

#include <QHostInfo>
#include <QUdpSocket>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

using namespace lncomm;

namespace {

constexpr int kTickMs = 100;
constexpr int kHandshakeResendMs = 500;
constexpr int kHandshakeAttempts = 6;
constexpr int kRetryMs = 2000;
constexpr int kRejectedRetryMs = 10000;
constexpr int kSpeakerHoldMs = 400;
constexpr int kMaxDatagramsPerRead = 256;

// Retorna 0 se o codec não for conhecido.
int codecSampleRate(quint8 codec)
{
    switch (codec) {
    case kCodecImaAdpcm:
        return kSampleRate;
    case kCodecAdaptiveAdpcm8k:
        return 8000;
    case kCodecAdaptiveAdpcm12k:
        return 12000;
    default:
        return 0;
    }
}

std::size_t frameSamples(int sampleRate)
{
    return std::size_t(sampleRate) * kFrameSamples / kSampleRate;
}

} // namespace

RadioClient::RadioClient(QObject* parent)
    : QObject(parent)
    , timer_(this)
{
    clock_.start();
    timer_.setInterval(kTickMs);
    connect(&timer_, &QTimer::timeout, this, &RadioClient::tick);
}

RadioClient::~RadioClient() = default;

// ---------------------------------------------------------------------------
// Conexão

void RadioClient::connectToServer(const QString& host, quint16 port, const QString& accessKey)
{
    disconnectFromServer();

    const QByteArray key = accessKey.trimmed().toUtf8();
    if (host.trimmed().isEmpty() || port == 0 || key.isEmpty()) {
        setState(State::Offline, tr("Informe o servidor e a chave em Configurações."));
        return;
    }
    if (std::size_t(key.size()) < kMinAccessKeyLength) {
        setState(State::Offline, tr("A chave de acesso está incompleta."));
        return;
    }

    host_ = host.trimmed();
    port_ = port;
    secrets_ = deriveAccessSecrets(std::string_view(key.constData(), std::size_t(key.size())));
    addressIndex_ = 0;
    setState(State::Connecting, tr("Conectando…"));
    timer_.start();
    resolve();
}

void RadioClient::disconnectFromServer()
{
    if (phase_ == Phase::Online)
        sendSecure(PacketType::Bye, {});
    timer_.stop();
    reset();
    phase_ = Phase::Idle;
    setState(State::Offline, tr("Desconectado"));
}

void RadioClient::resolve()
{
    phase_ = Phase::Resolving;
    lookupId_ = QHostInfo::lookupHost(host_, this, &RadioClient::onResolved);
}

void RadioClient::onResolved(const QHostInfo& info)
{
    if (phase_ != Phase::Resolving || info.lookupId() != lookupId_)
        return;
    lookupId_ = -1;
    addresses_ = info.addresses();
    if (info.error() != QHostInfo::NoError || addresses_.isEmpty()) {
        retryLater(tr("Servidor não encontrado: %1").arg(host_), kRetryMs);
        return;
    }
    startHandshake();
}

void RadioClient::startHandshake()
{
    address_ = addresses_.at(addressIndex_ % addresses_.size());
    const bool ipv6 = address_.protocol() == QAbstractSocket::IPv6Protocol;

    socket_ = new QUdpSocket(this);
    connect(socket_, &QUdpSocket::readyRead, this, &RadioClient::readDatagrams);
    if (!socket_->bind(QHostAddress(ipv6 ? QHostAddress::AnyIPv6 : QHostAddress::AnyIPv4), 0)) {
        ++addressIndex_;
        retryLater(tr("Erro de rede: %1").arg(socket_->errorString()), kRetryMs);
        return;
    }
    socket_->setSocketOption(QAbstractSocket::TypeOfServiceOption, 0xb8); // voz (DSCP EF)
    socket_->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 256 * 1024);

    crypto::randomBytes(clientNonce_);
    phase_ = Phase::Hello;
    attempts_ = 0;
    sendHandshake();
}

void RadioClient::retryLater(const QString& reason, int delayMs)
{
    reset();
    phase_ = Phase::Waiting;
    retryAt_ = clock_.elapsed() + delayMs;
    setState(State::Connecting, reason);
}

void RadioClient::reset()
{
    if (lookupId_ != -1) {
        QHostInfo::abortHostLookup(lookupId_);
        lookupId_ = -1;
    }
    if (socket_) {
        // Pode ser chamado durante readDatagrams(), daí o deleteLater().
        socket_->disconnect(this);
        socket_->close();
        socket_->deleteLater();
        socket_ = nullptr;
    }

    link_.reset();
    sendingRate_ = 0;
    channel_ = 0;
    channelsRevision_ = 0;
    rosterRevision_ = 0;
    channelPages_.reset();
    rosterPages_.reset();
    speakers_.clear();
    if (phase_ == Phase::Online) {
        emit speakersChanged({});
        emit participantsChanged({});
        emit channelsChanged({});
    }
}

void RadioClient::tick()
{
    const qint64 now = clock_.elapsed();
    switch (phase_) {
    case Phase::Idle:
    case Phase::Resolving:
        break;
    case Phase::Waiting:
        if (now >= retryAt_)
            resolve();
        break;
    case Phase::Hello:
    case Phase::Auth:
        if (now - lastSent_ < kHandshakeResendMs)
            break;
        if (attempts_ >= kHandshakeAttempts) {
            ++addressIndex_;
            retryLater(tr("Sem resposta do servidor. Verifique o endereço e a porta."), kRetryMs);
        } else {
            sendHandshake();
        }
        break;
    case Phase::Online:
        if (now - lastReceived_ > kClientTimeoutMs) {
            retryLater(tr("Conexão perdida. Reconectando…"), 0);
            break;
        }
        if (now - lastSent_ >= kKeepAliveIntervalMs)
            sendKeepAlive();
        expireSpeakers();
        break;
    }
}

void RadioClient::selectChannel(quint16 channel)
{
    if (phase_ != Phase::Online || channel == channel_)
        return;
    channel_ = channel;
    rosterRevision_ = 0;
    rosterPages_.reset();
    speakers_.clear();
    emit speakersChanged({});
    emit participantsChanged({});
    sendKeepAlive();
}

void RadioClient::setVoiceSampleRate(int sampleRate)
{
    voiceSampleRate_ = sampleRate;
}

void RadioClient::sendAudio(const PcmFrame& frame, bool last)
{
    if (!canTransmit())
        return;
    if (sendingRate_ == 0) {
        sendingRate_ = voiceSampleRate_;
        downsampler_.reset();
        if (sendingRate_ != kSampleRate)
            downsampler_.emplace(kSampleRate, sendingRate_);
    }

    AdpcmFrame encoded;
    quint8 codec = kCodecImaAdpcm;
    std::size_t size = encoded.size();
    if (!downsampler_) {
        encoded = encoder_.encode(frame);
    } else {
        std::array<float, kFrameSamples> input;
        std::copy(frame.begin(), frame.end(), input.begin());
        std::array<float, kFrameSamples> converted;
        const std::size_t count = frameSamples(sendingRate_);
        downsampler_->process(input, std::span(converted).first(count));

        PcmFrame pcm;
        for (std::size_t i = 0; i < count; ++i)
            pcm[i] = qint16(std::lround(std::clamp(converted[i], -32768.0f, 32767.0f)));
        codec = sendingRate_ == 8000 ? kCodecAdaptiveAdpcm8k : kCodecAdaptiveAdpcm12k;
        size = adpcmSize(count);
        encoder_.encodeAdaptive(std::span<const std::int16_t>(pcm).first(count),
                                std::span(encoded).first(size));
    }
    if (last) {
        encoder_.reset();
        sendingRate_ = 0;
    }

    std::array<std::uint8_t, 2 + kAudioHeaderSize + kAdpcmFrameSize> buffer;
    Writer writer(buffer);
    writer.u16(channel_);
    writer.u32(audioSequence_++);
    writer.u8(last ? kAudioFlagLast : 0);
    writer.u8(codec);
    writer.bytes(Bytes(encoded).first(size));
    sendSecure(PacketType::Audio, writer.written());
}

// ---------------------------------------------------------------------------
// Recepção

void RadioClient::readDatagrams()
{
    std::array<std::uint8_t, kMaxPacket + 1> buffer;
    // Um pacote recebido pode encerrar a conexão e, com isso, anular socket_.
    // O limite evita prender a thread se a pilha de rede só reportar erros.
    for (int i = 0; i < kMaxDatagramsPerRead && socket_ && socket_->hasPendingDatagrams(); ++i) {
        const qint64 size = socket_->readDatagram(reinterpret_cast<char*>(buffer.data()),
                                                  qint64(buffer.size()));
        if (size > 0 && std::size_t(size) <= kMaxPacket)
            onDatagram(Bytes(buffer.data(), std::size_t(size)));
    }
}

void RadioClient::onDatagram(Bytes packet)
{
    const auto type = packetType(packet);
    if (!type)
        return;
    switch (*type) {
    case PacketType::Challenge:
        onChallenge(packet);
        break;
    case PacketType::Reject:
        onReject(packet);
        break;
    default:
        onSecure(packet);
        break;
    }
}

void RadioClient::onChallenge(Bytes packet)
{
    if (phase_ != Phase::Hello || packet.size() != kChallengeSize
        || !verifyMac(packet, secrets_.auth)) {
        return;
    }
    Reader reader(packet.subspan(kPlainHeaderSize));
    if (reader.array<sizeof(HandshakeNonce)>() != clientNonce_)
        return;
    serverNonce_ = reader.array<sizeof(HandshakeNonce)>();
    keys_ = deriveSessionKeys(secrets_.session, clientNonce_, serverNonce_);

    phase_ = Phase::Auth;
    attempts_ = 0;
    sendHandshake();
}

void RadioClient::onReject(Bytes packet)
{
    // O nonce ecoado impede que alguém fora do caminho da rede forje o aviso.
    if (phase_ != Phase::Hello || packet.size() != kRejectSize)
        return;
    Reader reader(packet.subspan(kPlainHeaderSize));
    if (reader.array<sizeof(HandshakeNonce)>() != clientNonce_)
        return;
    retryLater(tr("Chave de acesso não reconhecida pelo servidor."), kRejectedRetryMs);
}

void RadioClient::onSecure(Bytes packet)
{
    std::array<std::uint8_t, kMaxPayload> buffer;

    if (phase_ == Phase::Auth) {
        const auto id = SecureLink::peekSessionId(packet);
        if (!id)
            return;
        SecureLink link(*id, keys_.clientToServer, keys_.serverToClient);
        const auto message = link.open(packet, buffer);
        if (!message || message->type != PacketType::Welcome)
            return;

        Reader reader(message->payload);
        reader.u16(); // id do usuário
        const bool admin = reader.u8() != 0;
        const QString name = QString::fromStdString(reader.str8());
        if (!reader.ok())
            return;

        link_ = link;
        phase_ = Phase::Online;
        lastReceived_ = clock_.elapsed();
        encoder_.reset();
        setState(State::Online, admin ? tr("%1 (administrador)").arg(name) : name);
        sendKeepAlive(); // pede a lista de canais
        return;
    }

    if (phase_ != Phase::Online || !link_)
        return;
    const auto message = link_->open(packet, buffer);
    if (!message)
        return;
    lastReceived_ = clock_.elapsed();

    switch (message->type) {
    case PacketType::Channels:
        onChannels(message->payload);
        break;
    case PacketType::Roster:
        onRoster(message->payload);
        break;
    case PacketType::Audio:
        onAudio(message->payload);
        break;
    case PacketType::Kick:
        onKick(message->payload);
        break;
    default:
        break; // Pong e Welcome repetido só confirmam que o servidor está ativo
    }
}

void RadioClient::onChannels(Bytes payload)
{
    const auto list = channelPages_.add(payload);
    if (!list)
        return;

    QList<ChannelInfo> channels;
    Reader reader(list->body);
    while (!reader.atEnd()) {
        ChannelInfo channel;
        channel.id = reader.u16();
        channel.name = QString::fromStdString(reader.str8());
        if (!reader.ok())
            return;
        channels.append(channel);
    }
    channelsRevision_ = list->revision;
    emit channelsChanged(channels);
}

void RadioClient::onRoster(Bytes payload)
{
    const auto list = rosterPages_.add(payload);
    if (!list || list->scope != channel_)
        return;

    QList<Participant> participants;
    Reader reader(list->body);
    while (!reader.atEnd()) {
        Participant participant;
        participant.id = reader.u16();
        participant.admin = reader.u8() != 0;
        participant.name = QString::fromStdString(reader.str8());
        if (!reader.ok())
            return;
        participants.append(participant);
    }
    rosterRevision_ = list->revision;
    emit participantsChanged(participants);
}

void RadioClient::onAudio(Bytes payload)
{
    Reader reader(payload);
    const quint16 channel = reader.u16();
    const quint16 speaker = reader.u16();
    const quint32 sequence = reader.u32();
    const bool last = (reader.u8() & kAudioFlagLast) != 0;
    const int sampleRate = codecSampleRate(reader.u8());
    PcmFrame frame{};
    if (!reader.ok() || channel == 0 || channel != channel_ || sampleRate == 0
        || !adpcmDecode(reader.rest(), std::span(frame).first(frameSamples(sampleRate)))) {
        return;
    }

    if (last) {
        if (speakers_.remove(speaker))
            emit speakersChanged(QSet<quint16>(speakers_.keyBegin(), speakers_.keyEnd()));
    } else {
        const bool isNew = !speakers_.contains(speaker);
        speakers_.insert(speaker, clock_.elapsed() + kSpeakerHoldMs);
        if (isNew)
            emit speakersChanged(QSet<quint16>(speakers_.keyBegin(), speakers_.keyEnd()));
    }
    emit audioReceived(speaker, sequence, last, frame, sampleRate);
}

void RadioClient::onKick(Bytes payload)
{
    switch (KickReason(Reader(payload).u8())) {
    case KickReason::Replaced:
        // Reconectar sozinho faria os dois clientes se derrubarem sem parar.
        disconnectFromServer();
        setState(State::Offline, tr("Sua chave conectou em outro lugar. Para reconectar aqui, "
                                    "abra Configurações e clique em OK."));
        break;
    case KickReason::Revoked:
        retryLater(tr("Seu acesso foi alterado no servidor."), kRejectedRetryMs);
        break;
    case KickReason::Shutdown:
    default:
        retryLater(tr("O servidor foi encerrado. Reconectando…"), kRetryMs);
        break;
    }
}

void RadioClient::expireSpeakers()
{
    const qint64 now = clock_.elapsed();
    const auto removed =
        speakers_.removeIf([now](QHash<quint16, qint64>::iterator it) { return it.value() <= now; });
    if (removed > 0)
        emit speakersChanged(QSet<quint16>(speakers_.keyBegin(), speakers_.keyEnd()));
}

// ---------------------------------------------------------------------------
// Envio

void RadioClient::sendHandshake()
{
    std::array<std::uint8_t, kMaxPacket> buffer;
    Writer writer(buffer);
    writer.header(phase_ == Phase::Hello ? PacketType::Hello : PacketType::Auth);
    writer.bytes(secrets_.id);
    writer.bytes(clientNonce_);
    if (phase_ == Phase::Hello)
        writer.bytes(std::array<std::uint8_t, kHelloPadding>{});
    else
        writer.bytes(serverNonce_);
    appendMac(writer, secrets_.auth);

    ++attempts_;
    lastSent_ = clock_.elapsed();
    sendDatagram(writer.written());
}

void RadioClient::sendKeepAlive()
{
    std::array<std::uint8_t, 10> buffer;
    Writer writer(buffer);
    writer.u16(channel_);
    writer.u32(rosterRevision_);
    writer.u32(channelsRevision_);
    lastSent_ = clock_.elapsed();
    sendSecure(PacketType::KeepAlive, writer.written());
}

void RadioClient::sendSecure(PacketType type, Bytes payload)
{
    if (!link_)
        return;
    std::array<std::uint8_t, kMaxPacket> packet;
    const std::size_t size = link_->seal(type, payload, packet);
    if (size > 0)
        sendDatagram(Bytes(packet).first(size));
}

void RadioClient::sendDatagram(Bytes packet)
{
    if (socket_) {
        socket_->writeDatagram(reinterpret_cast<const char*>(packet.data()),
                               qint64(packet.size()), address_, port_);
    }
}

void RadioClient::setState(State state, const QString& message)
{
    if (state == state_ && message == message_)
        return;
    state_ = state;
    message_ = message;
    emit stateChanged(state, message);
}
