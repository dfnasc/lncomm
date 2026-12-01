#include "audioengine.h"

#include <QIODevice>
#include <QMediaDevices>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr int kFeedIntervalMs = 10;
constexpr int kReopenIntervalMs = 2000;
constexpr qint64 kOutputTargetUs = 60'000;  // áudio mantido na fila do dispositivo
constexpr qint64 kOutputBufferUs = 120'000;
constexpr qint64 kCaptureBufferUs = 100'000;
constexpr int kPreviewHoldMs = 1500; // saída aberta após o beep de volume

constexpr int kFrameMs = int(lncomm::kFrameSamples) * 1000 / lncomm::kSampleRate;

// Neste computador, o som de início some até aqui, para que o microfone não
// capte a ressonância.
constexpr int kLocalStartFrames = 10; // 200 ms

// Folga até a voz ser transmitida. Compensa o atraso da saída de áudio.
constexpr int kGuardFrames = 6; // 120 ms

// Máximo enviado de uma só vez por flushEnding(). Quem ouve guarda até 12
// quadros (ver jittermixer.cpp) e normalmente já tem alguns na fila.
constexpr int kMaxFlushFrames = 8;

constexpr int kPreviewFadeFrames = 2; // some com outros sons antes do beep de volume

QAudioFormat chooseFormat(const QAudioDevice& device)
{
    QAudioFormat format;
    format.setSampleRate(lncomm::kSampleRate);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    return device.isFormatSupported(format) ? format : device.preferredFormat();
}

QAudioDevice findDevice(const QList<QAudioDevice>& devices, const QByteArray& id,
                        const QAudioDevice& fallback)
{
    for (const QAudioDevice& device : devices) {
        if (device.id() == id)
            return device;
    }
    return fallback;
}

void addSample(qint16& target, double value)
{
    target = qint16(std::lround(std::clamp(double(target) + value, -32768.0, 32767.0)));
}

// Soma um som à fila, a partir de um quadro dela, sem cortar o que já toca.
void mixSound(std::deque<lncomm::PcmFrame>& queue, const SoundFrames& frames, int delayFrames)
{
    const std::size_t first = std::size_t(delayFrames);
    if (queue.size() < first + frames.size())
        queue.resize(first + frames.size(), lncomm::PcmFrame{});
    for (std::size_t i = 0; i < frames.size(); ++i) {
        for (std::size_t k = 0; k < lncomm::kFrameSamples; ++k)
            addSample(queue[first + i][k], frames[i][k]);
    }
}

// Limita a fila, diminuindo o volume aos poucos para não causar um estalo.
void fadeOut(std::deque<lncomm::PcmFrame>& queue, int frameCount)
{
    if (queue.size() > std::size_t(frameCount))
        queue.resize(std::size_t(frameCount));
    const std::size_t total = queue.size() * lncomm::kFrameSamples;
    for (std::size_t i = 0; i < total; ++i) {
        qint16& sample = queue[i / lncomm::kFrameSamples][i % lncomm::kFrameSamples];
        sample = qint16(std::lround(double(sample) * double(total - 1 - i) / double(total)));
    }
}

// Curva quadrática: aproxima a percepção humana de volume.
float volumeGain(int percent)
{
    const float linear = float(std::clamp(percent, 0, 100)) / 100.0f;
    return linear * linear;
}

template <typename T>
void appendSample(QByteArray& bytes, T value, int channels)
{
    for (int channel = 0; channel < channels; ++channel)
        bytes.append(reinterpret_cast<const char*>(&value), qsizetype(sizeof(value)));
}

} // namespace

AudioEngine::AudioEngine(QObject* parent)
    : QObject(parent)
    , endingTimer_(this)
    , outputTimer_(this)
{
    endingTimer_.setTimerType(Qt::PreciseTimer);
    endingTimer_.setInterval(kFrameMs);
    connect(&endingTimer_, &QTimer::timeout, this, &AudioEngine::sendEndingFrame);

    outputTimer_.setTimerType(Qt::PreciseTimer);
    outputTimer_.setInterval(kFeedIntervalMs);
    connect(&outputTimer_, &QTimer::timeout, this, &AudioEngine::feedOutput);
}

