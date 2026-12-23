// AR/ARQ: the 16 MB of auxiliary RAM the console's sound banks live in, and
// what the port keeps there: the banks' samples, which the mixer reads where
// they are (NativeSoundMemory), and animations the game moves in and out.
//
// ARAM is a host buffer; ARQ transfers copy at once and complete through an
// interrupt, like the DMA. The samples are as the disc has them (big-endian).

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
constexpr u32 kAramBase = 0x4000;  // the SDK reserves the start for the DSP
u8* g_aram;
u32 g_aramUsed = kAramBase;

void Transfer(u32 type, u32 mainAddr, u32 aramAddr, u32 length) {
    if (aramAddr + length > kAramSize) {
        std::fprintf(stderr, "frontline: ARAM transfer past the end (%#x + %#x)\n", aramAddr, length);
        std::abort();
    }
    u8* main = ADDR_TO_PTR(u8, mainAddr);
    if (type == ARQ_TYPE_MRAM_TO_ARAM) {
        std::memcpy(g_aram + aramAddr, main, length);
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

// Rebooting (os/reboot.cpp): the allocations start over.
void frontline::os::ResetAram() { g_aramUsed = kAramBase; }
