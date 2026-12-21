// Checks that drawing a frame leaves the game as it was
// (docs/architecture/0005-update-and-drawing.md): the update produces
// everything, and drawing only reads it.
//
// FRONTLINE_DRAW_CHECK=1 (development) copies the game's state before a frame
// is drawn and compares it after. Each kind of change is printed once:
//   [drawcheck] CSoldierObject m_fadeDropped
//   [drawcheck] image 0x1a2b40-0x1a2b44
// The first are objects (the scene's nodes and what they hold), by class and
// field; the second the game image's static data, which tools/drawcheck.py
// names from the image's symbols. Memory only the renderer uses is left out,
// here (kFields) and there.
//
// FRONTLINE_DRAW_TIMES=<n> draws each frame of a level n times (0: never),
// which must not change how the game plays.
#ifndef _GAME_DRAWCHECK_H_
#define _GAME_DRAWCHECK_H_

class CAnimObject;

namespace drawcheck {

bool On();

// Around everything that draws a frame. No interrupt is delivered between.
void Begin();
void End();

// CAnimObject::Draw: whether its bones are its current pose's.
void Pose(CAnimObject& object);

// How many times to draw each frame.
int DrawTimes();

}  // namespace drawcheck

#endif
