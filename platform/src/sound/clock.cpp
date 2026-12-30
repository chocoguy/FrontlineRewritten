// The sound's clock on the game's side: 100 times a second an interrupt gives
// EA's sound library its tick (AEMS, volumes, streams), whatever the output
// does. Late ones arrive together, so its time keeps up with the world's.

#include <mach/mach_time.h>
#include <pthread.h>

#include "engine.h"
#include "frontline/platform.h"
#include "os/os_internal.h"
#include "output.h"

namespace {

void (*g_tick)(void);

void TickInterrupt(void*) {
    frontline::sound::Tick();
    if (g_tick != nullptr) {
        g_tick();
    }
}

void* ClockThread(void*) {
    pthread_setname_np("frontline sound clock");
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    const uint64_t start = mach_absolute_time();
    for (uint64_t n = 1;; n++) {
        mach_wait_until(start + n * (1000000000ull / frontline::sound::kTicksPerSecond) * tb.denom / tb.numer);
        frontline::os::RaiseInterrupt(TickInterrupt, nullptr);
    }
    return nullptr;
}

}  // namespace

extern "C" void NativeSoundClock(void (*tick)(void)) {
    static bool started;
    g_tick = tick;
    if (tick == nullptr) {
        return;
    }
    const bool output = frontline::sound::OutputWanted();
    frontline::sound::StartEngine(output);  // (once)
    frontline::sound::SetCrunch(frontline::Mode1999());  // (after a reboot, maybe not as before)
    if (started) {
        return;
    }
    started = true;
    if (output) {
        frontline::sound::OpenOutput();
    } else {
        NativeSoundSurround(-1);  // what was asked for before
    }
    pthread_t thread;
    pthread_create(&thread, nullptr, ClockThread, nullptr);
    pthread_detach(thread);
}

frontline::os::RewindPart frontline::os::SoundRewind() {
    return {frontline::sound::MixerSize(), frontline::sound::SaveMixer, frontline::sound::LoadMixer};
}

void frontline::os::HoldSound() { frontline::sound::HoldMixer(); }
void frontline::os::LetSoundGo() { frontline::sound::LetMixerGo(); }

// Rebooting (os/reboot.cpp): no game code is called until the library starts
// again. The clock and the output run on, playing silence.
void frontline::os::ResetAudio() {
    g_tick = nullptr;
    frontline::sound::ResetEngine();
    ResetAram();
}
