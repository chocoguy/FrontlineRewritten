// Going back in time inside a level (frontline/rewind.h; the design is
// docs/port/quicksave-plan.md).
//
// A copy holds:
// - the game image's writable segments and the arena's pages in use, without
//   the game threads' stacks: the running thread saves and loads at the same
//   place in the same call, and the others are asleep where they wait for work,
//   then as now;
// - what the platform keeps for the game (RewindPart, os_internal.h).
// The helper threads' native state is inside their OSThreads, in the game's
// memory, but it's the host's: the live one is kept.
//
// The renderer has no part in a copy, but it's told of them
// (render/frame.mm RendererRewinds, RendererRewound).
//
// Development:
// - FRONTLINE_REWIND=<seconds>:save|load|die|objective,... asks for those, that
//   far into each stage.
// - FRONTLINE_REWIND_TRACE=1 prints each save and load, and every 600 frames how
//   many ended quietly and what was loaded in play.
// - FRONTLINE_REWIND_CHECK=1 compares the memory with the copy after a load, and
//   before a save looks for addresses the game mustn't hold.
// - FRONTLINE_REWIND_PICTURES=<folder> writes the third frame after each save and
//   load ("2-load.ppm"), which should look alike (tools/picture_diff.py).

#include <dispatch/dispatch.h>
#include <malloc/malloc.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frontline/address.h"
#include "frontline/platform.h"
#include "frontline/rewind.h"
#include "frontline/scene.h"
#include "game_memory.h"
#include "os_internal.h"

