// Shared by the OS layer's files (docs/architecture/0002-threads-interrupts-and-time.md).
#pragma once

#include <cstdint>

#include "dolphin/os.h"

namespace frontline::os {

// The scheduler lock. Held while scheduler or OS object state changes; never
// while game code runs.
void Lock();
void Unlock();

// An interrupt: `fn(arg)` runs on the game side, at the next safe point (or
// right away if every game thread is blocked), with interrupts disabled.
using InterruptFn = void (*)(void* arg);

// Queues an interrupt. Any host thread may call it; the lock must not be held.
void RaiseInterrupt(InterruptFn fn, void* arg);

// How long the program was suspended (iOS and tvOS do that to an app in the background), for a
// clock thread that woke for `due`, or 0: the time it's late by, both in mach_absolute_time's
// ticks. Its clock leaves that out. The ticks missed would come all at once, 160 for each second
// away, and past some 16 seconds could fill the interrupts' queue.
uint64_t SuspendedFor(uint64_t due);

// Delivers pending interrupts if the running context allows it. Every
// platform entry point calls it (as hardware would interrupt anywhere).
void SafePoint();
// Runs `work` on another thread and waits for it, with the game's interrupts
// going on meanwhile: for what may take long (reading files, compiling), which
// would hold them up here until RaiseInterrupt takes the game for stuck. From
// a host thread, it just runs it.
void RunAside(void (^work)(void));

// For the other OS files, with the lock held: blocks the running thread on
// `queue` until OSWakeupThread, and wakes a queue.
void SleepLocked(OSThreadQueue* queue);
void WakeupLocked(OSThreadQueue* queue);

// The OS timer's clock: 40.5 MHz ticks since the platform started, less what a
// rewind took back.
OSTime Now();

// The alarm list (alarm.cpp): fires due alarms, from an interrupt.
void StartAlarms();

// Prints a backtrace on a crash (crash.cpp).
void InstallCrashHandler();

// Heap memory for the game's threads' stacks, carved from the top of the arena
// before the game sees it (arena.cpp).
void* AllocThreadStack(uint32_t size);
// Where those stacks begin: the arena's top, which the game never gets.
uint8_t* StackPool();

// Host nanoseconds game threads have spent in SPIN_WAIT (waiting for the
// retrace, mostly), for FRONTLINE_PERF.
uint64_t SpinWaitNanos();

// The game image's operator delete, for game memory freed from host threads
// (NativeFreeLater): the image keeps its operator new and delete to itself.
void SetGameFree(void (*free)(void*));

// Rebooting the game in place between levels (reboot.cpp). StartGame takes
// the snapshot the first time; Reboot, on the running game thread, ends every
// game thread, puts each part back as the game's static initializers left it,
// and starts main() again. It never returns.
void TakeSnapshot(int (*gameMain)());
bool CanReboot();  // the game runs from its own image, and the snapshot is taken
[[noreturn]] void Reboot();
// Exit Game: Halt, on the running game thread, reboots without starting
// main() again; WaitForHalt (from the app) waits up to `seconds` for that to
// finish. Resume starts main() again, if halted. While halted, interrupts
// are dropped (SetHalted).
[[noreturn]] void Halt();
bool WaitForHalt(double seconds);
bool Halted();
void Resume();
void SetHalted(bool halted);
// Whether the calling thread is the running game thread, outside interrupt
// handlers: where Reboot and Halt may be called.
bool CanLeaveHere();
// Stage warp (warp.cpp): reboots in place, from the running game thread, when
// WarpToStage asked for it. The game's input update calls it each frame.
void WarpRebootIfAsked();

// Each part's share, with no game thread running:
// - thread.cpp: the running thread leaves without handing over; every other
//   game thread ends; then no threads, queues or interrupts; and the default
//   thread as the snapshot had it, started on main() again.
[[noreturn]] void LeaveForReboot();
void StopGameThreads();
void ResetThreads();
void SaveMainThread();
void RestartMainThread(int (*gameMain)());
// - memory.cpp: the OS heaps and arena bounds, and the thread stack pool.
void SaveMemoryState();
void RestoreMemoryState();
// - time.cpp: no alarms.
void ResetAlarms();
// - The other libraries (vi.cpp, pad.cpp, dvd.cpp, aram.cpp, sound/
//   and the renderer): callbacks, queues and work in flight dropped, the
//   devices as before the game's first call. Host threads keep running.
void ResetVi();
void ResetPad();
void ResetDvd();
void ResetAudio();
void ResetAram();
void ResetRenderer();
void ResetLevelHold();  // a saved level's mods and time of day (settings.cpp)
void ResetEditor();  // the level editor's frames, camera and selection (editor/editor.mm)
// Before StartGame starts a game that Exit Game stopped: the next boot is a
// cold one (game_hooks.cpp: no shell state handed over), and the renderer
// makes its picture and pipelines again if the run's settings changed.
void ForgetLoaderBlock();
void ForgetRenderSettings();

// Going back in time inside a level (rewind.cpp).
//
// It needs a quiet moment, when nothing is under way that the game's memory
// doesn't hold:
// - dvd.cpp: no read asked for or on its way back;
// - thread.cpp: every game thread but the running one asleep where it waits for
//   work (not on a queue on some stack), nobody holding a mutex, and no memory
//   waiting to be freed at a safe point.
bool DvdQuiet();
bool HelpersAsleep();
bool FreesWaiting();
// Those other threads, and where they wait. Their native state is in their
// OSThreads, which a rewind must leave alone.
constexpr int kMaxHelpers = 8;
struct Helpers {
    int count;
    OSThread* thread[kMaxHelpers];
    void* queue[kMaxHelpers];
};
void ListHelpers(Helpers* out);
bool InHelper(const Helpers& helpers, const void* p);
// What a part of the platform keeps for the game: a flat block of `size` bytes
// that `save` fills in and `load` puts back. Both run on the game thread, with
// the scheduler's lock held and interrupts off.
struct RewindPart {
    size_t size;
    void (*save)(void* copy);
    void (*load)(const void* copy);
};
RewindPart MemoryRewind();  // the OS heaps and arena bounds
RewindPart TimeRewind();    // the alarms, and what time it is
RewindPart AramRewind();    // the animations' pool
RewindPart SoundRewind();   // the mixer, with everything that plays
void WakeAlarmClock();      // after a load, without the lock
// The sound banks' samples (aram.cpp), shared by the copies that have the same.
struct Banks;
Banks* KeepBanks();  // as they are now; null: no memory
void DropBanks(Banks* banks);
void PutBackBanks(const Banks* banks);
size_t BanksSize(const Banks* banks);
// The mixer reads them on its own thread (sound/clock.cpp): it waits from one
// to the other. SoundRewind's load must be between them.
void HoldSound();
void LetSoundGo();
void StopRumble();
// The renderer (render/frame.mm): there's a copy now, so what the game had may
// come back; and it has.
void RendererRewinds();
void RendererRewound();
// Copies go, and nothing is asked for: rebooting.
void ResetRewind();
extern bool g_rewindNeedsImage;  // (the tests have no game image, and only look at the arena)
// What may be loaded, for its trace to count what still is during play.
enum LoadKind { kLoadDisc, kLoadMesh, kLoadWorld, kLoadBank, kLoadAnimation, kNumLoadKinds };
void NoteLoad(LoadKind kind);
// The OS timer's clock as it would be had the game never gone back: for
// scripted input, which goes by the run's time.
OSTime RunTime();

// mods.cpp: a saved level's mods instead of the app's; -1 none.
void HoldMods(long mods);

// dvd.cpp: the host file a disc path (e.g. "data/4/4_2/level.viv") is read
// from, or null if the disc has no such file (or isn't indexed yet). Any
// thread, once DVDInit has run.
const char* DiscHostPath(const char* discPath);

}  // namespace frontline::os
