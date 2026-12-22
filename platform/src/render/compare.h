// Compares two pictures of the same frame, for checking one renderer against
// another (FRONTLINE_RENDER=verify, mode.h). Two renderers that round
// differently put an edge a fiftieth of a pixel apart, which flips a pixel
// here and there along it, at full contrast. That's not a mistake; a surface
// that's missing, lit or textured differently is. So what counts are clusters:
// pixels off by more than kOff in a block of 2 x 2 or more. An edge, however
// long, is one pixel thick.
#pragma once

#include <cstdint>
#include <vector>

namespace frontline::render {

constexpr uint32_t kOff = 8;  // of 255, in the channel that's most off

struct Difference {
    uint32_t differ, over2, off;  // pixels different at all, by more than 2, by more than kOff
    uint32_t most;                // the most any is off by
    uint32_t first;               // the first pixel that differs (its index)
    uint32_t clusters;            // clusters, touching blocks taken together
    uint32_t clustered;           // the pixels in them
    uint32_t largest;             // the pixels in the largest, and its box
    uint32_t left, top, right, bottom;  // (right and bottom inclusive)
};

// `a` and `b`: RGBA8, width x height; alpha isn't compared.
class Comparer {
public:
    Difference Compare(const uint8_t* a, const uint8_t* b, uint32_t width, uint32_t height);

private:
    std::vector<uint8_t> m_marks;  // a pixel: 1 off, 2 in a block
    std::vector<uint32_t> m_stack;
};

}  // namespace frontline::render
