// AR/ARQ: the 16 MB of auxiliary RAM the console's sound banks live in, and
// what the port keeps there: the banks' samples, which the mixer reads where
// they are (NativeSoundMemory), and animations the game moves in and out.
//
// ARAM is a host buffer; ARQ transfers copy at once and complete through an
// interrupt, like the DMA. The samples are as the disc has them (big-endian).

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "dolphin/ar.h"
#include "frontline/hooks.h"
#include "frontline/sound.h"
#include "os/os_internal.h"

namespace {

// 64 MB, not the console's 16: the sound pool gets all but the animation pool
// (the top 8 MB), so borrowed banks (speech, imports) fit beside a stage's own.
constexpr u32 kAramSize = 64u << 20;
constexpr u32 kAnimationPool = 8u << 20;
constexpr u32 kAramBase = 0x4000;  // the SDK reserves the start for the DSP
u8* g_aram;
u32 g_aramUsed = kAramBase;
// The banks' part: how far it has been written to, and which contents it has:
// each write makes new ones, and going back brings old ones back.
u32 g_bankTop;
u64 g_bankVersion, g_bankVersions;

void Transfer(u32 type, u32 mainAddr, u32 aramAddr, u32 length) {
    if (aramAddr + length > kAramSize) {
        std::fprintf(stderr, "frontline: ARAM transfer past the end (%#x + %#x)\n", aramAddr, length);
        std::abort();
    }
    u8* main = ADDR_TO_PTR(u8, mainAddr);
    if (type == ARQ_TYPE_MRAM_TO_ARAM) {
        std::memcpy(g_aram + aramAddr, main, length);
        if (aramAddr < kAramSize - kAnimationPool) {
            g_bankVersion = ++g_bankVersions;
            g_bankTop = std::max(g_bankTop, aramAddr + length);
            frontline::os::NoteLoad(frontline::os::kLoadBank);
        } else {
            frontline::os::NoteLoad(frontline::os::kLoadAnimation);
        }
    } else {
        std::memcpy(main, g_aram + aramAddr, length);
    }
}

void ArqDone(void* arg) {
    ARQRequest* request = static_cast<ARQRequest*>(arg);
    if (request->callback != nullptr) {
        request->callback(PTR_TO_ADDR(request));
    }
}

}  // namespace

extern "C" {

// AR
u32 ARInit(u32*, u32) {
    if (g_aram == nullptr) {
        g_aram = static_cast<u8*>(std::calloc(1, kAramSize));
    }
    return kAramBase;
}
BOOL ARCheckInit(void) { return g_aram != nullptr; }
u32 ARGetBaseAddress(void) { return kAramBase; }
u32 ARGetSize(void) { return kAramSize; }
u32 ARAlloc(u32 length) {
    u32 addr = g_aramUsed;
    g_aramUsed += length;
    return addr;
}
void ARStartDMA(u32 type, u32 mainmem_addr, u32 aram_addr, u32 length) {
    Transfer(type, mainmem_addr, aram_addr, length);
}

// ARQ
void ARQInit(void) { ARInit(nullptr, 0); }
BOOL ARQCheckInit(void) { return g_aram != nullptr; }
void ARQPostRequest(ARQRequest* request, u32 owner, u32 type, u32 priority, u32 source, u32 dest, u32 length,
                    ARQCallback callback) {
    frontline::os::SafePoint();
    request->next = nullptr;
    request->owner = owner;
    request->type = type;
    request->priority = priority;
    request->source = source;
    request->dest = dest;
    request->length = length;
    request->callback = callback;
    if (type == ARQ_TYPE_MRAM_TO_ARAM) {
        Transfer(type, source, dest, length);
    } else {
        Transfer(type, dest, source, length);
    }
    frontline::os::RaiseInterrupt(ArqDone, request);
}
void ARQRemoveRequest(ARQRequest*) {}

const void* NativeSoundMemory(unsigned int aram) { return g_aram + aram; }

}  // extern "C"

// Going back in time (os/rewind.cpp): the animations' pool in every copy, and
// the banks, which hardly ever change during play (a restart after a death loads
// one for the next taunt), shared by the copies made while they were the same.
struct frontline::os::Banks {
    int refs;
    u64 version;
    u32 size;
    u8 data[];
};

namespace {
struct Saved {
    u32 used, bankTop;
    u8 pool[kAnimationPool];
};
frontline::os::Banks* g_lastBanks;  // the newest there are, if any copy still has them
}  // namespace

frontline::os::RewindPart frontline::os::AramRewind() {
    return {sizeof(Saved),
            [](void* copy) {
                Saved& to = *static_cast<Saved*>(copy);
                to.used = g_aramUsed;
                to.bankTop = g_bankTop;
                if (g_aram != nullptr) {
                    std::memcpy(to.pool, g_aram + kAramSize - kAnimationPool, kAnimationPool);
                }
            },
            [](const void* copy) {
                const Saved& from = *static_cast<const Saved*>(copy);
                g_aramUsed = from.used;
                g_bankTop = from.bankTop;
                if (g_aram != nullptr) {
                    std::memcpy(g_aram + kAramSize - kAnimationPool, from.pool, kAnimationPool);
                }
            }};
}

frontline::os::Banks* frontline::os::KeepBanks() {
    if (g_lastBanks != nullptr && g_lastBanks->version == g_bankVersion) {
        g_lastBanks->refs++;
        return g_lastBanks;
    }
    Banks* banks = static_cast<Banks*>(std::malloc(sizeof(Banks) + g_bankTop));
    if (banks == nullptr) {
        return nullptr;
    }
    banks->refs = 1;
    banks->version = g_bankVersion;
    banks->size = g_bankTop;
    if (g_aram != nullptr) {
        std::memcpy(banks->data, g_aram, g_bankTop);
    }
    g_lastBanks = banks;
    return banks;
}

void frontline::os::DropBanks(Banks* banks) {
    if (banks != nullptr && --banks->refs == 0) {
        if (g_lastBanks == banks) {
            g_lastBanks = nullptr;
        }
        std::free(banks);
    }
}

void frontline::os::PutBackBanks(const Banks* banks) {
    if (banks != nullptr && banks->version != g_bankVersion && g_aram != nullptr) {
        std::memcpy(g_aram, banks->data, banks->size);
        g_bankVersion = banks->version;
    }
}

size_t frontline::os::BanksSize(const Banks* banks) { return banks != nullptr ? banks->size : 0; }

// Rebooting (os/reboot.cpp): the allocations start over.
void frontline::os::ResetAram() {
    g_aramUsed = kAramBase;
    g_bankTop = 0;
}
