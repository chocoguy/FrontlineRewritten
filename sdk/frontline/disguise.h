// The stages played in disguise (docs/port/disguise-plan.md): the numbers in
// content/levels/disguise.json, which says what each is. The platform reads them
// (platform/src/disguise.mm); the game uses them (game/ai/enhanced/Disguise.cpp).
#ifndef _NATIVE_DISGUISE_H_
#define _NATIVE_DISGUISE_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_DISGUISE_NAME 40
#define NATIVE_DISGUISE_MAX_SLEEPERS 16
#define NATIVE_DISGUISE_MAX_MEN 8
#define NATIVE_DISGUISE_MAX_GESTURES 64

#define NATIVE_DISGUISE_MAX_LINES 6
#define NATIVE_DISGUISE_MAX_PATROLS 8
#define NATIVE_DISGUISE_MAX_POINTS 12

// A soldier of the stage's overlay (a clone) who walks up and down a path of his own.
typedef struct {
    int clone;  // his ordinal among the overlay's clones
    int group;  // the spawn group that makes him
    int numPoints;
    float points[NATIVE_DISGUISE_MAX_POINTS][3];
} NativeDisguisePatrol;

// Lines one of which is said, by their ids in the speech catalog ("4_1:0:17").
typedef struct {
    int num;
    char ids[NATIVE_DISGUISE_MAX_LINES][16];
} NativeDisguiseLines;

typedef struct {
    float forget;  // seconds
    float sight;   // meters
    float near;
    float shot;
    // An enlisted man asks for the papers (Questions.cpp).
    float reach;           // meters
    float side;            // degrees
    float gone;
    float wait, again;     // seconds
    float rest;
    float grunts, guards;  // 0 to 1
    NativeDisguiseLines ask, insist, accept, refuse;
    // An NCO or officer studies the player, and knows him.
    float leaderReach;     // meters
    float leaderSide;      // degrees
    float leaderGone;      // meters
    float leaderRest;      // seconds
    float study;           // seconds
    NativeDisguiseLines remark, recognize;
    int numSleepers;
    char sleepers[NATIVE_DISGUISE_MAX_SLEEPERS][NATIVE_DISGUISE_NAME];
    char alarmScripts[NATIVE_DISGUISE_NAME];  // how their name starts; "" for none
    int alarmSound;
    int callTrigger;  // the reinforcements' record, -1 for none
    int numMen;
    int men[NATIVE_DISGUISE_MAX_MEN];
    float callFrom[2], callTo[2];  // where the player must be: x, y
    int endsAt;  // a message, -1 for none
    int gesturesFrom[2];  // the stage whose animations to borrow
    int numPatrols;
    NativeDisguisePatrol patrols[NATIVE_DISGUISE_MAX_PATROLS];
    int numGestures;      // 0 for none
    int gestures[NATIVE_DISGUISE_MAX_GESTURES];
} NativeDisguise;

// Platform: stage <mission>_<stage>'s disguise, with the numbers for a difficulty (level:
// 0 easy, 1 medium, 2 hard, 3 unfair). 0 without one, or if the file is
// malformed (logged).
int NativeDisguiseRead(int mission, int stage, int level, NativeDisguise* out);

#ifdef __cplusplus
}
#endif

#endif