AudioEngine::~AudioEngine() = default;

// ---------------------------------------------------------------------------
// Captura

bool AudioEngine::startCapture()
{
    if (source_)
        return true;

    const QAudioDevice device = findDevice(QMediaDevices::audioInputs(), inputDeviceId_,
                                           QMediaDevices::defaultAudioInput());
    if (device.isNull()) {
        emit errorOccurred(tr("Nenhum microfone encontrado."));
        return false;
    }

    captureFormat_ = chooseFormat(device);
    captureResampler_ =
        std::make_unique<Resampler>(captureFormat_.sampleRate(), lncomm::kSampleRate);
    captureBytes_.clear();
    captureSamples_.clear();

    source_ = std::make_unique<QAudioSource>(device, captureFormat_);
    source_->setBufferSize(captureFormat_.bytesForDuration(kCaptureBufferUs));
    captureIo_ = source_->start();
    if (!captureIo_ || source_->error() != QAudio::NoError) {
        captureIo_ = nullptr;
        source_.reset();
        emit errorOccurred(
            tr("Não foi possível abrir o microfone. Verifique as permissões do sistema."));
        return false;
    }

    connect(captureIo_, &QIODevice::readyRead, this, &AudioEngine::readCapture);
    // Enfileirado porque quem trata captureFailed() destrói o QAudioSource.
    connect(
        source_.get(), &QAudioSource::stateChanged, this,
        [this] {
            if (source_ && source_->state() == QAudio::StoppedState
                && source_->error() != QAudio::NoError) {
                emit errorOccurred(tr("O microfone parou de responder."));
                emit captureFailed();
            }
        },
        Qt::QueuedConnection);

    // Se o fim da transmissão anterior ainda estava sendo enviado, ele continua
    // por baixo do som de início, agora no ritmo do microfone.
    endingTimer_.stop();
    mixSound(outgoingSounds_, soundFrames(Sound::TransmitStart), 0);
    leadFrames_ = kLocalStartFrames + kGuardFrames;

    mixer_.clear();
    playSound(Sound::TransmitStart);
    fadeOut(localSounds_, kLocalStartFrames);
    return true;
}

void AudioEngine::stopCapture()
{
    if (!source_)
        return;

    readCapture();
    captureIo_ = nullptr;
    source_->disconnect(this);
    source_->stop();
    source_.reset();

    // Envia o resto da voz, completado com silêncio.
    if (leadFrames_ == 0 && !captureSamples_.empty())
        emitFrame(captureSamples_.size());
    captureSamples_.clear();

    // O som de fim é somado à ressonância do som de início, se ainda houver. Em
    // um toque rápido no atalho, ele espera o momento em que a voz entraria, para
    // que os dois sejam percebidos. Sem o microfone para dar o ritmo, um timer
    // envia os quadros: todos de uma vez poderiam transbordar o buffer de quem
    // ouve, que descartaria o fim da fala.
    mixSound(outgoingSounds_, soundFrames(Sound::TransmitEnd), leadFrames_);
    playSound(Sound::TransmitEnd, leadFrames_);
    leadFrames_ = 0;
    endingTimer_.start();
}

void AudioEngine::sendEndingFrame()
{
    const lncomm::PcmFrame frame = outgoingSounds_.front();
    outgoingSounds_.pop_front();
    // O último quadro avisa os ouvintes de que a transmissão acabou.
    const bool last = outgoingSounds_.empty();
    if (last)
        endingTimer_.stop();
    emit frameCaptured(frame, last);
}

void AudioEngine::flushEnding()
{
    if (!endingTimer_.isActive())
        return;
    // Sem o ritmo normal, nem tudo cabe no buffer de quem ouve.
    fadeOut(outgoingSounds_, kMaxFlushFrames);
    while (endingTimer_.isActive())
        sendEndingFrame();
}

