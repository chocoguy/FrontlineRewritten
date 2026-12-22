// Stopping the game at a moment (mode.h).

#include "mode.h"

#include <cstdlib>

#include "perf.h"

namespace frontline::render {

uint32_t FrameNumber();  // frame.h

bool Frozen() {
    static const uint32_t at = [] {
        const char* seconds = std::getenv("FRONTLINE_FREEZE_AT");
        return seconds != nullptr ? (uint32_t)(std::atof(seconds) * 60.0) : 0u;
    }();
    return at != 0 && FrameNumber() >= at;
}

}  // namespace frontline::render
