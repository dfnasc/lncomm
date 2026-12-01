#pragma once

#include "voiceresampler.h"

#include "lncomm/adpcm.h"
#include "lncomm/protocol.h"

#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <optional>

class QHostInfo;
class QUdpSocket;

struct ChannelInfo {
    quint16 id = 0;
    QString name;
};

struct Participant {
    quint16 id = 0;
    QString name;
    bool admin = false;
};

// Lado cliente do protocolo: handshake, reconexão automática, seleção de
// canal, listas de canais/participantes e envio/recepção de áudio.
class RadioClient : public QObject
{
    Q_OBJECT

public:
    enum class State { Offline, Connecting, Online };
    Q_ENUM(State)

    explicit RadioClient(QObject* parent = nullptr);
    ~RadioClient() override;

    void connectToServer(const QString& host, quint16 port, const QString& accessKey);
    void disconnectFromServer();
    void selectChannel(quint16 channel);
    bool canTransmit() const { return phase_ == Phase::Online && channel_ != 0; }
    // Taxa de amostragem da voz enviada: 8000, 12000 ou 16000. Quanto menor, menos
    // rede é usada. Vale a partir da próxima transmissão.
    void setVoiceSampleRate(int sampleRate);
    void sendAudio(const lncomm::PcmFrame& frame, bool last);

signals:
    void stateChanged(RadioClient::State state, const QString& message);
    void channelsChanged(const QList<ChannelInfo>& channels);
    void participantsChanged(const QList<Participant>& participants);
    void speakersChanged(const QSet<quint16>& speakers);
    // Abaixo de 16 kHz, só o início de "frame" é usado.
    void audioReceived(quint16 speaker, quint32 sequence, bool last,
                       const lncomm::PcmFrame& frame, int sampleRate);

private:
    enum class Phase { Idle, Waiting, Resolving, Hello, Auth, Online };

    void resolve();
    void onResolved(const QHostInfo& info);
    void startHandshake();
    void retryLater(const QString& reason, int delayMs);
    void reset(); // fecha o socket e limpa o estado da sessão
    void tick();

    void readDatagrams();
    void onDatagram(lncomm::Bytes packet);
    void onChallenge(lncomm::Bytes packet);
    void onReject(lncomm::Bytes packet);
    void onSecure(lncomm::Bytes packet);
    void onChannels(lncomm::Bytes payload);
    void onRoster(lncomm::Bytes payload);
    void onAudio(lncomm::Bytes payload);
    void onKick(lncomm::Bytes payload);

    void sendHandshake(); // Hello ou Auth, conforme a fase
    void sendKeepAlive();
    void sendSecure(lncomm::PacketType type, lncomm::Bytes payload);
    void sendDatagram(lncomm::Bytes packet);
    void expireSpeakers();
    void setState(State state, const QString& message);

    QString host_;
    quint16 port_ = 0;
    lncomm::AccessSecrets secrets_;

    Phase phase_ = Phase::Idle;
    State state_ = State::Offline;
    QString message_;
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 retryAt_ = 0;
    qint64 lastSent_ = 0;
    qint64 lastReceived_ = 0;
    int attempts_ = 0;
    int lookupId_ = -1;

    QUdpSocket* socket_ = nullptr;
    QList<QHostAddress> addresses_;
    qsizetype addressIndex_ = 0; // alterna entre IPv4/IPv6 se um não responder
    QHostAddress address_;

    lncomm::HandshakeNonce clientNonce_{};
    lncomm::HandshakeNonce serverNonce_{};
    lncomm::SessionKeys keys_;
    std::optional<lncomm::SecureLink> link_;

    quint16 channel_ = 0;
    quint32 channelsRevision_ = 0; // 0 = ainda não recebida
    quint32 rosterRevision_ = 0;
    lncomm::PageAssembler channelPages_;
    lncomm::PageAssembler rosterPages_;
    QHash<quint16, qint64> speakers_; // id -> momento em que deixa de "falar"

    lncomm::AdpcmEncoder encoder_;
    quint32 audioSequence_ = 0;
    int voiceSampleRate_ = lncomm::kSampleRate; // escolhida
    int sendingRate_ = 0;                       // da transmissão atual; 0 = nenhuma
    std::optional<VoiceResampler> downsampler_;
};
