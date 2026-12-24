// Playing the disc's particle effects before the camera (developer only), for
// the editor's Effects section and tools/effects_survey.py (ROADMAP GR11).
//
// The section's Play (NativeEditorTakeEffect) sets them off where the picture is
// drawn from, a frozen game included: then its particles alone go on, those
// standing in the level too.
//
// The survey: FRONTLINE_EFFECTS_TOUR=<folder>, with FRONTLINE_FREEZE_AT to stop the
// game (and FRONTLINE_LOOK_FROM for a place to look from, world/WorldTour.h), and
// FRONTLINE_EFFECTS_TOUR_LIST=<label>=<effect>[+<effect>...],<ahead>,<up>[;...].
// Each is set off with the same random numbers every time and gone through frame by
// frame; at the ages in FRONTLINE_EFFECTS_TOUR_AGES (frames at 60 a second, 3 to 150
// without it) the picture is drawn with our effects, with the disc's, and with
// neither. As nothing else moves, whatever differs is the effect. A line says how
// much of what's behind it each hides, how much of the picture it's in and how much
// brighter that gets:
//
//     frontline: effects: sand 16: ours 0.120 0.081 -10.5, the disc's 0.113 0.092 -14.0
//
// Labels that begin with * have the pictures saved too, at half their size, ours
// beside the disc's: <folder>/<label>_<age>.ppm. An effect called placed:<name> is
// one standing in the level, brought here.
//
// FRONTLINE_EFFECTS_TOUR_HOLD: how many frames each is drawn, to time them.
#ifndef _GAME_EFFECTS_TOUR_H_
#define _GAME_EFFECTS_TOUR_H_

class CCamera;
class CParticleSystem;

namespace effectstour {

// Once a drawn frame, before the scene is, with the camera it's drawn from.
void Step(const CCamera* camera, bool frozen);

// Whether a system is left out of this frame.
bool Hides(const CParticleSystem* system);

// The effect standing in the level by this name (tools/bpd.py has them), or NULL.
void* Placed(const char* name, int length);

}  // namespace effectstour

#endif
