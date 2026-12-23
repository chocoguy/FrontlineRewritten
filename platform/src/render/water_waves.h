// The shape of the open water (water.h): waves of every length at once, worked
// out by the GPU each frame.
//
// A sea is a sum of waves whose heights follow a spectrum, each moving at the
// speed its length gives it (Tessendorf, "Simulating Ocean Water"). 65,536 of
// them at a time are added up by a Fourier transform into a square that repeats.
// Three squares of different sizes, each with the waves of its own lengths, are
// laid over each other, so together they don't repeat anywhere near.
#pragma once

#include <cstdint>
#include <vector>

namespace frontline::render {

constexpr uint32_t kWaveSize = 256;  // samples along a square's side
constexpr uint32_t kWaveSquares = 3;

// What the wind has made.
struct Sea {
    float height = 0.5f;   // of the highest third of the waves, trough to crest
    float length = 14.0f;  // of the biggest waves
    float wind = 0.0f;     // the way it blows, in degrees from +x to +y
    float chop = 1.0f;     // how far the crests are pinched, 0 for round ones
    float ripples = 1.0f;  // the smallest waves' height, times what the spectrum gives
};

// A square's side, in the level's units.
float WaveSquare(const Sea& sea, uint32_t square);

// The waves as they start: for each square, for each of its waves (kx along a
// row, 0 to 127 and then -128 to -1), its amplitude and that of the wave the
// other way, conjugated. Plain math, checked by tests/scenetest.
struct Wave {
    float there[2], back[2];
};
std::vector<Wave> WavesFor(const Sea& sea);

// The cosine and sine of each kWaveSize'th of a circle, for wave_add.
std::vector<float> WaveTurns();

// The kernels, and what they read, laid out as they declare it.
extern const char kWaveShaderSource[];
struct WaveUniforms {
    float side[4];  // the squares'
    float time;     // in seconds, within kWavePeriod
    float step;     // since the last
    float chop;
    float foam;     // how readily crests break: 0 never
};
// After this long everything is as it was, to the last bit of what the GPU can
// tell apart (every wave's speed is rounded to fit).
constexpr float kWavePeriod = 512.0f;

#ifdef __OBJC__
}  // namespace frontline::render
#import <Metal/Metal.h>
namespace frontline::render {

// Starts compiling the kernels, in the background, as the device is made; and
// whether that went well, waiting for it at safe points.
void CompileWaves(id<MTLDevice> device);
bool WavesReady();

// Another sea from the next Advance on; `anew`, without the foam there is.
void SetSea(const Sea& sea, bool anew);
// Works it out for `time`, unless it's what there is. Its work is committed to
// Queue(), before the frame's.
void AdvanceWaves(double time, float foam);
void ResetWaves();
// For each square a layer, repeating, with smaller ones after it. Moved: how far
// a place is moved, and the foam on it. Slope: along x and y, and its square.
id<MTLTexture> WavesMoved();
id<MTLTexture> WavesSlope();
// Foam's own look: how early each place of a patch turns white. Repeats.
id<MTLTexture> FoamPattern();
// A small, blurred copy of a sky, for the water to reflect: rougher water reads
// its smaller levels. The last one again if it's the same sky.
id<MTLTexture> SkyToReflect(id<MTLTexture> sky);
#endif

}  // namespace frontline::render
