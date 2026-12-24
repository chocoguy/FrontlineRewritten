// Where the game's memory is, for copying it: the reboot between levels
// (reboot.cpp) and going back in time inside one (rewind.cpp).
#pragma once

#include <cstddef>
#include <cstdint>

namespace frontline::os {

constexpr size_t kPage = 0x4000;

// The game image's writable segments (__DATA, __DATA_DIRTY; not __DATA_CONST,
// which dyld makes read-only once it's bound). None if the game is linked into
// the executable.
struct Segment {
    uint8_t* addr;
    size_t size;
};
constexpr int kMaxSegments = 8;
int GameSegments(Segment (&out)[kMaxSegments]);

// The arena past its guard, in pages, and how many of them come before the
// pool of the game threads' stacks at its top.
uint8_t* ArenaPages();
size_t NumArenaPages();
size_t NumHeapPages();

bool AllZero(const uint8_t* page);

// Whether each of the arena's first `count` pages was ever written to (it may
// still be all zero).
void TouchedArenaPages(char* out, size_t count);

// Lists the arena's pages among the first `count` that aren't all zero; `out`
// has room for `count`. Returns how many.
size_t UsedArenaPages(uint32_t* out, size_t count);

}  // namespace frontline::os
