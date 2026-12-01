#include "engine.h"

#include "audioengine.h"
#include "globalhotkeys.h"

// Os componentes são filhos do Engine para acompanhá-lo em moveToThread().
Engine::Engine(QObject* parent)
    : QObject(parent)
    , radio_(new RadioClient(this))
    , audio_(new AudioEngine(this))
    , hotkeys_(new GlobalHotkeys(this))
{
    connect(radio_, &RadioClient::stateChanged, this, &Engine::onStateChanged);
    connect(radio_, &RadioClient::channelsChanged, this, &Engine::channelsChanged);
    connect(radio_, &RadioClient::participantsChanged, this, &Engine::participantsChanged);
    connect(radio_, &RadioClient::speakersChanged, this, &Engine::speakersChanged);
    connect(radio_, &RadioClient::audioReceived, audio_, &AudioEngine::playFrame);

    connect(audio_, &AudioEngine::frameCaptured, radio_, &RadioClient::sendAudio);
    connect(audio_, &AudioEngine::captureFailed, this, &Engine::stopTransmission);
    connect(audio_, &AudioEngine::errorOccurred, this, &Engine::audioError);

    connect(hotkeys_, &GlobalHotkeys::nextChannelPressed, this, &Engine::nextChannelRequested);
    connect(hotkeys_, &GlobalHotkeys::pushToTalkChanged, this, [this](bool pressed) {
        if (pressed)
            startTransmission();
        else
            stopTransmission();
    });
}

void Engine::start()
{
    hotkeys_->start();
}

void Engine::shutdown()
{
    hotkeys_->stop();
    stopTransmission();
    radio_->disconnectFromServer();
    audio_->stopPlayback();
}

void Engine::connectToServer(const QString& host, quint16 port, const QString& accessKey)
{
    stopTransmission();
    radio_->connectToServer(host, port, accessKey);
}

void Engine::selectChannel(quint16 channel)
{
    // Encerra a fala no canal antigo; para falar no novo é preciso soltar e
    // pressionar o atalho de novo, o que evita transmitir no canal errado.
    stopTransmission();
    audio_->clearPlayback();
    radio_->selectChannel(channel);
}

void Engine::setVolume(int percent)
{
    audio_->setVolume(percent);
}

void Engine::setHotkeys(const HotkeyCombo& pushToTalk, const HotkeyCombo& nextChannel)
{
    hotkeys_->setCombos(pushToTalk, nextChannel);
}

void Engine::setHotkeysEnabled(bool enabled)
{
    hotkeys_->setEnabled(enabled);
}

void Engine::onOutputDevicesChanged()
{
    audio_->restartPlayback();
}

void Engine::onStateChanged(RadioClient::State state, const QString& message)
{
    if (state == RadioClient::State::Online) {
        audio_->startPlayback();
    } else {
        stopTransmission();
        audio_->stopPlayback();
    }
    emit stateChanged(state, message);
}

void Engine::startTransmission()
{
    if (transmitting_ || !radio_->canTransmit() || !audio_->startCapture())
        return;
    transmitting_ = true;
    emit transmittingChanged(true);
}

void Engine::stopTransmission()
{
    if (!transmitting_)
        return;
    transmitting_ = false;
    audio_->stopCapture();
    emit transmittingChanged(false);
}
