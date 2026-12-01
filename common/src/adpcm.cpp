#include "lncomm/adpcm.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

// Pesos das duas amostras anteriores na previsão. O byte do preditor guarda a
// posição de cada peso em uma grade de 16 x 16 (primeiro peso nos bits altos). O
// valor 0 fica reservado para o IMA-ADPCM. Tudo em inteiros, para que o resultado
// seja idêntico em qualquer computador.
constexpr int kWeightShift = 6; // pesos em 1/64
constexpr int kWeightScale = 1 << kWeightShift;
constexpr int kGridSize = 16;
constexpr int kFirstBase = 4;
constexpr int kFirstStep = 8;
constexpr int kSecondBase = 8;
constexpr int kSecondStep = -4;

struct Weights {
    int first;
    int second;
};

constexpr Weights weightsFor(int predictor)
{
    if (predictor == 0)
        return {kWeightScale, 0};
    return {kFirstBase + kFirstStep * (predictor / kGridSize),
            kSecondBase + kSecondStep * (predictor % kGridSize)};
}

struct State {
    int previous;
    int beforePrevious; // não é transmitida: cada quadro a inicia igual à anterior
    int index;
};

int predict(const State& state, Weights weights)
{
    const int sum = weights.first * state.previous + weights.second * state.beforePrevious;
    return std::clamp((sum + kWeightScale / 2) >> kWeightShift, -32768, 32767);
}

// Aplica um código de 4 bits ao estado. Usado pelas duas pontas, o que mantém
// codificador e decodificador sempre sincronizados.
void applyCode(int code, int predicted, State& state)
{
    const int step = kSteps[std::size_t(state.index)];
    int diff = step >> 3;
    if (code & 4)
        diff += step;
    if (code & 2)
        diff += step >> 1;
    if (code & 1)
        diff += step >> 2;
    state.beforePrevious = state.previous;
    state.previous = std::clamp(predicted + ((code & 8) ? -diff : diff), -32768, 32767);
    state.index = std::clamp(state.index + kIndexAdjust[std::size_t(code & 7)], 0,
                             int(kSteps.size()) - 1);
}

int encodeSample(int sample, Weights weights, State& state)
{
    const int predicted = predict(state, weights);
    int step = kSteps[std::size_t(state.index)];
    int diff = sample - predicted;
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
    applyCode(code, predicted, state);
    return code;
}

void encodeFrame(std::span<const std::int16_t> pcm, int predictor, int& previous, int& index,
                 std::span<std::uint8_t> out)
{
    const auto header = std::uint16_t(std::int16_t(previous));
    out[0] = std::uint8_t(header);
    out[1] = std::uint8_t(header >> 8);
    out[2] = std::uint8_t(index);
    out[3] = std::uint8_t(predictor);

    const Weights weights = weightsFor(predictor);
    State state{previous, previous, index};
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        const int low = encodeSample(pcm[i], weights, state);
        const int high = encodeSample(pcm[i + 1], weights, state);
        out[kAdpcmHeaderSize + i / 2] = std::uint8_t(low | (high << 4));
    }
    previous = state.previous;
    index = state.index;
}

// Erro ao codificar o quadro com um preditor. Desiste ao alcançar "limit".
std::int64_t encodingError(std::span<const std::int16_t> pcm, int predictor, int previous,
                           int index, std::int64_t limit)
{
    const Weights weights = weightsFor(predictor);
    State state{previous, previous, index};
    std::int64_t error = 0;
    for (const int sample : pcm) {
        encodeSample(sample, weights, state);
        const std::int64_t difference = sample - state.previous;
        error += difference * difference;
        if (error >= limit)
            break;
    }
    return error;
}

// Calcula os pesos ideais para o sinal original (mínimos quadrados) e testa, com
// o codificador, os pontos da grade em volta deles e o IMA-ADPCM.
int choosePredictor(std::span<const std::int16_t> pcm, int previous, int index)
{
    constexpr int kRadius = 2;

    double r11 = 1, r22 = 1, r12 = 0, r01 = 0, r02 = 0; // 1 evita divisão por zero
    for (std::size_t i = 2; i < pcm.size(); ++i) {
        const double x0 = pcm[i], x1 = pcm[i - 1], x2 = pcm[i - 2];
        r11 += x1 * x1;
        r22 += x2 * x2;
        r12 += x1 * x2;
        r01 += x0 * x1;
        r02 += x0 * x2;
    }
    const double determinant = r11 * r22 - r12 * r12;
    const double first = (r01 * r22 - r02 * r12) / determinant * kWeightScale;
    const double second = (r02 * r11 - r01 * r12) / determinant * kWeightScale;
    const auto nearest = [](double weight, int base, int step) {
        return int(std::lround(std::clamp((weight - base) / step, 0.0, double(kGridSize - 1))));
    };
    const int row = nearest(first, kFirstBase, kFirstStep);
    const int column = nearest(second, kSecondBase, kSecondStep);

    int best = 0;
    std::int64_t bestError =
        encodingError(pcm, 0, previous, index, std::numeric_limits<std::int64_t>::max());
    for (int i = std::max(0, row - kRadius); i <= std::min(kGridSize - 1, row + kRadius); ++i) {
        for (int j = std::max(0, column - kRadius); j <= std::min(kGridSize - 1, column + kRadius);
             ++j) {
            const int predictor = i * kGridSize + j;
            const std::int64_t error = encodingError(pcm, predictor, previous, index, bestError);
            if (error < bestError) {
                best = predictor;
                bestError = error;
            }
        }
    }
    return best;
}

} // namespace

AdpcmFrame AdpcmEncoder::encode(const PcmFrame& pcm)
{
    AdpcmFrame out{};
    encodeFrame(pcm, 0, previous_, index_, out);
    return out;
}

void AdpcmEncoder::encodeAdaptive(std::span<const std::int16_t> pcm, std::span<std::uint8_t> out)
{
    encodeFrame(pcm, choosePredictor(pcm, previous_, index_), previous_, index_, out);
}

void AdpcmEncoder::reset()
{
    previous_ = 0;
    index_ = 0;
}

bool adpcmDecode(std::span<const std::uint8_t> data, std::span<std::int16_t> pcm)
{
    if (data.size() != adpcmSize(pcm.size()) || data[2] >= kSteps.size())
        return false;

    const int previous = std::int16_t(std::uint16_t(data[0] | (data[1] << 8)));
    State state{previous, previous, data[2]};
    const Weights weights = weightsFor(data[3]);
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        const int byte = data[kAdpcmHeaderSize + i / 2];
        applyCode(byte & 0x0f, predict(state, weights), state);
        pcm[i] = std::int16_t(state.previous);
        applyCode(byte >> 4, predict(state, weights), state);
        pcm[i + 1] = std::int16_t(state.previous);
    }
    return true;
}

} // namespace lncomm
