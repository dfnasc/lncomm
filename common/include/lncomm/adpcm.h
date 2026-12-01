// Codec IMA-ADPCM (4 bits por amostra): reduz o PCM a 1/4 com custo de CPU
// desprezível e sem adicionar latência. Cada quadro leva o estado inicial do
// preditor, então a perda de um pacote não afeta os seguintes.
#pragma once

#include "lncomm/protocol.h"

#include <array>
#include <cstdint>
#include <span>

namespace lncomm {

inline constexpr std::size_t kAdpcmHeaderSize = 4; // preditor i16 | índice u8 | reservado u8
inline constexpr std::size_t kAdpcmFrameSize = kAdpcmHeaderSize + kFrameSamples / 2;

using PcmFrame = std::array<std::int16_t, kFrameSamples>;
using AdpcmFrame = std::array<std::uint8_t, kAdpcmFrameSize>;

class AdpcmEncoder {
public:
    AdpcmFrame encode(const PcmFrame& pcm);
    void reset();

private:
    int predictor_ = 0;
    int index_ = 0;
};

[[nodiscard]] bool adpcmDecode(std::span<const std::uint8_t> data, PcmFrame& pcm);

} // namespace lncomm
