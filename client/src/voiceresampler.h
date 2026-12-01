#pragma once

#include <cstddef>
#include <span>
#include <vector>

// Conversor entre as taxas de amostragem da voz (8, 12 e 16 kHz), com filtro FIR
// polifásico. Ao contrário do Resampler, usado com os dispositivos de áudio,
// praticamente elimina os agudos falsos que soariam como chiado nessas taxas.
// Somado nas duas pontas, o atraso é de cerca de 6 ms em 8 kHz.
class VoiceResampler
{
public:
    VoiceResampler(int inputRate, int outputRate);

    // Converte um trecho contínuo. O tamanho da entrada precisa corresponder a
    // um número inteiro de amostras na saída, como em um quadro de 20 ms, e
    // "output" precisa ter exatamente esse tamanho.
    void process(std::span<const float> input, std::span<float> output);

private:
    std::size_t up_;   // a taxa é multiplicada por up_ e dividida por down_
    std::size_t down_;
    std::size_t tapsPerPhase_;
    std::vector<float> taps_;    // agrupados por fase
    std::vector<float> history_; // últimas entradas, seguidas do trecho atual
};