namespace frontline::os {

bool g_rewindNeedsImage = true;

namespace {

std::atomic<unsigned> g_loads[kNumLoadKinds];
std::atomic<int> g_asked;
std::atomic<uint64_t> g_lastPoint;  // when the game last came by (ns)

bool Set(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && std::atoi(value) != 0;
}
bool Tracing() {
    static const bool on = Set("FRONTLINE_REWIND_TRACE");
    return on;
}

bool Checking() {
    static const bool on = Set("FRONTLINE_REWIND_CHECK");
    return on;
}

uint64_t HostNow() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

// Memory for a copy. (Not new: on game threads that may be the game's.)
struct Buffer {
    uint8_t* data;
    size_t size;
};
Buffer g_spare;  // the one a save has just replaced, whose pages are there already

Buffer Allocate(size_t size) {
    if (g_spare.size >= size) {
        const Buffer b = g_spare;
        g_spare = {};
        return b;
    }
    // Some room to grow into, so the next copy can have it.
    size = (size + (8u << 20)) & ~(kPage - 1);
    void* data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return data != MAP_FAILED ? Buffer{static_cast<uint8_t*>(data), size} : Buffer{};
}
void Release(Buffer& b) {
    if (b.data != nullptr) {
        munmap(b.data, b.size);
    }
    b = {};
}

constexpr int kMaxParts = 8;

struct Copy {
    int refs;
    Copy* checkpoint;  // the quick save's: the one there was
    Helpers helpers;
    Segment segments[kMaxSegments];
    int numSegments;
    size_t numPages;
    uint32_t* pages;  // the arena's in use, from ArenaPages()
    size_t image;     // bytes
    Banks* banks;
    // The arena's pages, then the image's segments, then the parts.
    Buffer memory;
};
Copy* g_slots[NATIVE_REWIND_SLOTS];

void Drop(Copy*& copy) {
    Copy* c = copy;
    copy = nullptr;
    if (c == nullptr || --c->refs > 0) {
        return;
    }
    Drop(c->checkpoint);
    if (c->memory.size > g_spare.size) {
        std::swap(c->memory, g_spare);
    }
    Release(c->memory);
    DropBanks(c->banks);
    std::free(c->pages);
    std::free(c);
}

int Parts(RewindPart (&out)[kMaxParts]) {
    int n = 0;
    out[n++] = MemoryRewind();
    out[n++] = TimeRewind();
    out[n++] = AramRewind();
    out[n++] = SoundRewind();
    return n;
}

size_t Round(size_t size) { return (size + 63) & ~(size_t)63; }

// Runs `piece` for each stretch of `count` pages, on several cores.
constexpr size_t kPiece = 128;  // 2 MB
void InPieces(size_t count, void (^piece)(size_t from, size_t to)) {
    dispatch_apply((count + kPiece - 1) / kPiece, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0),
                   ^(size_t i) { piece(i * kPiece, std::min(count, (i + 1) * kPiece)); });
}

// Waits a little for a quiet moment, and leaves interrupts off if it came.
bool Quiet(BOOL* interrupts) {
    for (int tries = 0; tries < 20; tries++) {
        SafePoint();
        *interrupts = OSDisableInterrupts();
        // (An interrupt that waits now came from a clock, and means the same
        // to the game before and after.)
        if (DvdQuiet() && HelpersAsleep() && !FreesWaiting()) {
            return true;
        }
        OSRestoreInterrupts(*interrupts);
        usleep(200);
    }
    return false;
}

// The compiler's view of all this memory ends here.
__attribute__((noinline)) void PutBack(const Copy& c, const uint32_t* where, const char* touched, size_t heap) {
    uint8_t* arena = ArenaPages();
    const uint8_t* from = c.memory.data;
    InPieces(heap, ^(size_t lo, size_t hi) {
        for (size_t i = lo; i < hi; i++) {
            uint8_t* page = arena + i * kPage;
            if (where[i] != 0) {
                std::memcpy(page, from + (size_t)(where[i] - 1) * kPage, kPage);
            } else if (touched[i] != 0 && !AllZero(page)) {
                std::memset(page, 0, kPage);
            }
        }
    });
    from += c.numPages * kPage;
    for (int i = 0; i < c.numSegments; i++) {
        std::memcpy(c.segments[i].addr, from, c.segments[i].size);
        from += Round(c.segments[i].size);
    }
}

// What differs from the copy, the helpers' own state aside.
void Check(const Copy& c, const uint32_t* where, size_t heap) {
    unsigned pages = 0, bytes = 0, own = 0;
    for (size_t i = 0; i < heap; i++) {
        const uint8_t* page = ArenaPages() + i * kPage;
        const bool same = where[i] != 0
                              ? std::memcmp(page, c.memory.data + (size_t)(where[i] - 1) * kPage, kPage) == 0
                              : AllZero(page);
        pages += !same;
    }
    const uint8_t* from = c.memory.data + c.numPages * kPage;
    for (int s = 0; s < c.numSegments; s++) {
        const Segment& segment = c.segments[s];
        for (size_t i = 0; i < segment.size; i++) {
            if (segment.addr[i] != from[i]) {
                (InHelper(c.helpers, segment.addr + i) ? own : bytes)++;
            }
        }
        from += Round(segment.size);
    }
    std::fprintf(stderr, "[rewind] check: %u pages and %u bytes differ (and %u of the helper threads' own)\n", pages,
                 bytes, own);
}

// The game's memory should hold no address of memory from the system's malloc:
// that isn't in a copy, and may be gone or another's by the time of a load. Names
// the places that do, outside the helper threads' own state. To be read, not a
// pass or fail: a table the platform keeps for the whole level is fine (the
// stickers' s_byHand), and in the heap two small numbers can look like one.
void CheckPointers(const Helpers& helpers, const Segment* segments, int numSegments, const char* touched,
                   size_t heap) {
    unsigned found = 0;
    const auto look = [&](const uint8_t* at, size_t size, const char* where, size_t offset) {
        for (size_t i = 0; i + 8 <= size; i += 8) {
            uint64_t word;
            std::memcpy(&word, at + i, 8);
            // (Two small numbers side by side look like one low address.)
            if (word < 0x100000000ull || word >= 0x800000000000ull || (word & 15) != 0 ||
                word - g_nativeArenaBase < NATIVE_WINDOW_SIZE || InHelper(helpers, at + i) ||
                malloc_size(reinterpret_cast<const void*>(word)) == 0) {
                continue;
            }
            if (found++ < 8) {
                std::fprintf(stderr, "[rewind] pointers: %s+%#zx holds %#llx, the system's\n", where, offset + i,
                             (unsigned long long)word);
            }
        }
    };
    for (int i = 0; i < numSegments; i++) {
        look(segments[i].addr, segments[i].size, "image", (size_t)(segments[i].addr - (uint8_t*)g_nativeImageBase));
    }
    for (size_t i = 0; i < heap; i++) {
        if (touched[i] != 0) {
            look(ArenaPages() + i * kPage, kPage, "heap", i * kPage);
        }
    }
    std::fprintf(stderr, "[rewind] pointers: %u to the system's memory\n", found);
}

// The trace.
struct Trace {
    unsigned frames, quiet, disc, threads;
    unsigned waiting, worst;  // frames in a row
    unsigned loadsBefore[kNumLoadKinds];
} g_trace;

void CountFrame() {
    if (g_trace.frames++ == 0) {
        for (int i = 0; i < kNumLoadKinds; i++) {
            g_trace.loadsBefore[i] = g_loads[i];
        }
    }
    SafePoint();
    const bool disc = !DvdQuiet(), threads = !HelpersAsleep();
    g_trace.disc += disc;
    g_trace.threads += threads;
    if (disc || threads) {
        g_trace.worst = std::max(g_trace.worst, ++g_trace.waiting);
    } else {
        g_trace.quiet++;
        g_trace.waiting = 0;
    }
    if (g_trace.frames % 600 == 0) {
        unsigned n[kNumLoadKinds];
        for (int i = 0; i < kNumLoadKinds; i++) {
            n[i] = g_loads[i] - g_trace.loadsBefore[i];
        }
        std::fprintf(stderr,
                     "[rewind] frame %u: %u quiet; not: disc %u, threads %u; at most %u in a row; in play: %u disc "
                     "reads, %u meshes, %u world pieces, %u into the banks' memory, %u into the animations'\n",
                     g_trace.frames, g_trace.quiet, g_trace.disc, g_trace.threads, g_trace.worst, n[kLoadDisc],
                     n[kLoadMesh], n[kLoadWorld], n[kLoadBank], n[kLoadAnimation]);
    }
}

// FRONTLINE_REWIND, by the world's clock: the game's goes back.
struct Script {
    struct Item {
        double at;
        int ask;
    } items[64];
    int count;
};
uint64_t g_began;  // the stage; 0: the next point is its first
int g_scriptAt;

void RunScript() {
    static const Script s_script = [] {
        Script s = {};
        const char* text = std::getenv("FRONTLINE_REWIND");
        while (text != nullptr && *text != 0 && s.count < 64) {
            double at;
            char what[16] = "";
            if (std::sscanf(text, "%lf:%15[a-z]", &at, what) == 2) {
                const struct {
                    const char* name;
                    int ask;
                } kinds[] = {{"save", NATIVE_REWIND_ASKED_SAVE},
                             {"load", NATIVE_REWIND_ASKED_LOAD},
                             {"die", NATIVE_REWIND_ASKED_DEATH},
                             {"objective", NATIVE_REWIND_ASKED_OBJECTIVE}};
                bool known = false;
                for (const auto& kind : kinds) {
                    if (std::strcmp(what, kind.name) == 0) {
                        s.items[s.count++] = {at, kind.ask};
                        known = true;
                    }
                }
                if (!known) {
                    std::fprintf(stderr, "frontline: rewind: FRONTLINE_REWIND: no \"%s\"\n", what);
                }
            }
            text = std::strchr(text, ',');
            text += text != nullptr;
        }
        return s;
    }();
    const uint64_t now = HostNow();
    if (g_began == 0) {
        g_began = now;
        g_scriptAt = 0;
    }
    // (One a frame, so a save and a load at once come in that order.)
    if (g_scriptAt < s_script.count && (double)(now - g_began) * 1e-9 >= s_script.items[g_scriptAt].at) {
        g_asked.fetch_or(s_script.items[g_scriptAt++].ask);
    }
}

// FRONTLINE_REWIND_PICTURES.
constexpr int kPictureAfter = 3;
int g_picture;  // frames till the next one; 0: none's due
int g_pictures;
const char* g_pictureOf;

void PictureSoon(const char* of) {
    g_picture = kPictureAfter;
    g_pictureOf = of;
}

void TakePicture() {
    static const char* const s_folder = std::getenv("FRONTLINE_REWIND_PICTURES");
    if (s_folder == nullptr || g_picture == 0 || --g_picture > 0) {
        return;
    }
    int width, height;
    if (!NativeReadFrame(nullptr, &width, &height)) {
        return;
    }
    uint8_t* rgba = static_cast<uint8_t*>(std::malloc((size_t)width * height * 4));
    NativeReadFrame(rgba, &width, &height);
    char path[1024];
    std::snprintf(path, sizeof(path), "%s/%d-%s.ppm", s_folder, ++g_pictures, g_pictureOf);
    if (FILE* f = std::fopen(path, "wb")) {
        std::fprintf(f, "P6\n%d %d\n255\n", width, height);
        for (int i = 0; i < width * height; i++) {
            std::fwrite(rgba + i * 4, 1, 3, f);
        }
        std::fclose(f);
    }
    std::free(rgba);
}

void Ask(int what) {
    // In the menus there's nothing to save, and it mustn't wait for a level.
    if (HostNow() - g_lastPoint.load() < 1000000000ull) {
        g_asked.fetch_or(what);
    }
}

}  // namespace

