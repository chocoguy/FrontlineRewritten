// Where the frames' time went (perf.h).

#include "perf.h"

#import <Foundation/Foundation.h>
#include <TargetConditionals.h>
#include <dlfcn.h>
#include <mach/mach.h>
#if !TARGET_OS_OSX
#include <os/proc.h>
#endif
#include <time.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "os/os_internal.h"
#undef BOOL

namespace frontline::render {

Perf g_perf;

namespace {

// A frame ends at NativeFrameDone (CScreen::Flip's, in the game loop). The
// CPU's share is what's left of the frame after waiting for the GPU and for the
// retrace (SPIN_WAIT in CScreen::Wait).
uint64_t g_secondStart, g_lastFrame, g_spinStart;
uint32_t g_frames;
uint64_t g_frameSum, g_frameMax, g_waited;
double g_gpuLastEnd;  // (completion handlers only)
// The game thread's own CPU time by what it was doing (NativeWork), where the
// CPU's share above is by the clock, the sound's mixing and other threads'
// turns in it.
uint64_t g_work[NATIVE_WORK_COUNT];
uint64_t g_instructions[NATIVE_WORK_COUNT];  // as many, which the core's clock doesn't change
int g_doing;

constexpr const char* kParts[NATIVE_PART_COUNT] = {"sky",    "world",     "props",   "characters", "weapon", "shadows",
                                                   "decals", "particles", "tracers", "flash",      "2d",     "movies",
                                                   "water"};

// Instructions the calling thread has run, or 0 if the system doesn't say.
uint64_t ThreadInstructions() {
    using Counts = int (*)(uint32_t kind, void* to, size_t size);
    static const Counts counts = reinterpret_cast<Counts>(dlsym(RTLD_DEFAULT, "thread_selfcounts"));
    uint64_t instructionsAndCycles[2] = {};
    return counts != nullptr && counts(1, instructionsAndCycles, sizeof(instructionsAndCycles)) == 0
               ? instructionsAndCycles[0]
               : 0;
}

// What the game thread did since the last call goes to what it was doing.
int Work(int next) {
    static thread_local uint64_t from, instructionsFrom;  // (each thread's clock is its own)
    const uint64_t instructions = ThreadInstructions();
    const uint64_t now = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    const int before = g_doing;
    if (from != 0) {
        g_work[before] += now - from;
        g_instructions[before] += instructions - instructionsFrom;
    }
    instructionsFrom = instructions;
    from = now;
    g_doing = next;
    return before;
}

void PrintMemory() {
    task_vm_info_data_t vm;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &count) != KERN_SUCCESS) {
        return;
    }
#if TARGET_OS_OSX
    std::fprintf(stderr, "[perf] memory: footprint %.0f MB (peak %.0f MB)\n", vm.phys_footprint / 1048576.0,
                 vm.ledger_phys_footprint_peak / 1048576.0);
#else
    std::fprintf(stderr, "[perf] memory: footprint %.0f MB (peak %.0f MB), %.0f MB more available\n",
                 vm.phys_footprint / 1048576.0, vm.ledger_phys_footprint_peak / 1048576.0,
                 os_proc_available_memory() / 1048576.0);
#endif
}

}  // namespace

uint64_t NowNanos() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

void PerfStart() { g_perf.on = std::getenv("FRONTLINE_PERF") != nullptr; }

void PerfDrew(uint32_t triangles) {
    g_perf.draws++;
    g_perf.triangles += triangles;
}

// A finished command buffer's GPU time, less any part spent alongside the
// one before (frames overlap on the GPU). Completion handlers run in order.
void PerfGpu(double start, double end) {
    const double from = std::max(start, g_gpuLastEnd);
    if (end > from) {
        g_perf.gpu.fetch_add((uint64_t)((end - from) * 1e9), std::memory_order_relaxed);
    }
    g_gpuLastEnd = std::max(g_gpuLastEnd, end);
}

