// The quick save (ROADMAP GP1) and checkpoints (GP15), docs/port/quicksave-plan.md:
// when the game goes back in time inside a level, and what it takes along. How is
// the platform's (frontline/rewind.h). Single player only.
#ifndef _GAME_REWIND_H_
#define _GAME_REWIND_H_

namespace rewinding {

// The end of a frame of a level, in main()'s loop: does what the player asked
// for since the last one, and makes a checkpoint that's due. `dt`: the frame's
// time (60ths of a second). What's read from the game's memory before may be
// from another moment after.
void Point(float dt);

// He died, or the mission failed: main() has left the loop and would start the
// level over. True if there was a checkpoint: the game is at the end of the frame
// that made it, and goes on from there, fading in.
bool ToCheckpoint();

}  // namespace rewinding

namespace checkpoint {

// This is worth not having to do again: makes a checkpoint at the next good
// moment. Completed objectives ask (ui/Pause.cpp); anything else in a level can.
void Ask();

}  // namespace checkpoint

#endif
