// The one native mixer, as the emulated DSP's frame clock (audio.cpp) runs it
// until E5.2 gives it the output device's own thread.
#pragma once

#include <cstdint>

#include "frontline/sound.h"

namespace frontline::sound {

constexpr int kFrame = 160;  // 5 ms at 32 kHz, the DSP's frame

// Sets the mixer up (once), unless only the old ones run.
void Start();

// NATIVE_MIXER_NEW: a frame of every voice, added to the DSP's three buses.
void RenderFrame(int32_t* left, int32_t* right, int32_t* surround);

// Silence, for the in-place reboot (no game thread and no frame is running).
void Reset();

}  // namespace frontline::sound
