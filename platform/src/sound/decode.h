// The disc's two sample codecs, decoded a run at a time from memory, plain so
// they're tested without the game (tests/mixertest). Output is float at 16-bit
// scale.
#pragma once

#include <cstdint>

#include "frontline/sound.h"

namespace frontline::sound {

// DSP ADPCM, as the console's DSP decodes it (integer, bit for bit).
struct AdpcmDecoder {
    const uint8_t* data;
    int pos;  // the next sample
    int last;  // the last sample before it ends or loops
    int loopStart;  // below 0: no loop
    int16_t coefs[16];
    int16_t loopHistory[2];
    int h1, h2;

    void Start(const NativeSound& sound);
    // Returns how many it wrote: fewer than count only at the end.
    int Read(float* out, int count);
};

constexpr int kXaBlockSamples = 28;
constexpr int kXaBlockBytes = 15;

// Decodes one block; h1 and h2 are the last two samples, the later first.
void DecodeXaBlock(const uint8_t* block, float* out, float& h1, float& h2);

struct XaDecoder {
    const uint8_t* data;
    int pos, samples;
    float h1, h2;
    float block[kXaBlockSamples];

    void Start(const NativeSound& sound);
    int Read(float* out, int count);
};

}  // namespace frontline::sound
