#include "speakers.h"

#include <CoreAudioTypes/CoreAudioTypes.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace frontline::sound {

bool Output::operator==(const Output& o) const {
    return rate == o.rate && surround == o.surround && center == o.center && channels == o.channels &&
           std::memcmp(speaker, o.speaker, channels) == 0;
}

Output PlanOutput(double rate, const uint32_t* labels, int channels, bool surround) {
    Output stereo;
    stereo.rate = rate;
    if (!surround || channels < 4 || channels > kMostChannels) {
        return stereo;
    }
    // Where each speaker is, by the labels it may go under, the best first.
    // With 7.1's two pairs, 5.1's are the ones at the sides.
    static const uint32_t kLabels[NATIVE_SPEAKERS][3] = {
        {kAudioChannelLabel_Left},
        {kAudioChannelLabel_Right},
        {kAudioChannelLabel_Center},
        {kAudioChannelLabel_LFEScreen},
        {kAudioChannelLabel_LeftSurround, kAudioChannelLabel_LeftSurroundDirect, kAudioChannelLabel_RearSurroundLeft},
        {kAudioChannelLabel_RightSurround, kAudioChannelLabel_RightSurroundDirect, kAudioChannelLabel_RearSurroundRight},
    };
    Output out;
    out.rate = rate;
    out.surround = true;
    out.channels = channels;
    std::fill(out.speaker, out.speaker + kMostChannels, (int8_t)-1);
    bool have[NATIVE_SPEAKERS] = {};
    for (int s = 0; s < NATIVE_SPEAKERS; s++) {
        for (int l = 0; l < 3 && !have[s] && kLabels[s][l] != 0; l++) {
            for (int c = 0; c < channels && !have[s]; c++) {
                if (labels[c] == kLabels[s][l]) {
                    out.speaker[c] = (int8_t)s;
                    have[s] = true;
                }
            }
        }
    }
    if (!have[NATIVE_SPEAKER_LEFT] || !have[NATIVE_SPEAKER_RIGHT] || !have[NATIVE_SPEAKER_BACK_LEFT] ||
        !have[NATIVE_SPEAKER_BACK_RIGHT]) {
        return stereo;
    }
    out.center = have[NATIVE_SPEAKER_CENTER];
    return out;
}

void PanAround(double degrees, float pan[NATIVE_SPEAKERS]) {
    // Clockwise from straight ahead (ITU-R BS.775).
    static const struct {
        double at;
        int speaker;
    } kRing[] = {
        {0.0, NATIVE_SPEAKER_CENTER},       {30.0, NATIVE_SPEAKER_RIGHT}, {110.0, NATIVE_SPEAKER_BACK_RIGHT},
        {250.0, NATIVE_SPEAKER_BACK_LEFT}, {330.0, NATIVE_SPEAKER_LEFT}, {360.0, NATIVE_SPEAKER_CENTER},
    };
    std::memset(pan, 0, sizeof(float) * NATIVE_SPEAKERS);
    degrees = std::fmod(degrees, 360.0);
    degrees += degrees < 0.0 ? 360.0 : 0.0;
    int i = 0;
    while (i < 4 && degrees >= kRing[i + 1].at) {
        i++;
    }
    const double along = (degrees - kRing[i].at) / (kRing[i + 1].at - kRing[i].at) * M_PI_2;
    pan[kRing[i].speaker] = (float)std::cos(along);
    pan[kRing[i + 1].speaker] = (float)std::sin(along);
}

}  // namespace frontline::sound
