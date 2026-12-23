// The last step before the output: how loud it all is, and what's too loud for
// the output brought down.
//
// The limiter turns everything down for as long as something is too loud, so in
// a big battle turning a gun up only turns the rest down. The squeeze takes the
// tops first: they're rounded off, a little like tape, and the limiter only
// starts that much later. It's what makes a battle loud rather than quiet with
// peaks; too much of it sounds rough.
#pragma once

#include "limiter.h"

namespace frontline::sound {

class Master {
public:
    void SetRate(double rate);
    void Reset();  // back to silence, as loud as it comes, no squeeze

    // `gain` for everything, and how far past the ceiling the rounding reaches
    // (1 not at all: then only the limiter works). Moves there over a tenth of a
    // second. The mixing side.
    void Set(float gain, float squeeze);

    // `count` frames of the channels (16-bit scale), in place. Without
    // `limit`, only the gain.
    void Process(float* const* channels, int numChannels, int count, bool limit = true);

    float Gain() const { return m_limiter.Gain(); }  // the limiter's

    static float Round(float x, float squeeze);

private:
    Limiter m_limiter;
    double m_rate = 48000.0;
    float m_gain = 1.0f, m_squeeze = 1.0f;  // moving to:
    float m_toGain = 1.0f, m_toSqueeze = 1.0f;
};

}  // namespace frontline::sound
