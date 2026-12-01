// Codec ADPCM (4 bits por amostra): reduz o PCM a 1/4 com baixo custo de CPU e
// sem adicionar latência. Cada quadro leva o estado inicial do preditor, então a
// perda de um pacote não afeta os seguintes.
//
// Há duas variantes com o mesmo formato. A comum é o IMA-ADPCM, que prevê cada
// amostra como igual à anterior. A adaptativa escolhe, a cada quadro, um preditor
// que usa as duas amostras anteriores. Com menos amostras por segundo, elas ficam
// mais diferentes entre si, e isso evita que o ruído aumente.
#pragma once

#include "lncomm/protocol.h"

#include <array>
#include <cstdint>
#include <span>

namespace lncomm {

// amostra anterior i16 | índice do passo u8 | preditor u8 (0 = IMA)
inline constexpr std::size_t kAdpcmHeaderSize = 4;
inline constexpr std::size_t kAdpcmFrameSize = kAdpcmHeaderSize + kFrameSamples / 2;

using PcmFrame = std::array<std::int16_t, kFrameSamples>;
using AdpcmFrame = std::array<std::uint8_t, kAdpcmFrameSize>;

constexpr std::size_t adpcmSize(std::size_t sampleCount)
{
    return kAdpcmHeaderSize + sampleCount / 2;
}

class AdpcmEncoder {
public:
    // Variante comum, entendida por todas as versões do cliente.
    AdpcmFrame encode(const PcmFrame& pcm);
    // Variante adaptativa. A quantidade de amostras precisa ser par, e "out"
    // precisa ter adpcmSize(pcm.size()) bytes.
    void encodeAdaptive(std::span<const std::int16_t> pcm, std::span<std::uint8_t> out);
    void reset();

private:
    int previous_ = 0;
    int index_ = 0;
};

// Decodifica as duas variantes. Falha se os dados forem inválidos ou não
// corresponderem exatamente à quantidade de amostras.
[[nodiscard]] bool adpcmDecode(std::span<const std::uint8_t> data, std::span<std::int16_t> pcm);

} // namespace lncomm
