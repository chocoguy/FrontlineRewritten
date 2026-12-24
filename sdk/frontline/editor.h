// The level editor's link to the game (developer only;
// docs/port/editor-status.md). The platform's part is in
// platform/src/editor/ (Dear ImGui on the display thread); the game's part is
// game/native/editor_view.cpp. In builds without the editor (FRONTLINE_EDITOR
// off) the platform's hooks say no, so the game's part does nothing.
#ifndef _NATIVE_EDITOR_H_
#define _NATIVE_EDITOR_H_

#include "frontline/overlay.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_EDITOR_MAX_PLACED 4096
#define NATIVE_EDITOR_MAX_VOLUMES 512
#define NATIVE_EDITOR_MAX_LIVE 512
#define NATIVE_EDITOR_MAX_THREADS 8
#define NATIVE_EDITOR_RECORD_BYTES 512
#define NATIVE_EDITOR_NAME 40

// A placed object: a record of the level's .bpd (g_pTriggerObjects).
typedef struct {
    int index;                 // the record's index
    int type;                  // xyzProperty_Struct::m_type (3 = soldier, ...)
    unsigned int kind;         // the kind CRC (record word 0x48)
    unsigned int classCRC;     // record word 0x0
    int team;                  // 0 neutral, 1 allied, 2 enemy
    int size;                  // the record's size in bytes
    float position[3];         // world, z up
    float orientation[4];      // a quaternion: w, x, y, z
    int scriptState;           // its script's thread 0 state, or -1 without a live script
    int clone;                 // which of the overlay's clones it is (NativeOverlayCloneOrdinal), or -1
    char script[NATIVE_EDITOR_NAME];  // the record's script (class) name, or ""
} NativeEditorPlaced;

enum {
    NATIVE_EDITOR_LIVE_SOLDIER,
    NATIVE_EDITOR_LIVE_TANK,
    NATIVE_EDITOR_LIVE_BOX,
};

// A live game object from the game's lists (soldiers, tanks, boxes). Several
// can come from one record (spawners).
typedef struct {
    int kind;                  // NATIVE_EDITOR_LIVE_*
    int trigger;               // its record's index, or -1
    int team;                  // its record's team, or -1
    float position[3];
    int health;                // its script data's health word
    int alive;                 // soldiers: whether the AI is alive; others: 1
    int moveMode;              // soldiers: CAIObject::m_moveMode (AIMOVE_*), else -1
    int hasTarget;             // soldiers: whether the AI has a target
    float targetPosition[3];
    int numThreads;            // the script's threads (at most NATIVE_EDITOR_MAX_THREADS shown)
    unsigned short threadStates[NATIVE_EDITOR_MAX_THREADS];
    char script[NATIVE_EDITOR_NAME];  // the script class's name
} NativeEditorLive;

// A light volume of the level's .bpd: inside it, characters and props are lit
// by its lights instead of the level's default ones.
typedef struct {
    float box[6];              // its bounds: min x, y, z, max x, y, z
    int numLights;
    int priority;
    float ambient[3];          // its ambient light's color (0..1), times intensity
    float light[3];            // its first directional light's
} NativeEditorVolume;

// Rewritten's iron sights for the gun in the player's hand
// (native/ironsights.h): its sight entry, which the Viewmodel panel tunes,
// and where its drawn sights land.
enum {
    NATIVE_EDITOR_SIGHT_IRON,      // aims down its sights
    NATIVE_EDITOR_SIGHT_OVERLAY,   // rises, then the original overlay
    NATIVE_EDITOR_SIGHT_FALLBACK,  // the original zoom
};
typedef struct NativeEditorSights {
    int valid;                 // a gun with a sight entry is in hand
    int weaponType;            // EWeaponTypes
    int mode;                  // NATIVE_EDITOR_SIGHT_*
    char name[32];             // the gun's name ("M1 Garand")
    char joint[16];            // the joint the points are in
    float rear[3], front[3];   // the sight points, in the joint's space (metres)
    float up[3];               // the gun's up, in the joint's space
    float relief;              // the eye's distance behind the rear sight
    float raiseTime;           // seconds from the hip to the sights
    float lag;                 // seconds the correction takes to follow the pose
    float animDamp;            // 0..1: how much of the animation's motion is held still
    float nearClip;            // metres: the near clip while raised (0: the original's)
    float raise;               // 0 at the hip, 1 on the sights
    int acting;                // iron sights act now (the setting, and the mode)
    int drawn;                 // the points below are this frame's
    float rearNdc[2], frontNdc[2];  // where the drawn sights land, -1..1 (y up)
} NativeEditorSights;

// Rewritten's squad AI (GP9, game/native/ai/navgraph.cpp and squad.cpp): the
// level's A* path nodes and cover points near the frame's camera, and what
// the squads are doing, for the editor's Squad panel.
#define NATIVE_EDITOR_MAX_NAV_NODES 4096
#define NATIVE_EDITOR_MAX_NAV_LINKS 12288
#define NATIVE_EDITOR_MAX_NAV_COVERS 512
#define NATIVE_EDITOR_MAX_SQUAD_SOLDIERS 192
#define NATIVE_EDITOR_MAX_SQUADS 48

