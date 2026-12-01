#include "jittermixer.h"

#include <span>

namespace {

constexpr std::size_t kPrebufferFrames = 3; // 60 ms
constexpr std::size_t kMaxFrames = 12;      // 240 ms
constexpr int kMaxPrebufferWait = 6;
constexpr int kMaxConcealed = 3;
constexpr int kMaxMissed = 15; // 300 ms sem pacotes encerra a transmissão
constexpr quint32 kRestartGap = 100;

} // namespace

void JitterMixer::push(quint16 speaker, quint32 sequence, bool last, const lncomm::PcmFrame& frame,
                       int sampleRate)
{
    Stream& stream = streams_[speaker];
    if (stream.playing && sequence < stream.next) {
        if (stream.next - sequence < kRestartGap)
            return; // chegou tarde demais
        stream = Stream{}; // a pessoa reconectou e a numeração recomeçou
    }

    // Início de outra transmissão antes do fim desta: segue sem interrupção.
    if (stream.lastSequence && sequence > *stream.lastSequence)
        stream.lastSequence.reset();
    if (last)
        stream.lastSequence = sequence;

    stream.frames.emplace(sequence, Frame{frame, sampleRate});
    if (stream.frames.size() > kMaxFrames) {
        // Rajada após travamento da rede: descarta o mais antigo e volta ao
        // atraso normal.
        while (stream.frames.size() > kPrebufferFrames)
            stream.frames.erase(stream.frames.begin());
        stream.next = stream.frames.begin()->first;
    }
}

JitterMixer::Output JitterMixer::mix()
{
    Output output{};
    for (auto it = streams_.begin(); it != streams_.end();) {
        if (mixStream(it->second, output))
            ++it;
        else
            it = streams_.erase(it);
    }
    return output;
}

void JitterMixer::clear()
{
    streams_.clear();
}

void JitterMixer::add(Stream& stream, const Frame& frame, float gain, Output& output)
{
    Output samples;
    const std::size_t count = std::size_t(frame.sampleRate) * samples.size() / lncomm::kSampleRate;
    for (std::size_t i = 0; i < count; ++i)
        samples[i] = float(frame.samples[i]) * gain / 32768.0f;

    if (frame.sampleRate == lncomm::kSampleRate) {
        stream.upsampler.reset();
    } else {
        if (!stream.upsampler || stream.upsamplerRate != frame.sampleRate) {
            stream.upsampler.emplace(frame.sampleRate, lncomm::kSampleRate);
            stream.upsamplerRate = frame.sampleRate;
        }
        Output converted;
        stream.upsampler->process(std::span<const float>(samples).first(count), converted);
        samples = converted;
    }
    for (std::size_t i = 0; i < output.size(); ++i)
        output[i] += samples[i];
}

bool JitterMixer::mixStream(Stream& stream, Output& output)
{
    if (!stream.playing) {
        ++stream.waited;
        if (stream.frames.size() < kPrebufferFrames && !stream.lastSequence
            && stream.waited < kMaxPrebufferWait) {
            return true;
        }
        stream.playing = true;
        stream.next = stream.frames.begin()->first;
    }

    const auto frame = stream.frames.find(stream.next);
    if (frame != stream.frames.end()) {
        add(stream, frame->second, 1.0f, output);
        stream.previous = frame->second;
        stream.frames.erase(frame);
        stream.missed = 0;
        ++stream.next;
    } else {
        ++stream.missed;
        // Repete o último quadro, cada vez mais baixo, e depois silencia.
        const bool conceal = stream.missed <= kMaxConcealed;
        add(stream, stream.previous, conceal ? 0.6f / float(stream.missed) : 0.0f, output);

        if (stream.frames.empty()) {
            // Nada na fila: pode ser só atraso, então não avança a posição.
            if (stream.missed > kMaxMissed)
                return false;
        } else if (stream.missed > kMaxConcealed) {
            stream.next = stream.frames.begin()->first; // lacuna grande: pula
        } else {
            ++stream.next; // pacote perdido
        }
    }
    return !stream.lastSequence || stream.next <= *stream.lastSequence;
}
