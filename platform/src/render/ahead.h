// GPU programs made ahead, in the background. Metal takes about 25 ms for each the
// first time a Mac sees it (it remembers them after that, until the shaders or macOS
// change), and the first shot fired needs a dozen. So what the run's settings can
// need is planned as the picture is made (PlanScene, PlanEffects), long before a
// level is up. What wasn't planned is made as it's drawn, which holds up that frame.
//
// FRONTLINE_PIPELINE_TRACE=1: a line when all that's planned is made, and for each the
// game had to wait for: "[pipelines] late: ...".
#pragma once

#ifdef __OBJC__
#import <Foundation/Foundation.h>

#include <atomic>
#include <memory>

namespace frontline::render {

// Something made once, by whoever comes to it first: a worker, or the game thread
// when it needs it.
class Ahead {
public:
    // `make` runs off the game's threads, so it may wait. It never gives nil (without
    // its shaders the game can't go on).
    Ahead(NSString* name, id (^make)(void));
    id Get();  // (the game thread's: the sound goes on while it waits)
    void Make();

private:
    NSString* name_;
    id (^make_)(void);
    id made_;
    dispatch_group_t done_;
    std::atomic<bool> begun_{false}, ready_{false};
};
using AheadRef = std::shared_ptr<Ahead>;

// Has the workers make it, after those they were given before.
AheadRef MakeAhead(NSString* name, id (^make)(void));

bool TracePipelines();

// As a stage loads (overlay.mm NativeLevelLightingFor), on the game thread: plans for
// the settings there are now. The picture's making did before, but what's set between
// two games of a run may not have it made anew.
void PlanForLevel();

}  // namespace frontline::render
#endif
