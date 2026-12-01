#pragma once

#include <array>
#include <cstddef>
#include <vector>

// Conversor de taxa contínuo para áudio mono: interpolação linear, precedida
// por um passa-baixas (Butterworth de 4ª ordem) ao reduzir a taxa.
class Resampler
{
public:
    Resampler(int inputRate, int outputRate);

    // Acrescenta as amostras convertidas em "output".
    void process(const float* input, std::size_t count, std::vector<float>& output);

private:
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z1 = 0, z2 = 0;
        float process(float x);
    };
    static Biquad lowPass(double cutoff, double rate, double q);

    bool bypass_;
    bool filter_;
    std::array<Biquad, 2> filters_;
    double step_;
    double position_ = 0; // posição entre a amostra anterior e a atual
    float previous_ = 0;
};
