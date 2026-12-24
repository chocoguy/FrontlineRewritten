// Going back in time inside a level: the quick save (GP1) and checkpoints
// (GP15), docs/port/quicksave-plan.md. A copy is all of the game's memory at
// the end of a frame, put back in the same run, so every address in it is still
// good. It's lost with the level.
#ifndef _FRONTLINE_REWIND_H_
#define _FRONTLINE_REWIND_H_

#ifdef __cplusplus
extern "C" {
#endif

// The copies there can be. The quick save's remembers which checkpoint there
// was, and brings that one back with it.
enum { NATIVE_REWIND_QUICK, NATIVE_REWIND_CHECKPOINT, NATIVE_REWIND_SLOTS };

// All of these are for one place only: the end of a frame of a level, in
// main()'s loop, with the frame shown and the next one's list started. main()'s
// own variables aren't in a copy, and must be the same there every time.

// Each frame, before the others.
void NativeRewindPoint(void);
// Makes a copy, in place of the slot's last one. 0: not now, as something is
// under way outside the game's memory; try again next frame.
int NativeRewindSave(int slot);
// Puts a copy back. It returns like any call (0: not now, or there's none), but
// every variable in the game's memory is what it was when NativeRewindSave was
// called; only what's on the stack is still from now.
int NativeRewindLoad(int slot);
int NativeRewindHas(int slot);

// What the player asked for since the last call (the Mac app's F3 and F4, or
// FRONTLINE_REWIND, which can also have him die, or complete the first objective
// that's open).
enum {
    NATIVE_REWIND_ASKED_SAVE = 1,
    NATIVE_REWIND_ASKED_LOAD = 2,
    NATIVE_REWIND_ASKED_DEATH = 4,
    NATIVE_REWIND_ASKED_OBJECTIVE = 8,
};
int NativeRewindTakeAsked(void);

#ifdef __cplusplus
}
#endif

#endif
