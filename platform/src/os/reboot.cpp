// Rebooting the game in place between levels.
//
// The game leaves a level by booting a stub program that boots the game again
// (LoadElf::RunModule): on the console everything starts over but the memory
// block LoadElf keeps. Natively, the game image's static data and the arena
// are put back as they were when the game's static initializers had run (the
// snapshot StartGame takes), the platform layer's parts go back to how the
// game found them, and main() starts again on a new default thread. The
// window, the Metal device and its pipelines, and the sound output stay, so
// changing levels is a black screen for a moment instead of a new process.
//
// The snapshot (TakeSnapshot):
// - the game image's writable segments (__DATA, __DATA_DIRTY; not
//   __DATA_CONST, which dyld makes read-only once it's bound);
// - the arena's pages that aren't all zero, found among the resident ones;
// - the OS heaps and arena bounds, and the default thread's OSThread.
//
// FRONTLINE_RESTART_EXEC=1 restarts the process instead, as before
// (game_hooks.cpp).
//
// Exit Game (Halt) is a reboot that doesn't start main() again: the game is
// put back the same way, and stays stopped until the app starts it again
// (Resume), as a cold boot with the settings the app set since.

#include <pthread.h>
#include <time.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frontline/platform.h"
#include "game_memory.h"
#include "os_internal.h"

namespace frontline::os {
namespace {

struct Saved {
    Segment at;
    uint8_t* copy;
};
Saved g_segments[kMaxSegments];
int g_numSegments;

uint8_t* g_arenaLo;  // the arena's usable range, as ArenaInit gave it
size_t g_arenaSize;
uint32_t* g_arenaPages;  // indexes of the pages kept, from g_arenaLo
uint8_t* g_arenaCopy;
size_t g_numArenaPages;

int (*g_gameMain)();
bool g_taken;

// Halting: the game stops instead of starting again, and the app waits for it.
bool g_halting;
pthread_mutex_t g_haltLock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_haltDone = PTHREAD_COND_INITIALIZER;
bool g_halted;
unsigned g_reboots;

// (With the game linked into the executable there's no image to put back: the
// exec fallback reboots.)
void SaveImage() {
    Segment segments[kMaxSegments];
    g_numSegments = GameSegments(segments);
    for (int i = 0; i < g_numSegments; i++) {
        g_segments[i] = {segments[i], static_cast<uint8_t*>(std::malloc(segments[i].size))};
        std::memcpy(g_segments[i].copy, segments[i].addr, segments[i].size);
    }
}

void SaveArena() {
    g_arenaLo = ArenaPages();
    g_arenaSize = NumArenaPages() * kPage;
    g_arenaPages = static_cast<uint32_t*>(std::malloc(NumArenaPages() * sizeof(uint32_t)));
    g_numArenaPages = UsedArenaPages(g_arenaPages, NumArenaPages());
    g_arenaCopy = static_cast<uint8_t*>(std::malloc(g_numArenaPages * kPage));
    for (size_t i = 0; i < g_numArenaPages; i++) {
        std::memcpy(g_arenaCopy + i * kPage, g_arenaLo + (size_t)g_arenaPages[i] * kPage, kPage);
    }
}

void RestoreArena() {
    // New zero pages in place (the 4 GB window stays reserved around them).
    if (mmap(g_arenaLo, g_arenaSize, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_PRIVATE | MAP_ANON, -1, 0) ==
        MAP_FAILED) {
        std::perror("frontline: reboot: arena mmap");
        std::abort();
    }
    for (size_t i = 0; i < g_numArenaPages; i++) {
        std::memcpy(g_arenaLo + (size_t)g_arenaPages[i] * kPage, g_arenaCopy + i * kPage, kPage);
    }
}

void* Rebooter(void*) {
    pthread_setname_np("frontline reboot");
    const bool trace = std::getenv("FRONTLINE_REBOOT_TRACE") != nullptr;
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    StopGameThreads();
    // Work the host threads have in flight finishes or is dropped before the
    // interrupts are, and before the memory it would land in starts over.
    ResetDvd();
    ResetAudio();
    ResetVi();
    ResetPad();
    ResetAlarms();
    ResetRenderer();
    ResetLevelHold();
    ResetEditor();
    ResetRewind();
    ResetThreads();
    RestoreMemoryState();
    RestoreArena();
    for (int i = 0; i < g_numSegments; i++) {
        std::memcpy(g_segments[i].at.addr, g_segments[i].copy, g_segments[i].at.size);
    }
    g_reboots++;
    if (trace) {
        std::fprintf(stderr, "frontline: %s %u in %.1f ms\n", g_halting ? "halt" : "reboot", g_reboots,
                     (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) / 1e6);
    }
    if (g_halting) {
        // Interrupts raised from here on go nowhere: no game thread takes
        // them until Resume, and the queue would overflow.
        SetHalted(true);
        pthread_mutex_lock(&g_haltLock);
        g_halted = true;
        pthread_cond_broadcast(&g_haltDone);
        pthread_mutex_unlock(&g_haltLock);
        return nullptr;
    }
    RestartMainThread(g_gameMain);
    return nullptr;
}

}  // namespace

void TakeSnapshot(int (*gameMain)()) {
    if (g_taken) {
        return;
    }
    g_taken = true;
    g_gameMain = gameMain;
    SaveImage();
    SaveArena();
    SaveMemoryState();
    SaveMainThread();
    if (std::getenv("FRONTLINE_REBOOT_TRACE") != nullptr) {
        size_t image = 0;
        for (int i = 0; i < g_numSegments; i++) {
            image += g_segments[i].at.size;
        }
        std::fprintf(stderr, "frontline: reboot snapshot: %zu KB of the game image, %zu KB of the arena\n",
                     image / 1024, g_numArenaPages * kPage / 1024);
    }
}

bool CanReboot() { return g_taken && g_numSegments > 0; }

void Halt() {
    g_halting = true;
    Reboot();
}

bool WaitForHalt(double seconds) {
    timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    const double end = until.tv_sec + until.tv_nsec / 1e9 + seconds;
    until.tv_sec = (time_t)end;
    until.tv_nsec = (long)((end - (double)until.tv_sec) * 1e9);
    pthread_mutex_lock(&g_haltLock);
    while (!g_halted) {
        if (pthread_cond_timedwait(&g_haltDone, &g_haltLock, &until) != 0) {
            break;
        }
    }
    const bool halted = g_halted;
    pthread_mutex_unlock(&g_haltLock);
    return halted;
}

bool Halted() {
    pthread_mutex_lock(&g_haltLock);
    const bool halted = g_halted;
    pthread_mutex_unlock(&g_haltLock);
    return halted;
}

void Resume() {
    pthread_mutex_lock(&g_haltLock);
    const bool halted = g_halted;
    g_halted = false;
    pthread_mutex_unlock(&g_haltLock);
    if (!halted) {
        return;
    }
    g_halting = false;
    SetHalted(false);
    RestartMainThread(g_gameMain);
}

void Reboot() {
    pthread_t thread;
    pthread_create(&thread, nullptr, Rebooter, nullptr);
    pthread_detach(thread);
    LeaveForReboot();
}

}  // namespace frontline::os
