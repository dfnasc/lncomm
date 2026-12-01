#pragma once

#include "voiceresampler.h"

#include "lncomm/adpcm.h"

#include <QtGlobal>

#include <array>
#include <map>
#include <optional>

// Um buffer de jitter por pessoa falando, com a soma de todos na saída.
// Reordena pacotes, disfarça perdas curtas e limita o atraso acumulado.
class JitterMixer
{
public:
    using Output = std::array<float, lncomm::kFrameSamples>;

    // Abaixo de 16 kHz, só o início de "frame" é usado. A conversão para 16 kHz é
    // feita na reprodução, com os quadros já em ordem, para ser contínua.
    void push(quint16 speaker, quint32 sequence, bool last, const lncomm::PcmFrame& frame,
              int sampleRate = lncomm::kSampleRate);
    // Produz os próximos 20 ms (silêncio se ninguém estiver falando).
    Output mix();
    void clear();

private:
    struct Frame {
        lncomm::PcmFrame samples{};
        int sampleRate = lncomm::kSampleRate;
    };

    struct Stream {
        std::map<quint32, Frame> frames;
        std::optional<quint32> lastSequence; // fim da transmissão, se já conhecido
        Frame previous;
        std::optional<VoiceResampler> upsampler;
        int upsamplerRate = 0;
        quint32 next = 0;
        int waited = 0;
        int missed = 0;
        bool playing = false;
    };

    // Retorna false quando a transmissão terminou.
    static bool mixStream(Stream& stream, Output& output);
    static void add(Stream& stream, const Frame& frame, float gain, Output& output);

    std::map<quint16, Stream> streams_;
};
