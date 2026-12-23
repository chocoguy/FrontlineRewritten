// Rewritten: what the place does to the sounds (E5.6 and E5.7,
// docs/port/native-audio-plan.md). Between a sound and the player, walls make it
// duller and quieter, distance duller, and what's loud and far off arrives late.
// And the place he's in echoes: long in a hall, short in a room, hardly at all
// in a field. audio/Placement.h keeps what each event gets; the driver
// (ea/snd/snddrv.c) gives it to the event's voices, and the room to the mixer.
// Single player only, as places are.
//
// - FRONTLINE_OCCLUSION=0: walls do nothing.
// - FRONTLINE_DISTANCE=0: nothing gets duller with distance, or arrives late.
// - FRONTLINE_REVERB=0: nothing echoes; =only: only the echoes are heard.
#ifndef _GAME_SURROUNDINGS_H_
#define _GAME_SURROUNDINGS_H_

#include "types.h"
#include "frontline/sound.h"
#include "math/Vector.h"

class CPlayerObject;
class ISceneNode;

namespace frontline {
namespace surroundings {

// How much is in the way: from the ear to the sound, over the top, and past it
// on both sides. Nothing, if the first is clear.
struct Walls {
    bool tested;
    int when;      // the frame it was tested
    float target;  // 0 clear to 1 blocked
    float now;     // moves there over a tenth of a second
};

// A new frame: where the player hears from, and fresh line tests to spend.
void Frame(CPlayerObject* player);
int Now();  // the frame
bool WallsOn();
// Tests the lines to `at`, but for what the sound itself comes from and what's
// within `clear` of it (m: an impact is on a wall, and an explosion on the
// ground); false if
// the frame's tests are spent (a sound that's starting has more).
bool Test(Walls& walls, const CVector3& at, const ISceneNode* from, float clear, bool starting);
void Settle(Walls& walls);  // each frame

float DistanceTo(const CVector3& at);

// What that does to a sound: its volume, and what's cut from its treble (Hz).
// `range` is how fast the sound fades with distance, from the disc (1 as most;
// 0 not at all: it's meant to be heard everywhere, so nothing touches it).
struct Air {
    float gain, cutoff;
};
Air Through(const Walls& walls, float distance, float range, bool speech);
// How late a loud sound that far off starts (s).
float Delay(float distance);

// The room the player is in, as measured by lines all around him, two a frame:
// what the mixer should have now. Silent till they've all been tested once.
const NativeRoom& Room();
// Forgets it (a level's start).
void Reset();

// The lines tested since the last call, the time that took, and the most one
// sound's took (us).
void Cost(int* tests, float* took, float* most);

}  // namespace surroundings
}  // namespace frontline

#endif
