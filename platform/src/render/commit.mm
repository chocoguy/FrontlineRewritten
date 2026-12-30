// Handing the GPU its work (commit.h).

#include "commit.h"

#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "os/os_internal.h"
#undef BOOL

namespace frontline::render {
namespace {

std::mutex g_lock;  // held for a commit, so none slips in as the app goes
bool g_away;        // under the lock

// Work the GPU hasn't been given yet, though it's committed.
dispatch_group_t Unscheduled() {
    static dispatch_group_t group = dispatch_group_create();
    return group;
}

void* TestAway(void*) {
    pthread_setname_np("frontline background test");
    double at = 0;
    for (const char* p = std::getenv("FRONTLINE_BACKGROUND"); p != nullptr;) {
        double from = 0, seconds = 0;
        int read = 0;
        if (std::sscanf(p, "%lf:%lf%n", &from, &seconds, &read) != 2) {
            std::fprintf(stderr, "frontline: FRONTLINE_BACKGROUND: \"%s\" isn't <from>:<seconds>\n", p);
            break;
        }
        if (from > at) {
            usleep((useconds_t)((from - at) * 1e6));
        }
        frontline::SetInBackground(true);
        usleep((useconds_t)(seconds * 1e6));
        frontline::SetInBackground(false);
        at = (from > at ? from : at) + seconds;
        p += read;
        p = *p == ',' ? p + 1 : nullptr;
    }
    return nullptr;
}

}  // namespace

bool TryCommitWork(id<MTLCommandBuffer> commands) {
    static std::once_flag once;
    std::call_once(once, [] {
        if (std::getenv("FRONTLINE_BACKGROUND") != nullptr) {
            pthread_t thread;
            pthread_create(&thread, nullptr, TestAway, nullptr);
            pthread_detach(thread);
        }
    });
    std::lock_guard lock(g_lock);
    if (g_away) {
        return false;
    }
    dispatch_group_t group = Unscheduled();
    dispatch_group_enter(group);
    [commands addScheduledHandler:^(id<MTLCommandBuffer>) {
        dispatch_group_leave(group);
    }];
    [commands commit];
    return true;
}

void CommitWork(id<MTLCommandBuffer> commands) {
    while (!TryCommitWork(commands)) {
        usleep(2000);
        os::SafePoint();
    }
}

}  // namespace frontline::render

void frontline::SetInBackground(bool away) {
    using namespace render;
    {
        std::lock_guard lock(g_lock);
        if (g_away == away) {
            return;
        }
        g_away = away;
    }
    // What the GPU has been given by now still gets done; what it hasn't would fail.
    if (away && dispatch_group_wait(Unscheduled(), dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) != 0) {
        std::fprintf(stderr, "frontline: background: the GPU hasn't taken all of its work\n");
    }
    std::fprintf(stderr, "frontline: %s\n", away ? "in the background: the GPU's work waits" : "back from the background");
}
