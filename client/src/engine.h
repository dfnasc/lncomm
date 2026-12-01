#pragma once

#include "keyboardstate.h"
#include "radioclient.h"

#include <QObject>

class AudioEngine;
class GlobalHotkeys;

// Reúne rede, áudio e atalhos em uma thread própria, para que pausas na
// interface (como arrastar a janela) não interrompam a comunicação.
// Depois de moveToThread(), use apenas por sinais/slots.
class Engine : public QObject
{
    Q_OBJECT

public:
    explicit Engine(QObject* parent = nullptr);

public slots:
    void start();
    void shutdown();
    void connectToServer(const QString& host, quint16 port, const QString& accessKey);
    void selectChannel(quint16 channel);
    void setAudioDevices(const QByteArray& inputId, const QByteArray& outputId);
    void setVoiceSampleRate(int sampleRate);
    void setInputVolume(int percent);
    void setVolume(int percent);
    void previewVolume();
    void setHotkeys(const HotkeySet& hotkeys);
    void setHotkeysEnabled(bool enabled);
    void onOutputDevicesChanged();

signals:
    void stateChanged(RadioClient::State state, const QString& message);
    void channelsChanged(const QList<ChannelInfo>& channels);
    void participantsChanged(const QList<Participant>& participants);
    void speakersChanged(const QSet<quint16>& speakers);
    void transmittingChanged(bool transmitting);
    void channelStepRequested(int step); // -1 = canal anterior, 1 = próximo
    void audioError(const QString& message);

private:
    void onStateChanged(RadioClient::State state, const QString& message);
    void startTransmission();
    void stopTransmission();
    // Também envia na hora o som de fim, antes de mudar de canal ou de conexão.
    void stopTransmissionNow();

    RadioClient* radio_;
    AudioEngine* audio_;
    GlobalHotkeys* hotkeys_;
    bool online_ = false;
    bool transmitting_ = false;
};
