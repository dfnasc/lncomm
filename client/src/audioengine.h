#pragma once

#include "jittermixer.h"
#include "resampler.h"

#include "lncomm/adpcm.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <memory>
#include <vector>

// Captura do microfone e reprodução. Trabalha internamente em 16 kHz mono e
// converte para o formato do dispositivo quando ele não aceita esse formato.
class AudioEngine : public QObject
{
    Q_OBJECT

public:
    explicit AudioEngine(QObject* parent = nullptr);
    ~AudioEngine() override;

    void startPlayback();
    void stopPlayback();
    void restartPlayback(); // após mudança nos dispositivos de saída
    void setVolume(int percent);
    void playFrame(quint16 speaker, quint32 sequence, bool last, const lncomm::PcmFrame& frame);
    void clearPlayback();

    // O microfone só fica aberto entre startCapture() e stopCapture(). Nesse
    // período a reprodução fica muda (comunicação half-duplex).
    bool startCapture();
    void stopCapture();

signals:
    void frameCaptured(const lncomm::PcmFrame& frame, bool last);
    void captureFailed();
    void errorOccurred(const QString& message);

private:
    void readCapture();
    void emitFrame(std::size_t sampleCount, bool last);

    void openOutput();
    void closeOutput();
    void feedOutput();
    void renderBlock();

    std::unique_ptr<QAudioSource> source_;
    QIODevice* captureIo_ = nullptr;
    QAudioFormat captureFormat_;
    std::unique_ptr<Resampler> captureResampler_;
    QByteArray captureBytes_;            // pode terminar com uma amostra parcial
    std::vector<float> captureMono_;     // na taxa do dispositivo
    std::vector<float> captureSamples_;  // em 16 kHz, aguardando um quadro completo

    std::unique_ptr<QAudioSink> sink_;
    QIODevice* outputIo_ = nullptr;
    QAudioFormat outputFormat_;
    std::unique_ptr<Resampler> outputResampler_;
    QByteArray outputBytes_;
    std::vector<float> outputMono_;
    QTimer outputTimer_;
    QElapsedTimer lastOpenAttempt_;
    bool outputErrorReported_ = false;

    JitterMixer mixer_;
    float gain_ = 1.0f;
};
