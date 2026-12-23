#include "master.h"

#include <algorithm>
#include <cmath>

namespace frontline::sound {

void Master::SetRate(double rate) {
    m_rate = rate;
    m_limiter.SetRate(rate);
}

void Master::Reset() {
    m_limiter.Reset();
    m_gain = m_toGain = 1.0f;
    m_squeeze = m_toSqueeze = 1.0f;
}

void Master::Set(float gain, float squeeze) {
    m_toGain = std::max(gain, 0.0f);
    m_toSqueeze = std::max(squeeze, 1.0f);
}

// Untouched up to half the ceiling, then ever flatter, to reach the ceiling at
// `squeeze` times it.
float Master::Round(float x, float squeeze) {
    constexpr float kFrom = 0.5f * Limiter::kCeiling;
    const float size = std::fabs(x);
    if (size <= kFrom || squeeze <= 1.0f) {
        return x;
    }
    const float in = Limiter::kCeiling * squeeze - kFrom, out = Limiter::kCeiling - kFrom;
    const float at = std::min((size - kFrom) / in, 1.0f), steep = in / out;
    return std::copysign(kFrom + out * steep * at / (1.0f + (steep - 1.0f) * at), x);
}

void Master::Process(float* const* channels, int numChannels, int count, bool limit) {
    const auto move = [&](float now, float to) {
        const float next = now + (to - now) * std::min(1.0f, (float)(count / (0.03 * m_rate)));
        return std::fabs(next - to) < 1e-4f ? to : next;
    };
    const float fromGain = m_gain, fromSqueeze = m_squeeze;
    m_gain = move(m_gain, m_toGain);
    m_squeeze = move(m_squeeze, m_toSqueeze);
    // The limiter works at the squeeze's height: scaled down before it and up
    // again after. (Before and after are 1.5 ms apart, too short to tell.)
    const auto scale = [&](float from, float to) {
        if (from == 1.0f && to == 1.0f) {
            return;
        }
        for (int c = 0; c < numChannels; c++) {
            for (int i = 0; i < count; i++) {
                channels[c][i] *= from + (to - from) * (float)(i + 1) / (float)count;
            }
        }
    };
    scale(fromGain / fromSqueeze, m_gain / m_squeeze);
    if (limit) {
        m_limiter.Process(channels, numChannels, count);
    }
    scale(fromSqueeze, m_squeeze);
    if (m_squeeze > 1.0f && limit) {
        for (int c = 0; c < numChannels; c++) {
            for (int i = 0; i < count; i++) {
                channels[c][i] = Round(channels[c][i], m_squeeze);
            }
        }
    }
}

}  // namespace frontline::sound
