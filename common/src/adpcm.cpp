#include "lncomm/adpcm.h"

#include <algorithm>

namespace lncomm {
namespace {

constexpr std::array<int, 89> kSteps = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

constexpr std::array<int, 8> kIndexAdjust = {-1, -1, -1, -1, 2, 4, 6, 8};

// Aplica um código de 4 bits ao estado. Usado pelas duas pontas, o que mantém
// codificador e decodificador sempre sincronizados.
void applyCode(int code, int& predictor, int& index)
{
    const int step = kSteps[std::size_t(index)];
    int diff = step >> 3;
    if (code & 4)
        diff += step;
    if (code & 2)
        diff += step >> 1;
    if (code & 1)
        diff += step >> 2;
    predictor = std::clamp(predictor + ((code & 8) ? -diff : diff), -32768, 32767);
    index = std::clamp(index + kIndexAdjust[std::size_t(code & 7)], 0, int(kSteps.size()) - 1);
}

int encodeSample(int sample, int& predictor, int& index)
{
    int step = kSteps[std::size_t(index)];
    int diff = sample - predictor;
    int code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    for (int bit = 4; bit != 0; bit >>= 1) {
        if (diff >= step) {
            code |= bit;
            diff -= step;
        }
        step >>= 1;
    }
    applyCode(code, predictor, index);
    return code;
}

} // namespace

AdpcmFrame AdpcmEncoder::encode(const PcmFrame& pcm)
{
    AdpcmFrame out{};
    const auto predictor = std::uint16_t(std::int16_t(predictor_));
    out[0] = std::uint8_t(predictor);
    out[1] = std::uint8_t(predictor >> 8);
    out[2] = std::uint8_t(index_);

    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        const int low = encodeSample(pcm[i], predictor_, index_);
        const int high = encodeSample(pcm[i + 1], predictor_, index_);
        out[kAdpcmHeaderSize + i / 2] = std::uint8_t(low | (high << 4));
    }
    return out;
}

void AdpcmEncoder::reset()
{
    predictor_ = 0;
    index_ = 0;
}

bool adpcmDecode(std::span<const std::uint8_t> data, PcmFrame& pcm)
{
    if (data.size() != kAdpcmFrameSize || data[2] >= kSteps.size())
        return false;

    int predictor = std::int16_t(std::uint16_t(data[0] | (data[1] << 8)));
    int index = data[2];
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        const int byte = data[kAdpcmHeaderSize + i / 2];
        applyCode(byte & 0x0f, predictor, index);
        pcm[i] = std::int16_t(predictor);
        applyCode(byte >> 4, predictor, index);
        pcm[i + 1] = std::int16_t(predictor);
    }
    return true;
}

} // namespace lncomm
