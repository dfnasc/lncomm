#pragma once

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

    void push(quint16 speaker, quint32 sequence, bool last, const lncomm::PcmFrame& frame);
    // Produz os próximos 20 ms (silêncio se ninguém estiver falando).
    Output mix();
    void clear();

private:
    struct Stream {
        std::map<quint32, lncomm::PcmFrame> frames;
        std::optional<quint32> lastSequence; // fim da transmissão, se já conhecido
        lncomm::PcmFrame previous{};
        quint32 next = 0;
        int waited = 0;
        int missed = 0;
        bool playing = false;
    };

    // Retorna false quando a transmissão terminou.
    static bool mixStream(Stream& stream, Output& output);

    std::map<quint16, Stream> streams_;
};
