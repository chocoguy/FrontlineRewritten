// FRONTLINE_PERF=1: lines each second on stderr saying where the frames' time
// went (perf.mm).
#pragma once

#include <atomic>
#include <cstdint>

#include "frontline/scene.h"

namespace frontline::render {

struct Perf {
    bool on;
    uint64_t draws, triangles;               // this second
    uint64_t parts[NATIVE_PART_COUNT];       // each part's time on the game thread, in nanoseconds
    uint64_t hashes, decodes, replacements;  // of textures
    uint64_t pointLights;                    // the most the scene had this second (corrected lighting)
    // The particles: systems, particles, the time they take, the samples they
    // pass the depth test with (blended), counted by the GPU; the frames that
    // went to the particle buffer, and the screens they were reckoned to cover.
    uint64_t systems, particles, buffered;
    double screens;
    std::atomic<uint64_t> particleSamples;
    // The color grade: frames graded, 3D drawn after it in the same frame
    // (left ungraded), and frames with 3D that weren't.
    uint64_t grades, gradeLate, gradeMissed;
    std::atomic<uint64_t> gpu;  // GPU time of the finished command buffers
};
extern Perf g_perf;

uint64_t NowNanos();

// Timing a part: from a call to the other.
inline uint64_t PartStart() { return g_perf.on ? NowNanos() : 0; }
inline void PartEnd(int part, uint64_t start) {
    if (start != 0) {
        g_perf.parts[part] += NowNanos() - start;
    }
}

void PerfStart();                                   // reads FRONTLINE_PERF
void PerfDrew(uint32_t triangles);                  // one draw
void PerfGpu(double start, double end);             // a finished command buffer
// A frame ended, having waited `waited` nanoseconds for the GPU. True when a
// second did, and its lines were printed.
bool PerfFrame(uint64_t start, uint64_t waited, double picturePixels, uint32_t samples);

}  // namespace frontline::render
