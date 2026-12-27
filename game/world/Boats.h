// The landing craft that keep coming to D-Day's beach (docs/port/dday-plan.md, D3),
// implemented in game/world/Boats.cpp; the beach director runs them (world/Beach.h).
//
// A boat comes out of the fog full of men, slows down, and drops its ramp in a free lane
// between the four empty ones the disc has there. The director has its men run out one after
// another, and it backs off into the fog again. Now and then one is hit before it gets
// there: it burns where it lies for the rest of the stage.
//
// They're the disc's own models: the boat with men in it, and once it has stopped the one the
// player rode in, which has its ramp as a piece of its own. Everything known of them is in the
// game's memory, so quick saves bring them back.
#ifndef _GAME_BOATS_H_
#define _GAME_BOATS_H_

#include "frontline/beach.h"

class CVector3;

namespace boats {

// The level starts or restarts, or ends: none. `beach` stays as long as the level.
void Reset(const NativeBeach* beach);
// Every frame. `comes`: whether new ones set out. `trace`: says what they do.
void Update(float seconds, bool comes, bool trace);

// The boat whose next man may come out now, or -1; where he starts, on its deck, and where he's
// off its ramp.
int Ready(CVector3* start, CVector3* off);
// He's out.
void Sent(int boat);
// Whether `at` is over the deck or lowered ramp of `boat`, and how high that is there.
bool Deck(int boat, const CVector3& at, float* z);

// Men still to come out of those on their way or unloading.
int Aboard();
// FRONTLINE_BOAT_LOOK=<meters>,<degrees>,<above>[,wreck] (development) draws from beside a boat that
// unloads (or a burning one): so far off, so many degrees round from its bow, and so many up from it.
bool Camera(float rows[3][3], float position[3]);

}  // namespace boats

#endif
