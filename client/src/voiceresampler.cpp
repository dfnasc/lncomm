#include "voiceresampler.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

constexpr double kPi = 3.14159265358979323846;

// Em relação à menor das duas taxas. Com 48 coeficientes e atenuação de cerca de
// 70 dB, a transição vai de 0,41 a 0,50 (3,3 a 4 kHz, em 8 kHz).
constexpr std::size_t kTapsAtLowRate = 48;
constexpr double kCutoff = 0.455;
constexpr double kKaiserBeta = 6.8;

// Função de Bessel modificada de ordem zero, usada na janela de Kaiser.
double besselI0(double x)
{
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 30; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

} // namespace

VoiceResampler::VoiceResampler(int inputRate, int outputRate)
{
    const int divisor = std::gcd(inputRate, outputRate);
    up_ = std::size_t(outputRate / divisor);
    down_ = std::size_t(inputRate / divisor);

    // O filtro é projetado na taxa comum às duas: inputRate * up_.
    const std::size_t ratio = std::max(up_, down_);
    const std::size_t count = (kTapsAtLowRate * ratio + up_ - 1) / up_ * up_;
    tapsPerPhase_ = count / up_;
    taps_.resize(count);
    history_.assign(tapsPerPhase_ - 1, 0.0f);

    const double cutoff = kCutoff / double(ratio);
    const double center = double(count - 1) / 2.0;
    for (std::size_t phase = 0; phase < up_; ++phase) {
        float* taps = taps_.data() + phase * tapsPerPhase_;
        double sum = 0;
        for (std::size_t k = 0; k < tapsPerPhase_; ++k) {
            const double x = double(phase + k * up_) - center;
            const double sinc =
                x == 0.0 ? 2.0 * cutoff : std::sin(2.0 * kPi * cutoff * x) / (kPi * x);
            const double position = x / center;
            const double window =
                besselI0(kKaiserBeta * std::sqrt(std::max(0.0, 1.0 - position * position)))
                / besselI0(kKaiserBeta);
            taps[k] = float(sinc * window);
            sum += taps[k];
        }
        // Todas as fases com o mesmo ganho; diferenças criariam tons falsos.
        for (std::size_t k = 0; k < tapsPerPhase_; ++k)
            taps[k] = float(taps[k] / sum);
    }
}

void VoiceResampler::process(std::span<const float> input, std::span<float> output)
{
    const std::size_t previous = tapsPerPhase_ - 1;
    history_.insert(history_.end(), input.begin(), input.end());
    for (std::size_t i = 0; i < output.size(); ++i) {
        const std::size_t position = i * down_;
        const float* newest = history_.data() + previous + position / up_;
        const float* taps = taps_.data() + position % up_ * tapsPerPhase_;
        float sum = 0;
        for (std::size_t k = 0; k < tapsPerPhase_; ++k)
            sum += taps[k] * *(newest - k);
        output[i] = sum;
    }
    history_.erase(history_.begin(), history_.end() - std::ptrdiff_t(previous));
}
