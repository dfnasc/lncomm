#include "audioengine.h"

#include <QAudioDevice>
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

QAudioFormat chooseFormat(const QAudioDevice& device)
{
    QAudioFormat format;
    format.setSampleRate(lncomm::kSampleRate);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);
    return device.isFormatSupported(format) ? format : device.preferredFormat();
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
    , outputTimer_(this)
{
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

    const QAudioDevice device = QMediaDevices::defaultAudioInput();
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

    mixer_.clear();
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

    // O último quadro é sempre enviado, completado com silêncio, para que os
    // ouvintes saibam que a transmissão acabou.
    emitFrame(captureSamples_.size(), true);
    captureSamples_.clear();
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
        emitFrame(lncomm::kFrameSamples, false);
}

void AudioEngine::emitFrame(std::size_t sampleCount, bool last)
{
    lncomm::PcmFrame frame{};
    for (std::size_t i = 0; i < sampleCount; ++i) {
        const float sample = std::clamp(captureSamples_[i], -1.0f, 1.0f);
        frame[i] = qint16(std::lround(sample * 32767.0f));
    }
    captureSamples_.erase(captureSamples_.begin(),
                          captureSamples_.begin() + std::ptrdiff_t(sampleCount));
    emit frameCaptured(frame, last);
}

// ---------------------------------------------------------------------------
// Reprodução

void AudioEngine::startPlayback()
{
    if (outputTimer_.isActive())
        return;
    outputErrorReported_ = false;
    mixer_.clear();
    openOutput();
    outputTimer_.start();
}

void AudioEngine::stopPlayback()
{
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
    // Curva quadrática: aproxima a percepção humana de volume.
    const float linear = float(std::clamp(percent, 0, 100)) / 100.0f;
    gain_ = linear * linear;
}

void AudioEngine::playFrame(quint16 speaker, quint32 sequence, bool last,
                            const lncomm::PcmFrame& frame)
{
    if (!source_ && outputTimer_.isActive())
        mixer_.push(speaker, sequence, last, frame);
}

void AudioEngine::clearPlayback()
{
    mixer_.clear();
}

void AudioEngine::openOutput()
{
    closeOutput();
    lastOpenAttempt_.start();

    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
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
}

void AudioEngine::feedOutput()
{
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
    const JitterMixer::Output block = mixer_.mix();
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
