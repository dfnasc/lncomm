#pragma once

#include "lncomm/adpcm.h"

#include <vector>

// Identidade sonora: a transmissão começa com um toque de sino ("tumm") e
// termina com outro mais grave, gerados por código. O ajuste de volume usa um beep neutro,
// para não ser confundido com uma transmissão.
enum class Sound { TransmitStart, TransmitEnd, VolumePreview };

using SoundFrames = std::vector<lncomm::PcmFrame>;

// Os sons são gerados no primeiro uso, sempre com um número inteiro de quadros.
const SoundFrames& soundFrames(Sound sound);
