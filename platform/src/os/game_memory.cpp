#include "game_memory.h"

#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <sys/mman.h>

#include <cstdlib>
#include <cstring>

#include "frontline/address.h"
#include "os_internal.h"

namespace frontline {
extern const char* g_gameImagePath;  // address.cpp
}

namespace frontline::os {

constexpr uint32_t kArenaGuard = 0x10000;  // address.cpp: the arena starts this far into the window

int GameSegments(Segment (&out)[kMaxSegments]) {
    const mach_header_64* header = nullptr;
    intptr_t slide = 0;
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        if (g_gameImagePath != nullptr && std::strcmp(_dyld_get_image_name(i), g_gameImagePath) == 0) {
            header = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(i));
            slide = _dyld_get_image_vmaddr_slide(i);
        }
    }
    if (header == nullptr) {
        return 0;
    }
    int count = 0;
    auto* cmd = reinterpret_cast<const load_command*>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; i++) {
        if (cmd->cmd == LC_SEGMENT_64) {
            auto* seg = reinterpret_cast<const segment_command_64*>(cmd);
            const bool writable = (seg->initprot & VM_PROT_WRITE) != 0;
            const bool sealed = std::strcmp(seg->segname, "__DATA_CONST") == 0 ||
                                std::strcmp(seg->segname, "__AUTH_CONST") == 0 ||
                                std::strcmp(seg->segname, SEG_LINKEDIT) == 0;
            if (writable && !sealed && seg->vmsize != 0 && count < kMaxSegments) {
                out[count++] = {reinterpret_cast<uint8_t*>(seg->vmaddr + slide), seg->vmsize};
            }
        }
        cmd = reinterpret_cast<const load_command*>(reinterpret_cast<const uint8_t*>(cmd) + cmd->cmdsize);
    }
    return count;
}

uint8_t* ArenaPages() { return reinterpret_cast<uint8_t*>(g_nativeArenaBase + kArenaGuard); }
size_t NumArenaPages() { return (g_nativeArenaSize - kArenaGuard) / kPage; }
size_t NumHeapPages() { return (size_t)(StackPool() - ArenaPages()) / kPage; }

bool AllZero(const uint8_t* page) {
    const uint64_t* w = reinterpret_cast<const uint64_t*>(page);
    for (size_t i = 0; i < kPage / 8; i++) {
        if (w[i] != 0) {
            return false;
        }
    }
    return true;
}

void TouchedArenaPages(char* out, size_t count) {
    // (A page the system has compressed or swapped out isn't "in core".)
    constexpr char kTouched = MINCORE_INCORE | MINCORE_PAGED_OUT;
    if (mincore(ArenaPages(), count * kPage, out) != 0) {
        std::memset(out, 1, count);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        out[i] = (out[i] & kTouched) != 0;
    }
}

size_t UsedArenaPages(uint32_t* out, size_t count) {
    char* touched = static_cast<char*>(std::malloc(count));
    TouchedArenaPages(touched, count);
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        if (touched[i] != 0 && !AllZero(ArenaPages() + i * kPage)) {
            out[used++] = (uint32_t)i;
        }
    }
    std::free(touched);
    return used;
}

}  // namespace frontline::os