enum {
    NATIVE_EDITOR_NAV_DISABLED = 1,  // a dynamic obstacle blocks it (CPathNode::m_enabled clear)
    NATIVE_EDITOR_NAV_SEEN = 2,      // the player can see it now (the threat map)
    NATIVE_EDITOR_NAV_WATCHED = 4,   // and he's looking that way
    NATIVE_EDITOR_NAV_SOON = 8,      // he could see it after a few seconds' walk
};

typedef struct {
    float position[3];
    int pocket;                // which piece of the graph (pieces have no links between them)
    int flags;                 // NATIVE_EDITOR_NAV_*
} NativeEditorNavNode;

typedef struct {
    float position[3];
    float facing[2];           // out of cover (x, y)
    int peeks;                 // CPF_* bits
    int occupied;              // COVERPOINT_TYPE bits taken
    int pocket;                // its nearest node's, or -1
} NativeEditorNavCover;

// A soldier's job in its squad (squad.cpp).
enum {
    NATIVE_EDITOR_JOB_NONE,
    NATIVE_EDITOR_JOB_HOLD,       // fights from where it is
    NATIVE_EDITOR_JOB_OVERWATCH,  // covers squadmates who move
    NATIVE_EDITOR_JOB_BOUND,      // moves to the next covered spot
    NATIVE_EDITOR_JOB_FLANK,
    NATIVE_EDITOR_JOB_ASSAULT,
    NATIVE_EDITOR_JOB_FALL_BACK,
    NATIVE_EDITOR_JOB_SEARCH,
};

typedef struct {
    float position[3];
    int squad;                 // its squad, or -1
    int team;                  // its fireteam, or -1
    int job;                   // NATIVE_EDITOR_JOB_*
    int hasOrder;              // an ordered spot below
    float order[3];
    int suppressing;           // firing at where the player was last seen
    float suppressAt[3];
    int seesPlayer;
    int token;                 // aims accurately (attack token)
    int roamer;                // free to move (a *_Roamer script)
    int rank;                  // NATIVE_RANK_* (frontline/ranks.h), -1 unranked
    int leads;                 // 0, 1 its fireteam's leader, 2 its squad's (and its team's)
} NativeEditorSquadSoldier;

// A squad's state (squad.cpp).
enum {
    NATIVE_EDITOR_SQUAD_UNAWARE,
    NATIVE_EDITOR_SQUAD_ALERTED,
    NATIVE_EDITOR_SQUAD_ENGAGE,
    NATIVE_EDITOR_SQUAD_ASSAULT,
    NATIVE_EDITOR_SQUAD_FALL_BACK,
    NATIVE_EDITOR_SQUAD_SEARCH,
};

typedef struct {
    int id;
    int state;                 // NATIVE_EDITOR_SQUAD_*
    int teams, members, peak, lost;
    int seeing;                // members who see the player now
    float center[3];
    int known;                 // the player has been seen
    float knownAt[3];          // where, last
    float knownAge;            // seconds ago
    int hasLeader;
    int leaderRank;            // NATIVE_RANK_* of its leader, -1 unranked
    float regroup;             // seconds left without a leader after losing one (0: not regrouping)
} NativeEditorSquadInfo;

typedef struct NativeEditorSquadView {
    int valid;                 // Rewritten's AI runs and the graph is built
    int squadAI;               // the Squad AI setting
    int totalNodes, totalLinks, numPockets, totalCovers;
    float center[3];           // the nodes below are the nearest to this (the camera)
    int numNodes;
    NativeEditorNavNode nodes[NATIVE_EDITOR_MAX_NAV_NODES];
    int numLinks;
    unsigned short links[NATIVE_EDITOR_MAX_NAV_LINKS][2];  // indices into nodes
    int numCovers;
    NativeEditorNavCover covers[NATIVE_EDITOR_MAX_NAV_COVERS];
    int numSoldiers;
    NativeEditorSquadSoldier soldiers[NATIVE_EDITOR_MAX_SQUAD_SOLDIERS];
    int numSquads;
    NativeEditorSquadInfo squads[NATIVE_EDITOR_MAX_SQUADS];
    // The sight cache (sightcache.cpp).
    int sightReady;
    int sightPairs;            // node pairs within 60
    float sightSeconds;        // building it, or reading it
    int sightFromDisk;
    // FRONTLINE_SQUAD_PROBE's findings (0 until it has run).
    float lineTestMicros;      // one static-world sight test on the game thread
    int shotsSeen, shotsHidden;  // enemy shots at the player while seen, while hidden
} NativeEditorSquadView;

// The Viewmodel panel's switches (NativeEditorSightsFlags).
enum {
    NATIVE_EDITOR_SIGHTS_HOLD = 2,  // the gun stays raised, as if aiming
};

