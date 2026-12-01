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
    void setVolume(int percent);
    void setHotkeys(const HotkeyCombo& pushToTalk, const HotkeyCombo& nextChannel);
    void setHotkeysEnabled(bool enabled);
    void onOutputDevicesChanged();

signals:
    void stateChanged(RadioClient::State state, const QString& message);
    void channelsChanged(const QList<ChannelInfo>& channels);
    void participantsChanged(const QList<Participant>& participants);
    void speakersChanged(const QSet<quint16>& speakers);
    void transmittingChanged(bool transmitting);
    void nextChannelRequested();
    void audioError(const QString& message);

private:
    void onStateChanged(RadioClient::State state, const QString& message);
    void startTransmission();
    void stopTransmission();

    RadioClient* radio_;
    AudioEngine* audio_;
    GlobalHotkeys* hotkeys_;
    bool transmitting_ = false;
};
