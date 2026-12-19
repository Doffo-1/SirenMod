// SirenMod - Optional lightweight WinMM emergency siren synthesizer (fallback only).
// Plays ONLY when strobe siren is active AND native game siren audio is NOT already playing.
#pragma once

#include "config.h"

namespace sm::audio {

// Pure waveform sample step (exposed for unit tests).
// Advances phase in [0, 2*pi) and returns normalized sample in [-1.0, 1.0].
float nextSample(double& phase, double& lfoPhase, int tone, double sampleRate);

void start();
void stop();
void setState(bool active, int tone, float volume);

}  // namespace sm::audio