bool PerfFrame(uint64_t start, uint64_t waited, double picturePixels, uint32_t samples) {
    Perf& p = g_perf;
    if (g_lastFrame != 0) {
        const uint64_t frame = start - g_lastFrame;
        g_frames++;
        g_frameSum += frame;
        g_frameMax = std::max(g_frameMax, frame);
        g_waited += waited;
    }
    g_lastFrame = start;
    if (g_secondStart == 0) {
        g_secondStart = start;
        g_spinStart = os::SpinWaitNanos();
        return false;
    }
    if (start - g_secondStart < 1000000000ull || g_frames == 0) {
        return false;
    }
    const double n = g_frames, ms = 1e-6;
    const uint64_t spin = os::SpinWaitNanos() - g_spinStart;
    const double cpu = (double)(g_frameSum - std::min(g_frameSum, g_waited + spin)) / n;
    char parts[256] = "";
    for (int i = 0, at = 0; i < NATIVE_PART_COUNT; i++) {
        if (p.parts[i] != 0) {
            at += std::snprintf(parts + at, sizeof(parts) - (size_t)at, "%s%s %.2f", at != 0 ? ", " : "", kParts[i],
                                p.parts[i] / n * ms);
        }
    }
    std::fprintf(stderr,
                 "[perf] %.1f fps | frame %.2f ms (max %.2f) | cpu %.2f | gpu %.2f | waits: gpu %.2f, retrace %.2f | "
                 "%.0f draws, %.0fk tris | textures: %.0f hashed, %.0f decoded, %llu replaced | %llu point lights | "
                 "parts: %s\n",
                 n * 1e9 / (start - g_secondStart), g_frameSum / n * ms, g_frameMax * ms, cpu * ms,
                 p.gpu.exchange(0) / n * ms, g_waited / n * ms, spin / n * ms, p.draws / n, p.triangles / n / 1000,
                 p.hashes / n, p.decodes / n, (unsigned long long)p.replacements, (unsigned long long)p.pointLights,
                 parts);
    PrintMemory();
    if (p.systems != 0) {
        const double all = picturePixels * samples, blended = (double)p.particleSamples.load();
        std::fprintf(stderr,
                     "[perf] particles: %.0f systems, %.0f particles | blended %.2f screens (%.1f Mpx) | reckoned %.2f "
                     "screens, %.0f%% of frames in the buffer\n",
                     p.systems / n, p.particles / n, blended / n / all, blended / n / samples * 1e-6, p.screens / n,
                     p.buffered * 100.0 / n);
    }
    if (p.grades != 0) {
        std::fprintf(stderr, "[perf] grade: %.0f%% of frames, %.1f late 3D passes a frame, %.0f%% missed\n",
                     p.grades * 100.0 / n, p.gradeLate / n, p.gradeMissed * 100.0 / n);
    }
    Work(g_doing);
    if (g_work[NATIVE_WORK_SUBMIT] != 0) {
        const uint64_t *w = g_work, *in = g_instructions;
        const uint64_t total = w[NATIVE_WORK_GAME] + w[NATIVE_WORK_SUBMIT] + w[NATIVE_WORK_LINK];
        std::fprintf(stderr,
                     "[perf] game thread: %.2f ms a frame | drawing %.2f (submit %.2f, link %.2f), %.0f%% | million "
                     "instructions: %.2f, submit %.2f, link %.2f\n",
                     total / n * ms, (w[NATIVE_WORK_SUBMIT] + w[NATIVE_WORK_LINK]) / n * ms,
                     w[NATIVE_WORK_SUBMIT] / n * ms, w[NATIVE_WORK_LINK] / n * ms,
                     (w[NATIVE_WORK_SUBMIT] + w[NATIVE_WORK_LINK]) * 100.0 / total,
                     (in[NATIVE_WORK_GAME] + in[NATIVE_WORK_SUBMIT] + in[NATIVE_WORK_LINK]) / n * 1e-6,
                     in[NATIVE_WORK_SUBMIT] / n * 1e-6, in[NATIVE_WORK_LINK] / n * 1e-6);
    }
    std::memset(g_work, 0, sizeof(g_work));
    std::memset(g_instructions, 0, sizeof(g_instructions));
    g_secondStart = start;
    g_spinStart = os::SpinWaitNanos();
    g_frames = 0;
    g_frameSum = g_frameMax = g_waited = 0;
    p.draws = p.triangles = p.hashes = p.decodes = p.replacements = p.pointLights = 0;
    std::memset(p.parts, 0, sizeof(p.parts));
    p.systems = p.particles = p.buffered = 0;
    p.screens = 0;
    p.particleSamples.store(0);
    p.grades = p.gradeLate = p.gradeMissed = 0;
    return true;
}

}  // namespace frontline::render

extern "C" int NativeWork(int work) {
    using namespace frontline::render;
    return g_perf.on ? Work(work) : 0;
}
