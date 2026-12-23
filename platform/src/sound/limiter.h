// A soft limiter on the speakers' mix: the game's own mix overloads the
// output when loud effects land on music and dialogue (D-Day's beach), and
// it would clip hard.
//
// A peak limiter with lookahead, one gain for every channel, plain math so
// it's tested without the game (tests/limitertest):
// - each frame needs gain ceiling / peak when its loudest channel is past the
//   ceiling, else 1;
// - the gain takes the smallest need over the frames of the lookahead,
//   recovers with a kReleaseSeconds time constant, and is smoothed over the
//   lookahead, so it has reached a peak's need by the time that peak comes out;
// - the sound comes out a frame less than the lookahead late (1.5 ms).
// While nothing nears the ceiling the gain is exactly 1, so the samples come
// out unchanged, only delayed.
#pragma once

#include <cstdint>

namespace frontline::sound {

class Limiter {
public:
    static constexpr int kChannels = 6;
    static constexpr double kLookaheadSeconds = 0.0015;
    static constexpr float kCeiling = 30934.0f;  // -0.5 dBFS of 16-bit full scale
    static constexpr double kReleaseSeconds = 0.08;
    static constexpr double kHighestRate = 192000.0;

    explicit Limiter(double rate = 48000.0) { SetRate(rate); }

    // For another rate; starts from silence.
    void SetRate(double rate);

    // Limits `count` frames of the channels (16-bit scale) in place.
    void Process(float* const* channels, int numChannels, int count);

    // Back to silence, with no gain reduction.
    void Reset();

    // The gain applied to the last frame out.
    float Gain() const { return m_gain; }

    int Lookahead() const { return m_lookahead; }

private:
    static constexpr int kMost = (int)(kHighestRate * kLookaheadSeconds) + 1;

    // The share of the way back to the need taken each frame. Double, as is
    // the released gain: in float, steps that small stall short of 1.
    double m_release;
    int m_lookahead;  // frames
    int m_pos = 0;    // ring position of the oldest frame
    float m_delay[kChannels][kMost];
    float m_need[kMost];  // each frame's own need, for the sliding minimum
    int m_needBelow = 0;  // entries of m_need below 1
    double m_held[kMost];  // the released gain, for the smoothing average
    double m_heldSum = 0;
    int m_heldBelow = 0;  // entries of m_held below 1: none means the gain is exactly 1
    double m_released = 1.0;
    float m_gain = 1.0f;
};

}  // namespace frontline::sound
