// The one mixer and what stands between it and the output: the fold to the
// speakers there are, the limiter, the recording and the health log. The
// output device's thread runs it (output.cpp), so a busy game can't hold the
// sound up. When no device does, the game's clock runs it instead, silently
// (Tick): sounds must go on ending, since the game waits for them.
//
// One lock keeps the two sides of the mixing apart (a render, a change of
// rate, letting go of samples). It's an unfair lock, which lends the holder
// the waiting thread's priority, and the game's side holds it for microseconds.
// The game's own calls (frontline/sound.h) don't take it, but for
// NativeSoundRelease.
#pragma once

#include <cstdint>

#include "frontline/sound.h"
#include "speakers.h"

namespace frontline::sound {

constexpr int kTicksPerSecond = 100;

// Sets the mixer up (once). `device`: an output is to run it.
void StartEngine(bool device);

// The device's rate and speakers, before it starts and whenever they change.
void SetOutput(const Output& output);

// The output device's thread: the next `frames` frames, full scale 1, for each
// speaker (NATIVE_SPEAKER_*): the first two, or with surround all of them.
void Render(float* const* speakers, int frames);

// The game's clock, kTicksPerSecond times a second: mixes if the device
// doesn't, writes the recording out and prints the log.
void Tick();

// Silence, for the in-place reboot (no game thread is running).
void ResetEngine();

}  // namespace frontline::sound
