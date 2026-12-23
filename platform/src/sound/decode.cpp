#include "decode.h"

#include <algorithm>
#include <cstring>

namespace frontline::sound {

void AdpcmDecoder::Start(const NativeSound& sound) {
    data = static_cast<const uint8_t*>(sound.data);
    pos = 0;
    const bool loops = sound.loopEnd >= 0 && sound.loopStart >= 0 && sound.loopStart <= sound.loopEnd;
    last = (loops ? sound.loopEnd : sound.samples) - (loops ? 0 : 1);
    loopStart = loops ? sound.loopStart : -1;
    std::memcpy(coefs, sound.coefs, sizeof(coefs));
    std::memcpy(loopHistory, sound.loopHistory, sizeof(loopHistory));
    h1 = h2 = 0;
}

int AdpcmDecoder::Read(float* out, int count) {
    int done = 0;
    while (done < count) {
        if (pos > last) {
            if (loopStart < 0) {
                break;
            }
            pos = loopStart;
            h1 = loopHistory[0];
            h2 = loopHistory[1];
        }
        const uint8_t* block = data + pos / 14 * 8;
        int in = pos % 14;
        const int n = std::min({14 - in, count - done, last + 1 - pos});
        const int scale = block[0] & 0xF, filter = (block[0] >> 4) & 7;
        const int c1 = coefs[filter * 2], c2 = coefs[filter * 2 + 1];
        for (int i = 0; i < n; i++, in++) {
            const int byte = block[1 + in / 2];
            const int nibble = ((in & 1) != 0 ? byte & 0xF : byte >> 4);
            int v = ((nibble >= 8 ? nibble - 16 : nibble) * (1 << scale)) + ((0x400 + c1 * h1 + c2 * h2) >> 11);
            v = std::clamp(v, -0x8000, 0x7FFF);
            h2 = h1;
            h1 = v;
            out[done + i] = (float)v;
        }
        pos += n;
        done += n;
    }
    return done;
}

void DecodeXaBlock(const uint8_t* block, float* out, float& h1, float& h2) {
    static constexpr float kFirst[4] = {0.0f, 0.9375f, 1.796875f, 1.53125f};
    static constexpr float kSecond[4] = {0.0f, 0.0f, -0.8125f, -0.859375f};
    const int filter = (block[0] >> 4) & 3, shift = block[0] & 0xF;
    const float scale = shift <= 12 ? (float)(1 << (12 - shift)) : 0.0f;
    for (int i = 0; i < kXaBlockSamples; i++) {
        const int byte = block[1 + i / 2];
        const int nibble = (i & 1) != 0 ? byte & 0xF : byte >> 4;
        const float v = h1 * kFirst[filter] + (float)(nibble >= 8 ? nibble - 16 : nibble) * scale + h2 * kSecond[filter];
        h2 = h1;
        h1 = v;
        out[i] = v;
    }
}

void XaDecoder::Start(const NativeSound& sound) {
    data = static_cast<const uint8_t*>(sound.data);
    pos = 0;
    samples = sound.samples;
    h1 = h2 = 0.0f;
}

int XaDecoder::Read(float* out, int count) {
    int done = 0;
    while (done < count && pos < samples) {
        const int in = pos % kXaBlockSamples;
        if (in == 0) {
            DecodeXaBlock(data + pos / kXaBlockSamples * kXaBlockBytes, block, h1, h2);
        }
        const int n = std::min({kXaBlockSamples - in, count - done, samples - pos});
        std::memcpy(out + done, block + in, n * sizeof(float));
        pos += n;
        done += n;
    }
    return done;
}

}  // namespace frontline::sound
