// The sound output: Core Audio's output unit, whose thread runs the engine.
#pragma once

namespace frontline::sound {

// Whether there's to be an output at all: not if the app turned sound off
// (SetAudioOutput) or FRONTLINE_NO_AUDIO is set.
bool OutputWanted();

// Opens the output device, in 5.1 if the game asked (NativeSoundSurround) and it
// has the speakers. It follows the system's default from then on.
void OpenOutput();

}  // namespace frontline::sound
