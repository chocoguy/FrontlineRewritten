#include "limiter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace frontline::sound {

void Limiter::SetRate(double rate) {
    rate = std::clamp(rate, 8000.0, kHighestRate);
    m_lookahead = (int)std::lround(rate * kLookaheadSeconds);
    m_release = 1.0 - std::exp(-1.0 / (kReleaseSeconds * rate));
    Reset();
}

void Limiter::Reset() {
    std::memset(m_delay, 0, sizeof(m_delay));
    std::fill(m_need, m_need + kMost, 1.0f);
    std::fill(m_held, m_held + kMost, 1.0);
    m_pos = 0;
    m_needBelow = 0;
    m_heldSum = m_lookahead;
    m_heldBelow = 0;
    m_released = 1.0;
    m_gain = 1.0f;
}

void Limiter::Process(float* const* channels, int numChannels, int count) {
    for (int i = 0; i < count; i++) {
        // This frame's need, and the smallest over the lookahead.
        float peak = 0.0f;
        for (int c = 0; c < numChannels; c++) {
            peak = std::max(peak, std::fabs(channels[c][i]));
        }
        const float own = peak > kCeiling ? kCeiling / peak : 1.0f;
        m_needBelow += (own < 1.0f) - (m_need[m_pos] < 1.0f);
        m_need[m_pos] = own;
        const float need = m_needBelow == 0 ? 1.0f : *std::min_element(m_need, m_need + m_lookahead);

        // Down at once to the need held over the lookahead, back up slowly.
        if (need < m_released) {
            m_released = need;
        } else if (m_released < 1.0) {
            m_released += (need - m_released) * m_release;
            if (m_released > 0.99999) {
                m_released = 1.0;
            }
        }

        // Smoothed over the lookahead: its average reaches each peak's need
        // as that peak leaves the delay.
        const double old = m_held[m_pos];
        m_heldSum += m_released - old;
        m_heldBelow += (m_released < 1.0) - (old < 1.0);
        m_held[m_pos] = m_released;
        if (m_heldBelow == 0) {
            m_heldSum = m_lookahead;  // (what rounding left)
        }
        m_gain = m_heldBelow == 0 ? 1.0f : std::min(1.0f, (float)(m_heldSum / m_lookahead));

        // The frame entering now leaves a frame less than the lookahead later:
        // the oldest in the ring is in the slot after this one.
        const int oldest = m_pos + 1 == m_lookahead ? 0 : m_pos + 1;
        for (int c = 0; c < numChannels; c++) {
            m_delay[c][m_pos] = channels[c][i];
            channels[c][i] = m_delay[c][oldest] * m_gain;
        }
        m_pos = oldest;
    }
}

}  // namespace frontline::sound