void AudioEngine::readCapture()
{
    if (!captureIo_)
        return;
    captureBytes_.append(captureIo_->readAll());

    const int channels = captureFormat_.channelCount();
    const int bytesPerSample = captureFormat_.bytesPerSample();
    const int bytesPerFrame = captureFormat_.bytesPerFrame();
    if (bytesPerFrame <= 0)
        return;

    const qsizetype frames = captureBytes_.size() / bytesPerFrame;
    const char* data = captureBytes_.constData();
    captureMono_.clear();
    for (qsizetype i = 0; i < frames; ++i) {
        float sum = 0;
        for (int channel = 0; channel < channels; ++channel, data += bytesPerSample)
            sum += captureFormat_.normalizedSampleValue(data);
        captureMono_.push_back(sum / float(channels));
    }
    captureBytes_.remove(0, frames * bytesPerFrame);

    captureResampler_->process(captureMono_.data(), captureMono_.size(), captureSamples_);
    while (captureSamples_.size() >= lncomm::kFrameSamples)
        emitFrame(lncomm::kFrameSamples);
}

void AudioEngine::emitFrame(std::size_t sampleCount)
{
    lncomm::PcmFrame frame{};
    // Os sons ocupam os mesmos quadros do microfone em vez de serem enviados
    // antes dele: quadros extras atrasariam a voz durante toda a transmissão.
    if (!outgoingSounds_.empty()) {
        frame = outgoingSounds_.front();
        outgoingSounds_.pop_front();
    }
    if (leadFrames_ > 0) {
        --leadFrames_;
    } else {
        for (std::size_t i = 0; i < sampleCount; ++i) {
            const float sample = std::clamp(captureSamples_[i] * inputGain_, -1.0f, 1.0f);
            addSample(frame[i], std::lround(sample * 32767.0f));
        }
    }
    captureSamples_.erase(captureSamples_.begin(),
                          captureSamples_.begin() + std::ptrdiff_t(sampleCount));
    emit frameCaptured(frame, false);
}

void AudioEngine::setInputVolume(int percent)
{
    inputGain_ = volumeGain(percent);
}

void AudioEngine::setInputDevice(const QByteArray& id)
{
    inputDeviceId_ = id;
}

// ---------------------------------------------------------------------------
// Reprodução

void AudioEngine::startPlayback()
{
    if (playbackActive_)
        return;
    playbackActive_ = true;
    outputErrorReported_ = false;
    mixer_.clear();
    // A saída já pode estar aberta por causa do beep de volume.
    if (!outputTimer_.isActive()) {
        openOutput();
        outputTimer_.start();
    }
}

void AudioEngine::stopPlayback()
{
    playbackActive_ = false;
    outputTimer_.stop();
    closeOutput();
    mixer_.clear();
}

void AudioEngine::restartPlayback()
{
    if (outputTimer_.isActive())
        openOutput();
}

void AudioEngine::setVolume(int percent)
{
    gain_ = volumeGain(percent);
}

void AudioEngine::setOutputDevice(const QByteArray& id)
{
    if (id == outputDeviceId_)
        return;
    outputDeviceId_ = id;
    outputErrorReported_ = false;
    restartPlayback();
}

QAudioDevice AudioEngine::findOutputDevice(const QByteArray& id)
{
    return findDevice(QMediaDevices::audioOutputs(), id, QMediaDevices::defaultAudioOutput());
}

void AudioEngine::playFrame(quint16 speaker, quint32 sequence, bool last,
                            const lncomm::PcmFrame& frame, int sampleRate)
{
    if (!source_ && playbackActive_)
        mixer_.push(speaker, sequence, last, frame, sampleRate);
}

void AudioEngine::clearPlayback()
{
    mixer_.clear();
}

void AudioEngine::previewVolume()
{
    if (source_)
        return;
    lastPreview_.start();
    if (!outputTimer_.isActive()) {
        openOutput();
        outputTimer_.start();
    }
    fadeOut(localSounds_, kPreviewFadeFrames);
    playSound(Sound::VolumePreview);
}

