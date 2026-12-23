// Stage warp: start a stage straight away, skipping the intro movies and the
// menus. It's for development: headless runs, and the level editor's Apply
// (reload the stage with its edits).
//
// - FRONTLINE_WARP=<mission>_<stage>[:easy|medium|hard] warps the run's first
//   boot. Stages are named by their disc folder (DATA/6/6_1 is D-Day's
//   first stage), which is also the game's own mission and stage numbering;
//   it is not the order the menus show the missions in.
// - WarpToStage asks for one from any thread: the game reboots in place
//   (os/reboot.cpp) at its next input update, from the shell or a level, and
//   the new boot starts the stage. That is where Exit Game halts too (pad.cpp).
//
// The game asks NativeWarpStage once per boot (Moh2.cpp main). The pending
// warp is platform state, so it outlives the reboot that carries it out;
// nothing here holds game pointers, so nothing needs a Reset.

#include <pthread.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "dolphin/dvd.h"
#include "frontline/platform.h"
#include "frontline/hooks.h"
#include "os/os_internal.h"

namespace {

struct Warp {
    int mission = 0;  // 0: none
    int stage = 0;
    int difficulty = 0;  // 1 easy, 2 medium, 3 hard (the shell's numbers); 0 keeps the shell's
};

pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
Warp g_pending;
bool g_envTaken;
std::atomic<bool> g_warped;  // NativeWarped
std::atomic<bool> g_rebootAsked;

bool Parse(const char* text, Warp* out) {
    int mission = 0, stage = 0;
    char difficulty[16] = "";
    const int n = std::sscanf(text, "%d_%d:%15s", &mission, &stage, difficulty);
    if (n < 2 || mission < 1 || mission > 9 || stage < 1 || stage > 9) {
        return false;
    }
    Warp w;
    w.mission = mission;
    w.stage = stage;
    if (n == 3) {
        if (std::strcmp(difficulty, "easy") == 0) {
            w.difficulty = 1;
        } else if (std::strcmp(difficulty, "medium") == 0) {
            w.difficulty = 2;
        } else if (std::strcmp(difficulty, "hard") == 0) {
            w.difficulty = 3;
        } else {
            return false;
        }
    }
    *out = w;
    return true;
}

void TakeEnvironment() {
    if (g_envTaken) {
        return;
    }
    g_envTaken = true;
    const char* text = std::getenv("FRONTLINE_WARP");
    if (text == nullptr || *text == 0) {
        return;
    }
    if (!Parse(text, &g_pending)) {
        std::fprintf(stderr, "frontline: FRONTLINE_WARP=%s isn't <mission>_<stage>[:easy|medium|hard]\n", text);
    }
}

}  // namespace

bool frontline::WarpToStage(const char* stage) {
    Warp w;
    if (stage == nullptr || !Parse(stage, &w)) {
        std::fprintf(stderr, "frontline: warp: \"%s\" isn't <mission>_<stage>[:easy|medium|hard]\n",
                     stage != nullptr ? stage : "");
        return false;
    }
    pthread_mutex_lock(&g_lock);
    g_envTaken = true;  // this warp replaces the environment's, if it hasn't run yet
    g_pending = w;
    pthread_mutex_unlock(&g_lock);
    g_rebootAsked.store(true, std::memory_order_release);
    return true;
}

void frontline::os::WarpRebootIfAsked() {
    if (!g_rebootAsked.load(std::memory_order_acquire) || !CanReboot() || !CanLeaveHere()) {
        return;
    }
    g_rebootAsked.store(false);
    std::fprintf(stderr, "frontline: rebooting to warp\n");
    Reboot();
}

// The pending warp, taken from the environment first if need be. One for a
// stage the disc doesn't have is dropped (and logged), so that boot is a
// normal one. Called on the game thread (it reads the disc's file table).
static Warp TakePending() {
    pthread_mutex_lock(&g_lock);
    TakeEnvironment();
    Warp w = g_pending;
    if (w.mission != 0) {
        char path[64];
        std::snprintf(path, sizeof(path), "data/%d/%d_%d/level.viv", w.mission, w.mission, w.stage);
        if (DVDConvertPathToEntrynum(path) < 0) {
            std::fprintf(stderr, "frontline: warp: the disc has no stage %d_%d (%s); starting normally\n", w.mission,
                         w.stage, path);
            w = Warp();
            g_pending = w;
        }
    }
    g_pending = Warp();
    pthread_mutex_unlock(&g_lock);
    return w;
}

extern "C" int NativeWarped(void) { return g_warped; }
extern "C" void NativeWarpOver(void) { g_warped = false; }

extern "C" int NativeWarpStage(int* mission, int* stage, int* difficulty) {
    const Warp w = TakePending();
    if (w.mission == 0) {
        return 0;
    }
    std::fprintf(stderr, "frontline: warping to stage %d_%d\n", w.mission, w.stage);
    g_warped = true;
    *mission = w.mission;
    *stage = w.stage;
    *difficulty = w.difficulty;
    return 1;
}
