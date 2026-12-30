// 1999 mode's sound: each voice as the console of that year would have had it.
// Its sound is brought down to a low rate, goes through that console's 4-bit
// compression, and comes back up through its soft interpolation:
//
// - The compression (SPU-ADPCM) works on 28 samples at a time: 4 bits each, on
//   top of a guess from the two before by the best of five filters. What the 4
//   bits can't say is the grit.
// - The interpolation reads four samples under a bell curve. It dulls the
//   treble and lets some of the overtones above it through: the metallic edge.
//
// Plain C++, so it's tested without the game (tests/mixertest).
#pragma once

#include <cstdint>

namespace frontline::sound {

constexpr int kCrunchBlock = 28;

// A block as that console would store it.
struct SpuBlock {
    int filter;  // 0..4
    int shift;   // 0..12: each unit of the 4 bits is worth 2^(12 - shift)
    int8_t bits[kCrunchBlock];  // -8..7
};

// Compresses a block (float at 16-bit scale) and takes it apart again. h1 and h2
// are the last two samples that came out, the later first.
SpuBlock CrunchSamples(const float* in, float* out, int& h1, int& h2);

// A voice's way through it, from the low rate to the output's.
class Crunch {
public:
    void Reset() { *this = Crunch(); }

    // How many outputs, `most` at most, can come before the next block is due.
    int Ready(uint64_t step, int most) const;
    // Then: the next block, at the low rate.
    void Put(const float* in);
    // `count` outputs, of those that are ready.
    void Take(uint64_t step, float* out, int count);

    // Nothing but silence is left in it.
    bool Silent() const;

private:
    static constexpr int kTaps = 4;
    int m_h1 = 0, m_h2 = 0;
    // The last three samples of the block before, then the block.
    float m_low[kTaps - 1 + kCrunchBlock] = {};
    // Of the first of the four samples read, 32.32; past the block: another is due.
    uint64_t m_phase = (uint64_t)kCrunchBlock << 32;
};

// The four samples' shares in what's heard `at` (0..1) between the second and the third.
void CrunchShares(double at, float shares[4]);

// Builds the interpolation's table (once; before any thread takes).
void BuildCrunch();

}  // namespace frontline::sound
