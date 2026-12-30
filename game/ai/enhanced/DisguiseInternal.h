// The disguise (Disguise.h): what its parts share. Disguise.cpp says who is fooled and
// who knows, Questions.cpp asks for the papers, and Gestures.cpp holds the man who does.
#ifndef _GAME_DISGUISEINTERNAL_H_
#define _GAME_DISGUISEINTERNAL_H_

#include "ai/enhanced/AIInternal.h"
#include "ai/enhanced/Disguise.h"
#include "frontline/disguise.h"

namespace disguise {

extern NativeDisguise g_rules;

// FRONTLINE_DISGUISE_TRACE: a line with the level's time, as FRONTLINE_PLACE's.
void Say(const char* format, ...);

// Whether its class's name starts with `name`.
bool IsClass(const BSObject* script, const char* name);

nai::State* StateOf(const BSObject* script);

// From now on `s` knows the player for what he is.
void Learn(nai::State* s, const char* how);

// Whether someone who knows has the player.
bool Blown();

// Whether `s` can see the player now, up to `range` meters off and `side` radians to
// either side (0: as his own search looks).
bool Sees(const nai::State* s, float range = 0.0f, float side = 0.0f);

// Gestures.cpp: one calm soldier is stopped where he is and made to face the player and
// act, while his script waits. Then it goes on where it was, walk and animation.
namespace held {

void Reset();
nai::State* Who();  // NULL: nobody
// Whether his script is at its patrol, or stands about, so that he can be held.
bool Calm(const nai::State* s);
bool Take(nai::State* s);
void LetGo(const char* why);
// CScene::Update, each frame: keeps him standing and facing the player, and lets go of
// one whose script has something better to do.
void Update(float dt);
// Plays animation state `gesture`; Done once it has ended (it holds its last pose).
// step: he moves if it does (6299 takes a step forward).
void Play(int gesture, bool step = false);
bool Done();
bool CanPlay(int gesture);  // whether this stage has it
// Turns him on the spot if the player is well to one side, or (a man who stood) back to
// where he looked. Whether that was needed.
bool Turn();
bool TurnBack();
bool Walks();  // whether he was walking a path

}  // namespace held

// Questions.cpp: enlisted men ask for the papers.
namespace questions {

void LevelStart();  // finds the lines, and loads the banks they're in
void Reset();
void Think(float now);  // four times a second: who asks next
void Update();          // each frame: the man asking
void Shown();           // message 407: the player holds up his papers
void Bumped(nai::State* s);  // the player stands in a walking man's way

}  // namespace questions

}  // namespace disguise

#endif