void NoteLoad(LoadKind kind) { g_loads[kind].fetch_add(1, std::memory_order_relaxed); }

void ResetRewind() {
    for (Copy*& slot : g_slots) {
        Drop(slot);
    }
    Release(g_spare);
    g_trace = {};
    g_asked.store(0);
    g_lastPoint.store(0);
    g_began = 0;
}

}  // namespace frontline::os

using namespace frontline::os;

void frontline::QuickSave() { Ask(NATIVE_REWIND_ASKED_SAVE); }
void frontline::QuickLoad() { Ask(NATIVE_REWIND_ASKED_LOAD); }

extern "C" {

void NativeRewindPoint(void) {
    g_lastPoint.store(HostNow());
    RunScript();
    TakePicture();
    if (Tracing()) {
        CountFrame();
    }
}

int NativeRewindTakeAsked(void) { return g_asked.exchange(0); }

int NativeRewindHas(int slot) { return g_slots[slot] != nullptr; }

int NativeRewindSave(int slot) {
    BOOL interrupts;
    if (!CanLeaveHere() || !Quiet(&interrupts)) {
        return 0;
    }
    const uint64_t start = HostNow();
    Copy* c = static_cast<Copy*>(std::calloc(1, sizeof(Copy)));
    c->refs = 1;
    ListHelpers(&c->helpers);
    c->numSegments = GameSegments(c->segments);
    for (int i = 0; i < c->numSegments; i++) {
        c->image += Round(c->segments[i].size);
    }
    RewindPart parts[kMaxParts];
    const int numParts = Parts(parts);
    size_t rest = c->image;
    for (int i = 0; i < numParts; i++) {
        rest += Round(parts[i].size);
    }

    const size_t heap = NumHeapPages();
    char* used = static_cast<char*>(std::malloc(heap));
    TouchedArenaPages(used, heap);
    if (Checking()) {
        CheckPointers(c->helpers, c->segments, c->numSegments, used, heap);
    }
    InPieces(heap, ^(size_t lo, size_t hi) {
        for (size_t i = lo; i < hi; i++) {
            used[i] = used[i] != 0 && !AllZero(ArenaPages() + i * kPage);
        }
    });
    c->pages = static_cast<uint32_t*>(std::malloc(heap * sizeof(uint32_t)));
    for (size_t i = 0; i < heap; i++) {
        if (used[i] != 0) {
            c->pages[c->numPages++] = (uint32_t)i;
        }
    }
    std::free(used);

    // The slot's last copy goes first, so there's never one more than needed.
    Drop(g_slots[slot]);
    c->memory = Allocate(c->numPages * kPage + rest);
    Release(g_spare);
    if (c->memory.data == nullptr || (c->numSegments == 0 && g_rewindNeedsImage)) {
        std::fprintf(stderr, "frontline: rewind: %s\n",
                     c->memory.data == nullptr ? "no memory for a copy" : "the game isn't in an image of its own");
        Drop(c);
        Release(g_spare);
        OSRestoreInterrupts(interrupts);
        return 0;
    }
    if (slot == NATIVE_REWIND_QUICK && g_slots[NATIVE_REWIND_CHECKPOINT] != nullptr) {
        c->checkpoint = g_slots[NATIVE_REWIND_CHECKPOINT];
        c->checkpoint->refs++;
    }

    uint8_t* to = c->memory.data;
    InPieces(c->numPages, ^(size_t lo, size_t hi) {
        for (size_t i = lo; i < hi; i++) {
            std::memcpy(to + i * kPage, ArenaPages() + (size_t)c->pages[i] * kPage, kPage);
        }
    });
    to += c->numPages * kPage;
    for (int i = 0; i < c->numSegments; i++) {
        std::memcpy(to, c->segments[i].addr, c->segments[i].size);
        to += Round(c->segments[i].size);
    }
    Lock();
    for (int i = 0; i < numParts; i++) {
        parts[i].save(to);
        to += Round(parts[i].size);
    }
    Unlock();
    c->banks = KeepBanks();
    RendererRewinds();
    g_slots[slot] = c;
    PictureSoon("save");
    if (Tracing()) {
        std::fprintf(stderr, "[rewind] slot %d saved: %.1f MB in %.1f ms, and %.1f MB of sound banks\n", slot,
                     (double)(to - c->memory.data) / 1048576.0, (double)(HostNow() - start) * 1e-6,
                     (double)BanksSize(c->banks) / 1048576.0);
    }
    OSRestoreInterrupts(interrupts);
    return 1;
}

int NativeRewindLoad(int slot) {
    Copy* c = g_slots[slot];
    BOOL interrupts;
    if (c == nullptr || !CanLeaveHere() || !Quiet(&interrupts)) {
        return 0;
    }
    const uint64_t start = HostNow();
    Helpers now;
    ListHelpers(&now);
    if (std::memcmp(&now, &c->helpers, sizeof(now)) != 0) {
        std::fprintf(stderr, "frontline: rewind: the game's threads aren't where they were; not going back\n");
        OSRestoreInterrupts(interrupts);
        return 0;
    }
    const size_t heap = NumHeapPages();
    char* touched = static_cast<char*>(std::malloc(heap));
    TouchedArenaPages(touched, heap);
    uint32_t* where = static_cast<uint32_t*>(std::calloc(heap, sizeof(uint32_t)));
    for (size_t i = 0; i < c->numPages; i++) {
        where[c->pages[i]] = (uint32_t)i + 1;
    }

    // Under the lock, since a helper that wakes for no reason reads its own
    // state, which is overwritten for a moment.
    Lock();
    OSContext contexts[kMaxHelpers];
    for (int i = 0; i < now.count; i++) {
        contexts[i] = now.thread[i]->context;
    }
    PutBack(*c, where, touched, heap);
    for (int i = 0; i < now.count; i++) {
        now.thread[i]->context = contexts[i];
    }
    RewindPart parts[kMaxParts];
    const int numParts = Parts(parts);
    const uint8_t* from = c->memory.data + c->numPages * kPage + c->image;
    HoldSound();
    PutBackBanks(c->banks);
    for (int i = 0; i < numParts; i++) {
        parts[i].load(from);
        from += Round(parts[i].size);
    }
    LetSoundGo();
    Unlock();
    WakeAlarmClock();
    StopRumble();
    RendererRewound();
    PictureSoon("load");
    if (slot == NATIVE_REWIND_QUICK && c->checkpoint != g_slots[NATIVE_REWIND_CHECKPOINT]) {
        Drop(g_slots[NATIVE_REWIND_CHECKPOINT]);
        Release(g_spare);
        g_slots[NATIVE_REWIND_CHECKPOINT] = c->checkpoint;
        if (c->checkpoint != nullptr) {
            c->checkpoint->refs++;
        }
    }
    if (Tracing()) {
        std::fprintf(stderr, "[rewind] slot %d loaded in %.1f ms\n", slot, (double)(HostNow() - start) * 1e-6);
    }
    if (Checking()) {
        Check(*c, where, heap);
    }
    std::free(where);
    std::free(touched);
    OSRestoreInterrupts(interrupts);
    return 1;
}

}  // extern "C"
