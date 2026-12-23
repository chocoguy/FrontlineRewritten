// Rewritten: where sounds are (E5.4, docs/port/native-audio-plan.md). An AEMS
// event carries its sound's azimuth, worked out once, so a sound that isn't in
// g_SoundSchedule used to turn along with the player. Here the event is given
// its place, by handle, and the driver (ea/snd/snddrv.c) works its voices'
// azimuths out again as the player turns and moves:
// - a voice at the azimuth its event was given for a place is at that place;
// - one the module put elsewhere (a round's near misses 55 degrees to either
//   side of it, a whiz sweeping past) keeps its own azimuth, turned by as much
//   as the player has turned since;
// - one at azimuth 0 without a place is nowhere: the layers of placed sounds
//   that the modules keep in the middle. So is everything of an event that was
//   given no direction at all: the menus' and the player's own, whose gun has
//   layers to both sides that go where he looks.
// Single player only: with several players each sound has its own listener.
//
// What the player's own gun, steps and reloads do echoes in the room too, and
// they have no place, so their events are kept as well.
//
// An event's place is also where walls and distance reach it from
// (audio/Surroundings.h): all its voices, wherever they're panned.
#ifndef _GAME_PLACEMENT_H_
#define _GAME_PLACEMENT_H_

#include "types.h"
#include "audio/Surroundings.h"

struct CVector3;
class CPlayerObject;
class ISceneNode;

namespace frontline {
namespace placement {

// What a sound at a place is like, for the walls and the distance.
struct How {
    float height;            // of the sound itself above the place (m)
    float range;             // how fast it fades with distance: 1 as most, 0 not at all
    bool loud;               // a shot or a blast: heard late from far off
    const ISceneNode* from;  // the object that makes it, which doesn't block it
    float clear;             // nor does what's this near it (m)
    bool speech;             // words to be understood, though its event doesn't say so (dialogue's does)
    How(float height = 0.0f, const ISceneNode* from = 0, bool loud = false, float range = 1.0f)
        : height(height), range(range), loud(loud), from(from), clear(0.3f), speech(false) {}
};

// How high above its position an object sounds: a soldier's mouth, or the
// middle of a thing; near the ground without one.
float HeightOf(ISceneNode* node);

// GetAzimuth(pos, player), and the next event sent has a sound there. (Two
// places at most: a shot has the shooter's and the round's. The first is where
// the event is heard from.)
u16 PlaceNext(const CVector3& pos, const CPlayerObject* player, const How& how = How());
// The next event sent has a direction but no known place (a script's): it only
// turns.
void TurnNext();
// An event is beginning (the sound library): it takes what the next one was given.
void Begin(int handle, const int* event);
// What no event took is dropped.
void Drop();
// A tracked sound's place now; `azimuth` is what its event is given with it.
void Move(int handle, const CVector3& pos, int azimuth, const How& how);
// Every frame: where the player is and looks.
void Listen(CPlayerObject* player);

// The driver's side. The event handle whose modules are being run (-1 none),
// for the sounds they start.
extern int g_running;
// The azimuth a voice should have now: its event's handle, the azimuth its
// module gave it, and which of the event's places it's at (kept between calls;
// start with -1). Returns false for a sound that's nowhere (the azimuth is then as
// given).
bool Azimuth(int handle, int given, s8* place, u16* azimuth);
// What the walls and the distance do to an event's sounds now (untouched if it
// has no place), how much of them the room echoes, and how late one that starts
// now is (s).
surroundings::Air Through(int handle);
float Echo(int handle);
// How much louder than the disc has it an event is: guns and blasts, by the
// stage (content/levels/sound.json). With several players too.
float Boost(int handle);
float Delay(int handle);
// Forgets everything (a level's start), the stage's loudness too.
void Reset();
// The stage's loudness, as it loads.
void SetLoudness(int mission, int stage);
// How far off an enemy's gun sounds, for one that's `distance` away.
float GunDistance(float distance);
// FRONTLINE_SOUND_TRACE=1: a line for each sound that starts and each time it's
// panned again: its event, the azimuth it was given, where it is (its place, or
// "turns" with the world, or "nowhere"), and in degrees the azimuth it has now
// and the player's heading, and its volume before the walls.
void Trace(const char* what, int voice, int handle, int given, int place, bool placed, u16 azimuth, float volume);

}  // namespace placement
}  // namespace frontline

#endif
