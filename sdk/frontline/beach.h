// D-Day's beach (docs/port/dday-plan.md): the numbers and places in
// content/levels/beach.json. The platform reads them (platform/src/beach.mm);
// the game's beach director uses them (game/world/Beach.cpp).
#ifndef _NATIVE_BEACH_H_
#define _NATIVE_BEACH_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_BEACH_MAX_SOLID 96
#define NATIVE_BEACH_MAX_COVER 128
#define NATIVE_BEACH_MAX_HOLD 64
#define NATIVE_BEACH_MAX_KEEP_OUT 32
#define NATIVE_BEACH_MAX_GUNNERS 8
#define NATIVE_BEACH_MAX_LANES 12

typedef struct {
    float x, y;    // its middle (meters; +y is inland)
    float hx, hy;  // half its size
} NativeBeachSolid;

typedef struct {
    float x, y;
    int kneel;  // he kneels and aims here (what's in front is tall enough); otherwise he huddles
} NativeBeachSpot;

typedef struct {
    float x, y, radius;
} NativeBeachKeepOut;

typedef struct {
    int record;        // the machine gunner's spawner
    float minX, maxX;  // his stretch of the beach: who falls there falls to him
} NativeBeachGunner;

typedef struct {
    float x, y;  // where the middle of a landing craft comes to rest, its bow inland
} NativeBeachLane;

typedef struct {
    int alive;                      // men from the boats alive at once
    float survive;                  // the share of them that reaches the shingle
    int hold;                       // how many stay there at most
    float rushMin, rushMax;         // men who get up together
    float rushEveryMin, rushEveryMax;  // seconds between two rushes
    float rushReach;                // meters: how near each other they are
    float legMin, legMax;           // meters run in one go
    float waitMin, waitMax;         // seconds down before a man may get up again
    float shoutEveryMin, shoutEveryMax;  // seconds between two shouts, whoever's
    float landMinX, landMaxX;       // how wide the beach is
    float surfY;                    // where the sea ends
    float shingleY;                 // past it, a man has made it
    float firstDeathY;              // nobody falls before it
    float helmets;                  // the share of the dead whose helmet comes off
    float scorchMin, scorchMax;     // meters: how far a shell's mark reaches from its middle
    float gunnersEvery;             // seconds between the gunners' first appearances
    float gunnersSpare;             // meters: they don't aim at men this near the player
    int boatsAtOnce;                // landing craft on their way in or out, or unloading, at once
    int boatLoad;                   // men who come out of one
    float boatPace;                 // seconds between two of them
    float boatSpeed;                // meters a second
    float boatEveryMin, boatEveryMax;  // seconds between two boats setting out
    float boatHit;                  // the share of them that's hit
    int boatWrecks;                 // but no more than this many
    int boatSound;                  // the record whose sounds a boat that's hit has
    int numLanes;
    NativeBeachLane lanes[NATIVE_BEACH_MAX_LANES];
    int numGunners;
    NativeBeachGunner gunners[NATIVE_BEACH_MAX_GUNNERS];
    int numSolid;
    NativeBeachSolid solid[NATIVE_BEACH_MAX_SOLID];  // what men run round
    int numKeepOut;
    NativeBeachKeepOut keepOut[NATIVE_BEACH_MAX_KEEP_OUT];  // where nobody gets down: the disc's scenes
    int numCover;
    NativeBeachSpot cover[NATIVE_BEACH_MAX_COVER];   // where they drop
    int numHold;
    NativeBeachSpot holds[NATIVE_BEACH_MAX_HOLD];    // where they stay, at the shingle
} NativeBeach;

// Platform: stage <mission>_<stage>'s beach. 0 without one, or if the file is
// malformed (logged).
int NativeBeachRead(int mission, int stage, NativeBeach* out);

#ifdef __cplusplus
}
#endif

#endif