// One drawn frame: the camera it was drawn with, the game's own camera, and
// the level's objects.
typedef struct {
    // The camera the frame was drawn with (the editor's free camera, or the
    // game's): world to eye (the eye looks down -z), and the
    // projection: ndc = (projX * eye.x, projY * eye.y) / -eye.z.
    float view[3][4];
    float projX, projY;
    // The game's camera (whichever the scene draws with: the player's, or a
    // cutscene's), before the editor's replaced it: its position and its
    // local-to-world rows (CCamera: right, front, up).
    float gamePosition[3];
    float gameRows[3][3];
    float gameView[3][4];      // and its world to eye
    int mission, stage;        // the shell's numbers (disc folder <mission>_<stage>)
    int difficulty;            // the shell's: 1 easy, 2 medium, 3 hard
    int frozen;                // the game's update was skipped this frame
    // How full the limits are (native/limits.h).
    int discRecords;           // records from the disc (clones come after)
    int maxRecords;
    int activeSoldiers, maxActiveSoldiers, levelMaxActiveSoldiers;
    int actorsUsed, actorsCapacity;
    int scriptObjectsUsed, scriptObjectsCapacity;
    int scriptPoolUsed[3], scriptPoolCapacity[3];
    int factoryFree, factorySlots;  // animated object slots (soldiers, tanks, bodies)
    int renderListPeak, renderListCapacity;  // bytes: the draw list's high-water mark
    int animLightsUsed, animLightsCapacity;  // placed animated lights
    // The level's own lighting, as levelfile.lfc has it (every flag set).
    NativeLevelLighting levelLighting;
    int numVolumes;
    NativeEditorVolume volumes[NATIVE_EDITOR_MAX_VOLUMES];
    // The selected record's bytes (NativeEditorSelected), as the game has
    // them (native byte order, pointers fixed up).
    int selected;              // its index, or -1
    int selectedRank;          // its rank (NATIVE_RANK_*, frontline/ranks.h), -1 none
    // The look it's made with (frontline/stickers.h): its body and uniform, "" if
    // it's no soldier, and the stage they come from.
    char selectedBody[24], selectedUniform[24];
    int selectedLookMission, selectedLookStage;
    int selectedSize;          // bytes copied
    unsigned char selectedBytes[NATIVE_EDITOR_RECORD_BYTES];
    int numPlaced;
    NativeEditorPlaced placed[NATIVE_EDITOR_MAX_PLACED];
    int numLive;
    NativeEditorLive live[NATIVE_EDITOR_MAX_LIVE];
    NativeEditorSights sights;
    NativeEditorSquadView squad;
    // Where a crate would stand if it were put where the camera looks (weapons/AmmoCrates.h):
    // its foot's middle, and its turn in degrees.
    int aimed;
    float aimAt[3], aimYaw;
    char speechStatus[128];  // the Speech window's last audition (game/audio/Speak.cpp)
} NativeEditorFrame;

// The Effects section's Play: particle effects by their names on the disc, with +
// between them, or a gun's flash (its weapon type, or -1), that far before the
// camera, again every so many seconds (0: once).
typedef struct {
    char effects[512];
    int gun;
    float ahead, up, seconds;
    int stop;
} NativeEditorEffect;

// The Speech window's audition: sample `patch` of stage <mission>_<stage>'s
// bank `bank` (0 the ScrBnk, n Load<n>.abk), played at the listener, or stop
// (1) the one playing. A bank the level hasn't loaded is loaded then.
typedef struct {
    int mission, stage, bank, patch;
    int stop;
} NativeEditorAudition;

// Platform hooks (platform/src/editor/editor.mm).
// Whether the game's update is skipped this frame (the editor freezes it).
int NativeEditorFrozen(void);
// The editor's free camera, while it flies: the CCamera rows to draw with
// (right, front, up) and its position. 0 to draw with the game's camera.
int NativeEditorCamera(float rows[3][3], float position[3]);
// The record whose bytes the frame should carry, or -1.
int NativeEditorSelected(void);
// A frame to fill while the editor shows, else NULL; NativeEditorPublish
// hands it to the editor. On the game thread, once a drawn frame.
NativeEditorFrame* NativeEditorBeginFrame(void);
void NativeEditorPublish(void);
// Lighting the editor wants shown now (its live preview), once: 1 and *out,
// or 0. On the game thread.
int NativeEditorTakeLighting(NativeLevelLighting* out);

// A sight entry the Viewmodel panel wants used now, once: 1 and *out, or 0.
// On the game thread.
int NativeEditorTakeSights(NativeEditorSights* out);
// The Viewmodel panel's NATIVE_EDITOR_SIGHTS_* switches (any thread).
int NativeEditorSightsFlags(void);
// An audition the Speech window wants, once: 1 and *out, or 0. On the game thread.
int NativeEditorTakeAudition(NativeEditorAudition* out);
// What the Effects section wants played, once: 1 and *out, or 0. On the game thread.
int NativeEditorTakeEffect(NativeEditorEffect* out);

// Game hooks (game/native/editor_view.cpp), around the single player's
// g_scene.Draw in GameLoop (Moh2.cpp).
void NativeEditorBeginDraw(void);
void NativeEditorEndDraw(int frozen);
// Fills the frame's squad view (game/native/ai/navgraph.cpp), after its
// camera.
void NativeSquadFillEditor(NativeEditorFrame* f);

#ifdef __cplusplus
}
#endif

#endif
