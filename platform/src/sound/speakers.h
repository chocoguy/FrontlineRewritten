// The speakers: which of an output device's channels are ours to use, and how
// a sound around the listener is spread over 5.1's. Plain, so it's tested
// without a device (tests/mixertest).
#pragma once

#include <cstdint>

#include "frontline/sound.h"

namespace frontline::sound {

constexpr int kMostChannels = 32;  // of a device

// How the output is opened: as stereo, or with a channel for each of the
// device's, some of them speakers of ours.
struct Output {
    double rate = 48000.0;
    bool surround = false;
    bool center = false;  // surround: there's a center speaker (else left and right share it)
    int channels = 2;
    int8_t speaker[kMostChannels] = {NATIVE_SPEAKER_LEFT, NATIVE_SPEAKER_RIGHT};  // each channel's; -1 none

    bool operator==(const Output& o) const;
};

// The output for a device whose channels carry these labels (Core Audio's
// kAudioChannelLabel_*; the system knows them from Audio MIDI Setup or HDMI).
// It's surround if that's wanted and the device has speakers in front and
// behind. A device with many channels that aren't laid out as speakers, such
// as a studio interface, stays stereo.
Output PlanOutput(double rate, const uint32_t* labels, int channels, bool surround);

// A sound `degrees` to the right of straight ahead, between the two nearest of
// 5.1's speakers, at constant power.
void PanAround(double degrees, float pan[NATIVE_SPEAKERS]);

}  // namespace frontline::sound
