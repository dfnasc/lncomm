#pragma once

#include "jittermixer.h"
#include "resampler.h"
#include "sounds.h"

#include "lncomm/adpcm.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <deque>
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
    void setVolume(int percent);      // saída
    void setInputVolume(int percent); // só a voz; não altera os sons

    // Um id vazio, ou de um dispositivo desconectado, usa o padrão do sistema.
    // A saída muda na hora; a entrada, na próxima captura.
    void setInputDevice(const QByteArray& id);
    void setOutputDevice(const QByteArray& id);
    // Dispositivo realmente usado para o id, segundo a regra acima.
    static QAudioDevice findOutputDevice(const QByteArray& id);

    void playFrame(quint16 speaker, quint32 sequence, bool last, const lncomm::PcmFrame& frame,
                   int sampleRate);
    void clearPlayback();
    // Toca o beep no volume atual, mesmo sem conexão. É ignorado durante a
    // captura, para que o microfone não o transmita.
    void previewVolume();

    // O microfone só fica aberto entre startCapture() e stopCapture(). Nesse
    // período a reprodução fica muda (comunicação half-duplex), exceto pelo
    // som de início, encurtado. No áudio transmitido, o som toca inteiro, e a
    // voz entra sobre a ressonância, quando ele já acabou neste computador.
    bool startCapture();
    // Fecha o microfone e toca o som de fim. Os quadros finais continuam saindo
    // por frameCaptured(), no ritmo normal, até o marcado como último.
    void stopCapture();
    // Envia na hora o que faltar do fim da transmissão. Deve ser chamado antes
    // de trocar de canal ou desconectar.
    void flushEnding();

signals:
    void frameCaptured(const lncomm::PcmFrame& frame, bool last);
    void captureFailed();
    void errorOccurred(const QString& message);

private:
    void readCapture();
    void emitFrame(std::size_t sampleCount);
    void sendEndingFrame();

    void playSound(Sound sound, int delayFrames = 0);
    void openOutput();
    void closeOutput();
    void feedOutput();
    void renderBlock();

    QByteArray inputDeviceId_;
    QByteArray outputDeviceId_;

    std::unique_ptr<QAudioSource> source_;
    QIODevice* captureIo_ = nullptr;
    QAudioFormat captureFormat_;
    std::unique_ptr<Resampler> captureResampler_;
    QByteArray captureBytes_;            // pode terminar com uma amostra parcial
    std::vector<float> captureMono_;     // na taxa do dispositivo
    std::vector<float> captureSamples_;  // em 16 kHz, aguardando um quadro completo
    std::deque<lncomm::PcmFrame> outgoingSounds_; // a transmitir, misturados à voz
    int leadFrames_ = 0;                          // quadros a transmitir ainda sem a voz
    QTimer endingTimer_;                          // ativo durante o fim da transmissão
    float inputGain_ = 1.0f;

    std::unique_ptr<QAudioSink> sink_;
    QIODevice* outputIo_ = nullptr;
    QAudioFormat outputFormat_;
    std::unique_ptr<Resampler> outputResampler_;
    QByteArray outputBytes_;
    std::vector<float> outputMono_;
    QTimer outputTimer_; // ativo enquanto a saída estiver em uso
    QElapsedTimer lastOpenAttempt_;
    bool outputErrorReported_ = false;
    bool playbackActive_ = false; // entre startPlayback() e stopPlayback()
    QElapsedTimer lastPreview_;
    std::deque<lncomm::PcmFrame> localSounds_; // a tocar neste computador

    JitterMixer mixer_;
    float gain_ = 1.0f;
};
