// Enemy ranks (docs/port/phase2-status.md, "Enemy ranks and speech"): the
// rules in content/levels/ranks.json and a stage's hand-set ranks (its
// overlay's "ranks" block). The platform reads both (platform/src/ranks.mm,
// platform/src/overlay.mm); the game hands out the ranks and writes each
// soldier's look and guns (game/ai/enhanced/Ranks.cpp). tools/ranks.py makes
// the same choices from the same rules, as the reference.
#ifndef _NATIVE_RANKS_H_
#define _NATIVE_RANKS_H_

#ifdef __cplusplus
extern "C" {
#endif

enum {
    NATIVE_RANK_NONE = -1,
    NATIVE_RANK_CONTRACTOR = 0,
    NATIVE_RANK_GRUNT,
    NATIVE_RANK_GUARD,
    NATIVE_RANK_NCO,
    NATIVE_RANK_OFFICER,
    NATIVE_RANK_COUNT
};

enum {  // what a body and uniform are ("dress")
    NATIVE_DRESS_NONE = 0,
    NATIVE_DRESS_FIELD,
    NATIVE_DRESS_OFFICER,
    NATIVE_DRESS_WORKER,
    NATIVE_DRESS_CIVILIAN,
    NATIVE_DRESS_OFFDUTY,
    NATIVE_DRESS_SPECIAL,
    NATIVE_DRESS_ALLIED
};

enum {  // what's on the head
    NATIVE_HEAD_BARE = 0,
    NATIVE_HEAD_HELMET,
    NATIVE_HEAD_SIDECAP,
    NATIVE_HEAD_FIELDCAP,
    NATIVE_HEAD_OFFICERCAP,
    NATIVE_HEAD_WORKER,
    NATIVE_HEAD_CIVHAT,
    NATIVE_HEAD_ALLIED
};

enum {  // a look's service (NATIVE_BRANCH_ANY: none shown)
    NATIVE_BRANCH_ANY = 0,
    NATIVE_BRANCH_ARMY,
    NATIVE_BRANCH_SS,
    NATIVE_BRANCH_AIR,
    NATIVE_BRANCH_NAVY,
    NATIVE_BRANCH_SPECIAL
};

enum {  // a rank's gun rule
    NATIVE_GUNS_KEEP = 0,  // the disc's
    NATIVE_GUNS_HANDGUN,   // a handgun only: the disc's, else the primary
    NATIVE_GUNS_ONLY,      // the primary only
    NATIVE_GUNS_LONG       // the disc's long gun, else one drawn from the long weights
};

#define NATIVE_RANK_MAX_STAGES 40
#define NATIVE_RANK_MAX_DRESS 128
#define NATIVE_RANK_MAX_PATTERNS 32
#define NATIVE_RANK_MAX_LOOKS 12
#define NATIVE_RANK_MAX_GUNS 48
#define NATIVE_RANK_MAX_SCRIPTS 48
#define NATIVE_RANK_NAME 32
#define NATIVE_RANK_MAX_BORROW 256

typedef struct {
    char key[NATIVE_RANK_NAME];  // lower case: "bm16" or "bm16/bt10"
    int value;                   // NATIVE_DRESS_*
} NativeRankDress;

typedef struct {
    char pattern[NATIVE_RANK_NAME];  // matched anywhere in the name, any case
    int value;                       // NATIVE_HEAD_* or NATIVE_BRANCH_*
} NativeRankPattern;

typedef struct {
    int numLooks;  // the dress:headgear looks that fit, best first
    int lookDress[NATIVE_RANK_MAX_LOOKS];
    int lookHead[NATIVE_RANK_MAX_LOOKS];
    int guns;     // NATIVE_GUNS_*
    int primary;  // a weapon type (-1 none)
    int grenade;  // carries one
    // "civvies": this share (percent) of the rank's soldiers whose disc look
    // fits and is one of the "from" looks wear one of these civilian looks
    // instead (on one of the bodies), if the stage has one.
    float civviesShare;
    int numCivviesFrom;
    int civviesFromDress[4];
    int civviesFromHead[4];
    int numCivviesLooks;
    int civviesDress[4];
    int civviesHead[4];
    int numCivviesBodies;
    char civviesBodies[8][NATIVE_RANK_NAME];  // body stems, lower case
    int numAvoid;
    char avoid[4][NATIVE_RANK_NAME];  // bodies (stems, lower case) whose looks never fit the rank
    // "ai": how the squad brain treats the rank (ranks.json "aiNote").
    int aiMove, aiFlank, aiCharge;  // may be sent on moves, flanks, rushes (default 1)
    int aiFirst;                    // picked first to rush and to throw a flush grenade
    int aiBoundLast;                // bounds only when no one else can
    int aiBehind;                   // takes cover behind its squad's middle
    float aiPost;                   // m: takes cover only this near where it was placed (0 any)
    float aiAimScale, aiReactScale; // times its aim error and its reaction delays (default 1)
} NativeRankRule;

// A look a stage borrows for a rank: a soldier record of another stage
// (ranks.json "borrow", written by tools/ranks.py borrow).
typedef struct {
    int mission, stage;          // the borrowing stage
    int rank;                    // NATIVE_RANK_*
    int fromMission, fromStage;  // the donor
    unsigned int crc;            // the donor's soldier record
} NativeRankBorrow;

typedef struct {
    int mission, stage;
    int numBranches;
    int branches[4];  // NATIVE_BRANCH_*, the first is the stage's main one
    int helmets;      // "helmets": a new look here always has a helmet, and one fits any rank but contractor
} NativeRankStage;

typedef struct {
    int numStages;
    NativeRankStage stages[NATIVE_RANK_MAX_STAGES];
    int numDress;
    NativeRankDress dress[NATIVE_RANK_MAX_DRESS];
    int numHeadgear;
    NativeRankPattern headgear[NATIVE_RANK_MAX_PATTERNS];  // first match wins; none: bare
    int numBranches;
    NativeRankPattern branches[NATIVE_RANK_MAX_PATTERNS];  // the headgear's service, first match
    int numUniformBranches;
    NativeRankPattern uniformBranches[NATIVE_RANK_MAX_PATTERNS];  // pattern: a uniform texture, lower case, whole
    NativeRankRule ranks[NATIVE_RANK_COUNT];
    int numHandguns;
    int handguns[NATIVE_RANK_MAX_GUNS];
    int numLong;
    int longGuns[NATIVE_RANK_MAX_GUNS];
    int numGrenades;
    int grenades[4];  // the first the stage has
    int numAnimationChecks;  // a gun in a check's list only where the stage's animations have its state
    struct {
        int state;
        int numGuns;
        int guns[16];
    } animationChecks[8];
    int numLongWeights;
    int longWeightType[16];  // ascending
    float longWeight[16];
    float areaJoin;
    int officerMin, ncoMin;
    float ncoPer;
    int numKeepScripts;
    char keepScripts[NATIVE_RANK_MAX_SCRIPTS][NATIVE_RANK_NAME];
    int numOfficerScripts;
    char officerScripts[16][NATIVE_RANK_NAME];
    int uniformedWorkersAreSoldiers;  // assign.uniformedWorkers "soldier"
    char skeleton[NATIVE_RANK_NAME];   // assign.skeleton: the only looks handed out (others lack the soldiers' animations)
    int numNeverHandOut;
    char neverHandOut[8][NATIVE_RANK_NAME];  // assign.neverHandOut: bodies never given as a new look (lower case)
    int numBorrow;
    NativeRankBorrow borrow[NATIVE_RANK_MAX_BORROW];
} NativeRankRules;

// Platform: the rules (ranks.json), or NULL without the file or if it's
// malformed (logged). Read again each call; the struct stays valid until the
// next call.
const NativeRankRules* NativeRankRulesRead(void);

// A hand-set rank: the overlay's "ranks" block.
typedef struct {
    int record;  // the record, or the clone's ordinal (with clone)
    int clone;
    unsigned int classCRC;
    float at[3];
    int rank;  // NATIVE_RANK_*
} NativeRankRecord;

// Platform: stage <mission>_<stage>'s hand-set ranks (0 without any) and its
// branches if the overlay replaces them (*numBranches 0 if not). The array
// stays valid until the next call.
int NativeLevelRanks(int mission, int stage, const NativeRankRecord** records, int* numBranches, int branches[4]);

// Game: Gameloop_Init, after the imports' LevelStart: the rank guns the stage
// lacks (the ranks' primaries) and the looks it borrows are imported.
void NativeRanksLevelStart(int mission, int stage, int multiplayer);

// Game: LoadPropertyData, after the overlay: hands out the ranks and writes
// each enemy soldier's kind (0x48) and guns (0x98, 0x9C, 0xA0). Once a load.
void NativeApplyRanks(void);

// Game: CreateGerman, once a soldier from `record` is armed: with
// FRONTLINE_RANK_TRACE, logs the kind and guns it was made with (a
// CSoldierObject*), which tools/ranks.py compare checks.
void NativeRankSpawned(int record, void* soldier);

// Game: rank `rank`'s rule this level (its "ai" for the squad brain), or
// NULL when ranks are off or `rank` is NATIVE_RANK_NONE.
const NativeRankRule* NativeRankRuleOf(int rank);

// Game: a placed record's rank (NATIVE_RANK_NONE if it has none).
int NativeRankOfRecord(int record);

#ifdef __cplusplus
}
#endif

#endif