void AudioEngine::playSound(Sound sound, int delayFrames)
{
    // Sem saída, o som é descartado em vez de tocar atrasado quando ela voltar.
    if (sink_)
        mixSound(localSounds_, soundFrames(sound), delayFrames);
}

void AudioEngine::openOutput()
{
    closeOutput();
    lastOpenAttempt_.start();

    const QAudioDevice device = findOutputDevice(outputDeviceId_);
    if (!device.isNull()) {
        outputFormat_ = chooseFormat(device);
        outputResampler_ =
            std::make_unique<Resampler>(lncomm::kSampleRate, outputFormat_.sampleRate());
        sink_ = std::make_unique<QAudioSink>(device, outputFormat_);
        sink_->setBufferSize(outputFormat_.bytesForDuration(kOutputBufferUs));
        outputIo_ = sink_->start();
        if (outputIo_ && sink_->error() == QAudio::NoError) {
            outputErrorReported_ = false;
            return;
        }
        closeOutput();
    }

    // feedOutput() tenta de novo periodicamente; avisa só na primeira falha.
    if (!outputErrorReported_) {
        outputErrorReported_ = true;
        emit errorOccurred(tr("Não foi possível abrir a saída de áudio."));
    }
}

void AudioEngine::closeOutput()
{
    outputIo_ = nullptr;
    if (sink_) {
        sink_->stop();
        sink_.reset();
    }
    outputBytes_.clear();
    localSounds_.clear();
}

void AudioEngine::feedOutput()
{
    // Aberta só para o beep de volume: fecha depois de um tempo sem uso.
    if (!playbackActive_ && lastPreview_.hasExpired(kPreviewHoldMs)) {
        stopPlayback();
        return;
    }

    if (!sink_ || sink_->state() == QAudio::StoppedState) {
        if (lastOpenAttempt_.hasExpired(kReopenIntervalMs))
            openOutput();
        return;
    }

    // Mantém só o necessário na fila: enchê-la inteira aumentaria a latência.
    const qsizetype capacity = sink_->bufferSize();
    const qsizetype available = sink_->bytesFree();
    const qsizetype queued = std::max<qsizetype>(0, capacity - available);
    const qsizetype target =
        std::min<qsizetype>(outputFormat_.bytesForDuration(kOutputTargetUs), capacity);
    while (queued + outputBytes_.size() < target)
        renderBlock();

    const qsizetype size = std::min(outputBytes_.size(), available);
    if (size > 0) {
        const qint64 written = outputIo_->write(outputBytes_.constData(), size);
        if (written > 0)
            outputBytes_.remove(0, qsizetype(written));
    }
}

void AudioEngine::renderBlock()
{
    JitterMixer::Output block = mixer_.mix();
    if (!localSounds_.empty()) {
        const lncomm::PcmFrame& sound = localSounds_.front();
        for (std::size_t i = 0; i < block.size(); ++i)
            block[i] += float(sound[i]) / 32768.0f;
        localSounds_.pop_front();
    }
    outputMono_.clear();
    outputResampler_->process(block.data(), block.size(), outputMono_);

    const int channels = outputFormat_.channelCount();
    for (const float raw : outputMono_) {
        const float sample = std::clamp(raw * gain_, -1.0f, 1.0f);
        switch (outputFormat_.sampleFormat()) {
        case QAudioFormat::UInt8:
            appendSample(outputBytes_, quint8(std::lround(sample * 127.0f) + 128), channels);
            break;
        case QAudioFormat::Int32:
            appendSample(outputBytes_, qint32(double(sample) * 2147483647.0), channels);
            break;
        case QAudioFormat::Float:
            appendSample(outputBytes_, sample, channels);
            break;
        default:
            appendSample(outputBytes_, qint16(std::lround(sample * 32767.0f)), channels);
            break;
        }
    }
}
