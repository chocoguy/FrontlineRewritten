// GPU programs made ahead (ahead.h).

#include "ahead.h"

#include <os/lock.h>
#include <time.h>

#include <cstdio>
#include <cstdlib>
#include <deque>

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "os/os_internal.h"
#undef BOOL

namespace frontline::render {
namespace {

// Metal's compiler takes several at once. These leave a small Mac's other cores to
// the level that's loading.
constexpr int kWorkers = 4;

os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
std::deque<AheadRef> g_waiting;
int g_working;
uint32_t g_made;  // since the workers last had nothing to do
uint64_t g_since;

double Since(uint64_t start) { return (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) * 1e-6; }

void Work() {
    for (;;) {
        os_unfair_lock_lock(&g_lock);
        if (g_waiting.empty()) {
            const bool last = --g_working == 0;
            const uint32_t made = g_made;
            const uint64_t since = g_since;
            os_unfair_lock_unlock(&g_lock);
            if (last && TracePipelines()) {
                std::fprintf(stderr, "[pipelines] %u made ahead in %.0f ms\n", made, Since(since));
            }
            return;
        }
        const AheadRef next = std::move(g_waiting.front());
        g_waiting.pop_front();
        g_made++;
        os_unfair_lock_unlock(&g_lock);
        @autoreleasepool {
            next->Make();
        }
    }
}

}  // namespace

bool TracePipelines() {
    static const bool on = std::getenv("FRONTLINE_PIPELINE_TRACE") != nullptr;
    return on;
}

Ahead::Ahead(NSString* name, id (^make)(void)) : name_(name), make_([make copy]), done_(dispatch_group_create()) {
    dispatch_group_enter(done_);
}

void Ahead::Make() {
    if (begun_.exchange(true)) {
        return;
    }
    made_ = make_();
    make_ = nil;  // (with what it holds)
    ready_.store(true, std::memory_order_release);
    dispatch_group_leave(done_);
}

id Ahead::Get() {
    if (ready_.load(std::memory_order_acquire)) {
        return made_;
    }
    const uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    const bool begun = begun_.load();
    os::RunAside(^{
        Make();
        dispatch_group_wait(done_, DISPATCH_TIME_FOREVER);  // (a worker may be at it)
    });
    if (TracePipelines()) {
        std::fprintf(stderr, "[pipelines] late: %s, %.1f ms%s\n", name_.UTF8String, Since(start), begun ? " (begun)" : "");
    }
    return made_;
}

AheadRef MakeAhead(NSString* name, id (^make)(void)) {
    AheadRef made = std::make_shared<Ahead>(name, make);
    os_unfair_lock_lock(&g_lock);
    if (g_working == 0) {
        g_made = 0;
        g_since = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    }
    g_waiting.push_back(made);
    const bool another = g_working < kWorkers;
    g_working += another ? 1 : 0;
    os_unfair_lock_unlock(&g_lock);
    if (another) {
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            Work();
        });
    }
    return made;
}

}  // namespace frontline::render
