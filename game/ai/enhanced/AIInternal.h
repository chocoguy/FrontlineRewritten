// Rewritten's enhanced enemy AI: what its parts share. The hooks the game
// calls are in the decomp's ai/enhanced/EnhancedAI.h; docs/port/phase2-status.md ("Enemy
// AI") describes the design.
//
// Parts: state.cpp (profiles, the per-object table, randomness, tracing),
// aim.cpp (aim and sight), cover.cpp (cover and running away), grenades.cpp,
// director.cpp (callouts, attack tokens, flanking roles) and script_bias.cpp
// (the soldier scripts' own rolls and timers).
#ifndef FRONTLINE_GAME_NATIVE_AI_INTERNAL_H
#define FRONTLINE_GAME_NATIVE_AI_INTERNAL_H

#include "ai/enhanced/AIMath.h"
#include "ai/AIFilter.h"
#include "ai/AIObject.h"
#include "ai/enhanced/EnhancedAI.h"
#include "frontline/ranks.h"

class CPlayerObject;
class CCoverPoint;
struct CPathNode;
struct NativeEditorSquadView;

namespace nai {

// One difficulty's settings. Easy and Medium keep the aggression ones at the
// original game's values; Hard raises them. Unfair (Hard with the setup
// screen's Unfair AI) takes everything to the limit. FRONTLINE_AI_TUNE
// overrides them by name (kTuneNames in state.cpp).
struct Profile {
    const char* name;
    // Aim (enemies of the player only)
    float inaccuracy;      // scales each soldier's m_inaccuracy (1: original)
    float aimTimeCap;      // caps m_aimTime, the aim's settling time (0: original)
    float lead;            // how much of a moving target's travel during the bullet's flight is led
    float reacquire;       // after this long out of sight (s), the aim error restarts (0: never)
    // Perception
    float reaction;        // scales the reaction delays of target searches and heard sounds
    float proximity;       // radius of the "the player is right there" check (5 originally)
    int scheduleBatch;     // perception checks polled at once (5 originally)
    // The squad
    int tokens;            // soldiers allowed to aim accurately at the player at once
    float tokenHold;       // s before a token passes to another soldier
    float missSpread;      // the others' extra aim error, times the initial aim error
    float calloutRadius;   // squadmates within this of a soldier who sees the player are told
    float calloutDelay;    // s before they hear it
    int flankers;          // soldiers sent round the side in a fight of 3 or more
    // Cover
    float advance;         // weight of cover that gains ground on the threat
    int forwardCover;      // cover type 0 ("forward, at least halfway") can match
    // Grenades
    float grenadeCooldown; // s between enemy grenades
    float grenadeWarn;     // s after a throw before soldiers near where it lands react
    // The soldier scripts' own decisions (script_bias.cpp): 0 leaves them alone
    int scriptBias;
    // Unfair only (1 elsewhere, or 0 for the switches)
    int perfectAim;        // aim at where the target is: no aim error, lag or weapon spread
    int omniscient;        // a hidden target's position is still known
    float sightScale;      // times each enemy's sight range
    float hearingScale;    // times each enemy's hearing radius
    float damageTaken;     // times the damage enemy soldiers take (1/3: three times the health)
    // GP9's squad AI (with the Squad AI setting)
    float exposure;        // extra cost of a route step the player sees, times its length (threat.cpp)
    float squadThink;      // s between squad decisions (squad.cpp)
    int teamSize;          // soldiers in a fireteam
    int teamsPerSquad;
    int squadFlankers;     // a fighting squad's flankers
    int flankMin;          // members a squad needs before it flanks
    int assault;           // squads rush a reloading or hurt player
    float searchAfter;     // s without a sighting before a squad searches
    float boundHold;       // s at a cover before a member may bound on
    int maxBounders;       // members of a squad moving at once
    int boundNeedsCover;   // a bound waits for a squadmate watching the player
    int suppressors;       // members firing at a hidden player's last spot
    int chargers;          // members rushing him in an assault
    float flushAfter;      // s he hides before a grenade flushes him (0: never)
    int searchSpots;       // spots a lost player's squad searches at once
    float barkRest;        // s between a squad's voice barks
    // Ranks (K3): leaders
    float regroup;         // s a squad or fireteam that lost its leader gives no orders
    // Unfair only again (2026-12-24)
    float headShot;        // times a hit's damage on an enemy's head (3 originally)
    float damageDealt;     // times the damage of an enemy soldier's bullets on the player
    int flinch;            // an enemy fighting someone still stops for its hit reaction
    float assaultRest;     // s after a squad's assault before its next
};

extern Profile g_profile;
extern int g_level;  // the profile's row: 0 easy, 1 medium, 2 hard, 3 unfair
extern bool g_trace;

// What the AI keeps per AI object (soldiers, tanks, the player).
enum Role {
    ROLE_NONE,
    ROLE_SUPPRESS,  // holds cover that sees the player
    ROLE_FLANK,     // takes cover round the player's side
};

struct State {
    CAIObject* ai;
    bool soldier;  // infantry
    bool hostile;  // fights the player (team 2)
    bool squad;    // a Soldier* script: hears callouts
    bool roamer;   // a *_Roamer script: free to take flanking cover
    int rank;      // NATIVE_RANK_* (frontline/ranks.h): -1 unranked (ranks off, or not a placed soldier)
    int record;    // the placement record it was made from (-1 unknown)
    int assigned;  // the speech director's assignment + 1 for it (0 not looked up, -1 none)
    Vec3 post;     // where it was made: a rank with an "ai" post takes cover near it
    float postTraceAt;  // next "no cover at its post" trace line
    float nextSight;     // next refresh of m_targetVisible
    float hiddenSince;   // when the target went out of sight (-1: in sight)
    bool token;          // aims accurately
    float tokenSince;
    float tokenRestUntil;
    Vec3 miss;           // the extra aim error's direction, without a token
    float missScale;
    float missUntil;
    int role;
    float roleSince;
    float calloutAt;     // when a pending callout is heard (0: none)
    float quietUntil;    // no new callout before
    float exposedSince;  // at cover, seen by the target since (-1: hidden)
    float grenadeTan;    // launch slope of the soldier's next grenade
    float nearMissUntil;
    // GP9's squads (squad.cpp): 1-based numbers, 0 for none.
    int team;
    int squadId;
    int job;             // NATIVE_EDITOR_JOB_*
    int orderCover;      // an ordered move: the cover's NavCover index + 1, 0 none
    Vec3 orderAt;        // where it stands there
    float orderSince;
    float orderTimeout;
    int badCover;        // a cover it couldn't reach: index + 1, 0 none
    float badUntil;
    CCoverPoint* heldCover;  // the cover it was last seen at
    float heldSince;
    float suppressUntil; // suppressing a hidden player until then
    Vec3 suppressAt;
    Vec3 jitter;         // the suppressing aim's wander
    float jitterUntil;
    float chargeUntil;   // rushing the player in an assault until then
    float chargeNudge;   // next charge event
    bool chargeWords;    // its may-charge and attack-distance words are the assault's
    u32 mayChargeWas;    // and what they were
    float attackDistWas;
    float fellBackAt;    // the squad's fall back it has already moved for
    Vec3 searchAt;       // a search order's spot (job SEARCH)
    float searchSince;
    float searchNudge;   // next noise there, for a soldier not fighting
    float flushUntil;    // told to throw a flush grenade until then
    float searchStay;    // s it gets to reach its search spot
    float huntUntil;     // running at its search spot (as a charge) until then
    // The speech director (SpeechDirector.cpp).
    int voice;           // its voice: the director's voice bank + 1, 0 none yet
    float talkUntil;     // saying a line until then
    float speechRest;    // says nothing new before
    float lastNearMiss;  // nearMissUntil when the director last looked (a new near miss: taunt)
    float chatRest;      // no idle chat before (S5)
    float mutterAt;      // a lone calm soldier's next mutter (0: not set yet)
    bool soldierScript;  // SoldierA_Roamer's code, whatever its class's name (defenders, guards, ...)
    bool balcony;        // SoldierA_Balcony's, which has a hit reaction of its own
    bool unflinching;    // its script's flinch word is cleared (Aim.cpp)
    int logicWas;        // its logic state at the last update (for the trace)
    bool knows;          // the player's disguise doesn't fool it any more (Disguise.cpp)
    int papers;          // whether it asks for the player's (Questions.cpp's PAPERS_*)
    float wondersAt;     // an NCO or officer who lost sight of the player leaves him alone until then
    bool uneasy;         // something has put it on its guard (Questions.cpp)
};

// Its rank's "ai" rule (ranks.json), or NULL unranked; and the flags with
// their defaults for an unranked soldier.
const NativeRankRule* RuleOf(const State* s);
bool MayMove(const State* s);
bool MayFlank(const State* s);
bool MayCharge(const State* s);
bool RanksFirst(const State* s);   // picked first to rush and to throw
bool BoundsLast(const State* s);
bool KeepsBehind(const State* s);
float PostRadius(const State* s);  // 0: any cover

State* Find(const CAIObject* ai);
State* FindByNode(const ISceneNode* node);
int NumStates();
State* StateAt(int i);

// The AI clock (seconds) and frame.
float Now();
u32 Frame();

// Randomness of its own (seeded per level), so the game's own sequence is
// what the original draws.
float Random();                              // [0, 1)
float RandomRange(float lo, float hi);       // [lo, hi)
float RandomSigned(float lo, float hi);      // +-[lo, hi)

// The player (single player) and its AI object, or NULL.
CPlayerObject* Player();
CAIObject* PlayerAI();
Vec3 PlayerEye();
Vec3 PlayerLook();  // unit

// Whether the line between two points is clear for seeing (counts the test).
bool ClearSight(const Vec3& from, const Vec3& to, CAIFilterObject* ignore);
bool ClearPath(const Vec3& from, const Vec3& to, CAIFilterObject* ignore);
float HitDistance(const Vec3& from, const Vec3& to);  // to the first hit, or -1

bool Alive(const CAIObject* ai);
BSObject* ScriptOf(const CAIObject* ai);
int LogicState(CAIObject* ai);             // its script's logic state, or -1
u32* RoamerWords(const State* s);          // SoldierA_Roamer's instance words, or NULL

// Where `target` can be seen from: the player's camera, a soldier's eye.
Vec3 EyeOf(const CAIObject* target);

// Prints a line with the AI time when FRONTLINE_AI_TRACE is set.
void Trace(const char* format, ...);
void CountLineTest();

// Per-part resets for a new level or a restart.
void ResetCover();
void ResetGrenades();
void ResetDirector();
void ResetScriptBias();
void ResetNavGraph();
void ResetSquads();

// The speech director's think, each AI frame (Speech.cpp: its tools, then
// SpeechDirectorThink).
void SpeechThink(float now, CAIObject* player);
void SpeechDirectorThink(float now, CAIObject* player);
void DeathTauntThink(CAIObject* player);  // DeathTaunt.cpp: its test and trace

// SpeechDirector.cpp: what the squad brain asks a soldier to say. Each says
// a line of the soldier's (lines.json) or a shout of his voice set (event
// 15), if the director lets him speak now (on, his voice loaded, no scene
// talking, him not talking or resting, at most two talking). Returns whether
// he speaks.
enum SpeechIntent {
    SAY_CONTACT,     // he sees the player (first contact, or found again)
    SAY_ASSAULT,     // rushing him
    SAY_MOVING,      // moving to cover (a bound, flank, fall back)
    SAY_GRENADE,     // throwing one (a flush)
    SAY_SUSPICIOUS,  // heard or saw something (his squad alerted)
    // A leader's (S4): alarm after first contact, and orders.
    SAY_ALARM,
    SAY_HOLD,           // suppress, wait for a clear shot
    SAY_SEARCH,
    SAY_ASSAULT_ORDER,
    SAY_FLUSH,
    SAY_CALLOUT,  // where the player went (he just hid)
    SAY_TAUNT,    // the director's own (near misses, the player reloading or hurt)
    SAY_ACK,      // the director's own, after an order line
    SAY_COUNT
};
bool SpeechSay(State* s, int intent, const char* why);
bool SpeechCanSay(const State* s);
// A leader's order: said now if he can (a line, or for some a shout; 30% of
// order lines are acknowledged by a squadmate near him once it ends).
// Returns how long the order's move should wait so it follows the voice:
// 0.7 s after a line starts, 0.3 s after a shout, 0 if nothing was said.
float SpeechOrder(State* leader, int intent, const char* why);
// `s` says `intent` after `delay` s (if he still can then).
void SpeechLater(State* s, int intent, float delay, const char* why);
bool SpeechOn();  // the director runs this level (else GP9's voice-event barks)

// GP9's squad AI (docs/port/squad-ai-plan.md): whether it runs now (the
// enhanced AI and the Squad AI setting, which can change at any time).
bool SquadOn();

// navgraph.cpp: the tactical world model's graph. NavUpdate builds the
// level's graph (and its sight cache) at the first director update, then
// refreshes the threat map and runs FRONTLINE_SQUAD_PROBE; NavProbeShot counts
// an enemy shot for the probe. Nodes are indices into the level's
// CPathNodeList.
void NavUpdate();
void NavProbeShot(const State* s);
int NavNumNodes();
int NavPocket(int node);  // -1 for no node
const CPathNode* NavNode(int node);
Vec3 NavPos(int node);
int NavIndex(const CPathNode* node);  // -1 if not one of the level's
int NavNearest(const Vec3& at);       // -1 without nodes
// The level's cover points (in the same order as cover.cpp's) and each one's
// nearest node.
int NavNumCovers();
CCoverPoint* NavCover(int i);
int NavCoverNode(int i);
int NavCoverIndex(const CCoverPoint* cover);  // -1 if not one

// sightcache.cpp: which nodes see which (within 60), per level, from every
// compartment's collision. SightBlocked may run on any thread, while the game
// thread waits.
enum {
    SIGHT_STAND = 1,   // clear at standing eye height (1.5)
    SIGHT_CROUCH = 2,  // clear at crouching eye height (1.0)
};
void ResetSight();
void SightBuild(int numNodes, const Vec3* pos, const void* nodeData, int nodeBytes);
bool SightBlocked(const Vec3& from, const Vec3& to);
bool SightReady();
int SightEntries();
float SightBuildSeconds();
bool SightFromDisk();
int SightRow(int node, const u16** nbr, const u8** bits);  // the row's length
int SightBits(int a, int b);                               // SIGHT_*, 0 beyond 60

// threat.cpp: the threat map (what the player sees), every 0.2 s, and A*
// steps priced by it.
enum {
    THREAT_SEEN = 1,     // the player can see the node now
    THREAT_WATCHED = 2,  // and it's where he's looking
    THREAT_SOON = 4,     // he could see it after a few seconds' walk
};
void ResetThreat();
void ThreatUpdate();
int ThreatFlags(int node);
int ThreatPlayerNode();
float NodeExposure(int node);  // 0 hidden .. 1 watched

// tactics.cpp: where a squad member should go for a job. Routes searches the
// graph from a node, walking distance and cost with exposure priced in;
// ChooseCover scores every cover point within reach for the job.
struct Pick {
    State* s;
    int job;           // NATIVE_EDITOR_JOB_BOUND, _FLANK, _FALL_BACK
    Vec3 at;           // the soldier
    int node;          // his nearest node
    Vec3 known;        // where the squad last saw the player
    int knownNode;
    Vec3 center;       // the squad's middle
    float reach;       // how far to walk at most
    float side;        // flank: which side (+1 / -1 of the line from the player to the squad), 0 either
};
void Routes(int start, float reach, float weight);
bool RouteTo(int node, float* dist, float* cost);
int ChooseCover(const Pick& p, float* score);         // a cover index, or -1
float ScoreCover(const Pick& p, int cover, bool here);  // the same score for one cover (here: no route)
bool CoverClaimed(int cover, const State* except);     // squad.cpp: ordered or held by another
float Spacing(const State* s, const Vec3& spot);       // squad.cpp: crowding by squadmates
// Spots a player last seen at `known` could have reached by `reach` of
// walking, hidden from every node in `watchers`, spread apart and away from
// visited ones; how many it found (at most `max`).
int SearchSpots(int knownNode, float reach, const int* watchers, int numWatchers, const Vec3* visited,
                int numVisited, Vec3* out, int max);

// squad.cpp: the squads, once a frame from the director while SquadOn();
// SquadOff lets them go when the setting goes off; SquadMemberDied counts a
// loss; SquadCenterOf is a soldier's squad's middle (or SquadCenter's);
// FillSquadSoldiers fills the editor's view of them.
enum {
    SQUAD_UNAWARE,
    SQUAD_ALERTED,
    SQUAD_ENGAGE,
    SQUAD_ASSAULT,
    SQUAD_FALL_BACK,
    SQUAD_SEARCH,
};
void SquadUpdate();
void SquadOff();
int SquadChargeVerdict(const State* s);  // 1 charge, -1 don't, 0 the script's roll
bool SquadCharging(const State* s);      // rushing the player: no cover for it
bool Suppressing(const State* s);
CCoverPoint* OrderedCover(State* s, const CAIFilterRealPosition* threat);
void SquadMemberDied(State* s);
bool SquadCenterOf(const State* s, Vec3* out);
State* SquadLeaderOf(const State* s);  // its squad's leader, or NULL
int SquadStateOf(const State* s);      // its squad's SQUAD_*, or -1 without one
void FillSquadSoldiers(NativeEditorSquadView* v);

// cover.cpp: the way out of a cover point (unit, from its orientation), where
// a soldier stands at it for a peek type, and its team (0 any).
Vec3 CoverFacing(const CCoverPoint* cover);
Vec3 CoverStandSpot(const CCoverPoint* cover, int type);
int CoverTeamOf(const CCoverPoint* cover);

// script_bias.cpp: where the running built-in was called from: the class
// whose code it is, the thread and the word in that class's own code.
bool CallSite(const char** cls, int* thread, int* word);
// Whether a script class is `name` or derives from it.
bool DerivesFrom(BSClass_struct* c, const char* name);

// grenades.cpp: where a grenade near `node` will land, if it is one.
bool GrenadeLanding(const ISceneNode* node, Vec3* out);

// director.cpp: the middle of the squad fighting the player (false if none);
// whether the player is reloading or hurt (flankers press harder).
bool SquadCenter(Vec3* out);
bool PlayerPressed();
// director.cpp: `ai` hears the player make a noise at `at` after `delay` frames.
void TellNoiseAt(CAIObject* ai, const Vec3& at, int delay);

inline Vec3 ToVec(const CAIFilterRealPosition& p) { return Vec3(p.field_0x0, p.field_0x4, p.field_0x8); }
inline Vec3 ToVec(const CAIFilterRealVector3& p) { return Vec3(p.field_0x0, p.field_0x4, p.field_0x8); }
inline CAIFilterRealPosition ToPos(const Vec3& v) {
    CAIFilterRealPosition p;
    p.field_0x0 = v.x;
    p.field_0x4 = v.y;
    p.field_0x8 = v.z;
    return p;
}

}  // namespace nai

#endif
