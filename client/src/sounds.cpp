#include "sounds.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPeak = 0.35 * 32767.0; // igual em todos os sons

// O início é mais agudo que o fim, para diferenciá-los. Frequências em Hz.
constexpr double kStartFrequency = 587.33; // Ré5
constexpr double kEndFrequency = 466.16;   // Si bemol 4
constexpr double kBeepFrequency = 1000.0;

// Componentes do sino. Os agudos somem antes, o que deixa o som macio.
struct Partial {
    double ratio; // em relação à frequência principal
    double level;
    double decay; // segundos
};
constexpr Partial kPartials[] = {{1.0, 1.0, 0.20}, {2.0, 0.22, 0.09}, {3.0, 0.08, 0.04}};

std::vector<double> silence(int durationMs)
{
    return std::vector<double>(std::size_t(lncomm::kSampleRate / 1000 * durationMs));
}

double secondsAt(std::size_t sample)
{
    return double(sample) / lncomm::kSampleRate;
}

// Iguala o pico de todos os sons e os divide em quadros. A duração deve ser
// múltipla de 20 ms.
SoundFrames toFrames(const std::vector<double>& samples)
{
    double peak = 0;
    for (const double sample : samples)
        peak = std::max(peak, std::abs(sample));

    SoundFrames frames(samples.size() / lncomm::kFrameSamples);
    for (std::size_t i = 0; i < frames.size() * lncomm::kFrameSamples; ++i) {
        frames[i / lncomm::kFrameSamples][i % lncomm::kFrameSamples] =
            std::int16_t(std::lround(samples[i] / peak * kPeak));
    }
    return frames;
}

// "Tumm": um toque de sino macio que ressoa, no estilo dos avisos de avião.
SoundFrames chime(double frequency)
{
    constexpr double kAttack = 0.006;
    constexpr double kRelease = 0.150; // leva o fim da ressonância até o silêncio

    std::vector<double> samples = silence(600);
    const double end = secondsAt(samples.size() - 1);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double time = secondsAt(i);
        double sum = 0;
        for (const Partial& partial : kPartials) {
            sum += partial.level * std::exp(-time / partial.decay)
                * std::sin(2.0 * kPi * frequency * partial.ratio * time);
        }
        samples[i] = sum * std::min({1.0, time / kAttack, (end - time) / kRelease});
    }
    return toFrames(samples);
}

SoundFrames volumePreview()
{
    constexpr double kFade = 0.010;

    std::vector<double> samples = silence(120);
    const double end = secondsAt(samples.size() - 1);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double time = secondsAt(i);
        samples[i] = std::min({1.0, time / kFade, (end - time) / kFade})
            * std::sin(2.0 * kPi * kBeepFrequency * time);
    }
    return toFrames(samples);
}

} // namespace

const SoundFrames& soundFrames(Sound sound)
{
    static const SoundFrames start = chime(kStartFrequency);
    static const SoundFrames end = chime(kEndFrequency);
    static const SoundFrames preview = volumePreview();

    switch (sound) {
    case Sound::TransmitStart:
        return start;
    case Sound::TransmitEnd:
        return end;
    case Sound::VolumePreview:
        break;
    }
    return preview;
}
