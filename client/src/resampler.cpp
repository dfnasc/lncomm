#include "resampler.h"

#include <cmath>

Resampler::Resampler(int inputRate, int outputRate)
    : bypass_(inputRate == outputRate)
    , filter_(inputRate > outputRate)
    , step_(double(inputRate) / outputRate)
{
    if (filter_) {
        const double cutoff = 0.42 * outputRate;
        filters_[0] = lowPass(cutoff, inputRate, 0.5412);
        filters_[1] = lowPass(cutoff, inputRate, 1.3066);
    }
}

void Resampler::process(const float* input, std::size_t count, std::vector<float>& output)
{
    if (bypass_) {
        output.insert(output.end(), input, input + count);
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        float sample = input[i];
        if (filter_) {
            for (Biquad& biquad : filters_)
                sample = biquad.process(sample);
        }
        for (; position_ < 1.0; position_ += step_)
            output.push_back(previous_ + (sample - previous_) * float(position_));
        position_ -= 1.0;
        previous_ = sample;
    }
}

float Resampler::Biquad::process(float x)
{
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

Resampler::Biquad Resampler::lowPass(double cutoff, double rate, double q)
{
    const double w = 2.0 * 3.14159265358979323846 * cutoff / rate;
    const double alpha = std::sin(w) / (2.0 * q);
    const double cosine = std::cos(w);
    const double a0 = 1.0 + alpha;

    Biquad biquad;
    biquad.b0 = float((1.0 - cosine) / 2.0 / a0);
    biquad.b1 = float((1.0 - cosine) / a0);
    biquad.b2 = biquad.b0;
    biquad.a1 = float(-2.0 * cosine / a0);
    biquad.a2 = float((1.0 - alpha) / a0);
    return biquad;
}
