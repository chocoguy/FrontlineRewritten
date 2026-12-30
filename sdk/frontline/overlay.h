// Level overlays (docs/port/editor-status.md). An overlay is a stage's list
// of edits to the placed objects of its .bpd, saved by the level editor as
// content/levels/<m>_<s>.json and applied as the stage loads.
// The platform reads the file (platform/src/overlay.mm); the game applies the
// edits (game/native/level_overlay.cpp) from LoadPropertyData, between
// patching the records and creating their scripts.
#ifndef _NATIVE_OVERLAY_H_
#define _NATIVE_OVERLAY_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NATIVE_OVERLAY_MAX_SETS 16

// One value written into a record: `width` bytes (1, 2 or 4) at `offset`,
// native byte order. 12.4 fields are their s16.
typedef struct {
    int offset;
    int width;
    unsigned int value;
} NativeOverlaySet;

enum {
    NATIVE_OVERLAY_MOVE = 1 << 0,    // position and orientation replaced
    NATIVE_OVERLAY_DELETE = 1 << 1,  // the record's type set to 0, so nothing is created from it
    NATIVE_OVERLAY_CLONE = 1 << 2,   // a new placed object copied from `record` (with MOVE: placed there)
    NATIVE_OVERLAY_LIGHT = 1 << 3,   // an animated light (type 14) given one steady color and intensity
};

// The edits to one record. It's applied only if the record is still the one
// the editor saw: same index, class CRC (record word 0x0) and position
// (`at`, the disc's, within 0.01). A stale edit is skipped and logged.
typedef struct {
    int record;
    unsigned int classCRC;
    float at[3];
    int flags;                 // NATIVE_OVERLAY_*
    float position[3];         // with NATIVE_OVERLAY_MOVE
    float orientation[4];      // w, x, y, z
    int numSets;
    NativeOverlaySet sets[NATIVE_OVERLAY_MAX_SETS];
    int lightColor[3];         // with NATIVE_OVERLAY_LIGHT: 0..255
    float lightIntensity;
} NativeOverlayEdit;

// Platform: the edits for stage <mission>_<stage> (0 edits without a
// file). The array stays valid until the next call.
int NativeLevelOverlay(int mission, int stage, const NativeOverlayEdit** edits);

// Game: applies the current stage's overlay to the patched records
// (g_pTriggerObjects): first the clones, appended as new records (copies of
// their sources as the disc has them), then the edits. From
// LoadPropertyData, once per load.
void NativeApplyLevelOverlay(void);

// A stage's lighting (the overlay's "level" block, for day/night versions).
// Each part replaces the level's own setting (levelfile.lfc's settings
// resource) only if its flag is set.
enum {
    NATIVE_LEVEL_FOG = 1 << 0,      // fogColor, fogStart, fogEnd
    NATIVE_LEVEL_CLEAR = 1 << 1,    // clearColor: the screen behind everything
    NATIVE_LEVEL_AMBIENT = 1 << 2,  // ambientColor, ambientIntensity (characters and props outdoors)
    NATIVE_LEVEL_LIGHT1 = 1 << 3,   // directional light i (0-2) is NATIVE_LEVEL_LIGHT1 << i
    NATIVE_LEVEL_VOLUME_TINT = 1 << 6,  // volumeTint: times every light volume's colors (indoors)
};

typedef struct {
    int flags;  // NATIVE_LEVEL_*
    int fogColor[3];  // 0..255
    float fogStart, fogEnd;
    int clearColor[3];
    int ambientColor[3];
    float ambientIntensity;
    float lightDir[3][3];
    int lightColor[3][3];
    float lightIntensity[3];
    float volumeTint[3];
} NativeLevelLighting;

struct LevelFileContentsStruct_;

// Platform: stage <mission>_<stage>'s lighting (flags 0 without a file). It also sets the renderer's world and sky
// tints for the stage (identity without them).
void NativeLevelLightingFor(int mission, int stage, NativeLevelLighting* out);

// Game: writes the current stage's lighting into the level's settings
// resource before LoadLevelSettings reads it (and scripts' SetDefaultFogParams
// later). Every load and restart.
void NativeApplyLevelSettings(struct LevelFileContentsStruct_* settings);

// Game: applies lighting now, as LoadLevelSettings would have (the level
// editor's live preview): the settings resource, the fog, the clear color
// and the default lights. Light volumes aren't touched.
void NativeApplyLevelLightingNow(const NativeLevelLighting* lighting);

// Game: a script sets the fog: for a stage at another time of day than the disc's, `rgb`
// (0..255) and the distances as they'd be there, by what that did to the level's own fog.
void NativeRelitFog(int rgb[3], float* start, float* end);

// Game: the current stage's own lighting, as levelfile.lfc has it (before
// any overlay's): 1 and *out with every flag set, or 0 before a level.
int NativeLevelOwnLighting(NativeLevelLighting* out);

// Game: which of the overlay's clones record `record` is (its place among
// the file's clones, counting skipped and deleted ones), or -1.
int NativeOverlayCloneOrdinal(int record);

// Cross-stage imports: what a stage borrows from other stages (the game side
// is game/world/imports/). They come from the overlay's "imports" block, or,
// for every stage, from the "imports" block of the file FRONTLINE_IMPORTS
// names (for tests).
enum {
    // An enemy gun: its model (borrowed from any stage that has the file) and
    // later its gun bank (from the donor stage).
    NATIVE_IMPORT_WEAPON = 1,
    // A soldier type (levelfile.lfc type 9) or a static object (type 0xA) of
    // the donor stage: its record joins the stage's own, its files borrowed.
    NATIVE_IMPORT_SOLDIER = 2,
    NATIVE_IMPORT_PROP = 3,
    // A composed soldier type (content/levels/soldier-types.json): crc is its
    // name's crc32, the CRC a soldier's kind uses.
    NATIVE_IMPORT_TYPE = 4,
    // A speech bank of the donor stage, loaded whole beside the stage's own
    // banks: its ScrBnk (bank 0) or its Load<bank>.abk. Only game features add
    // these (the speech director, game/ai/enhanced/Speech.cpp), not overlays.
    NATIVE_IMPORT_SPEECH = 5,
};

typedef struct {
    int kind;                    // NATIVE_IMPORT_*
    int fromMission, fromStage;  // the donor stage (soldiers and props need one); 0, 0: any stage that has it
    int weaponType;              // weapons: the weapon type (its index in weapbul_*.dat), or -1
    unsigned int crc;            // weapons: the weapon CRC, or 0 (either names the gun); records: the record's CRC
    unsigned int alias;          // records: the CRC the copy gets instead (0: its own); lets a stage
                                 // have a donor's version of a CRC it already has. A weapon's (only
                                 // weapons/NewGuns.h has them) makes it another gun, `weaponType`,
                                 // which isn't the one `crc` names
    int player;                  // weapons: the player's first-person gun too (its record from the donor)
    int keepVoice;               // soldiers: speaks with the stage's own voice bank, not the donor's
                                 // (2_1's and 3_3's are their allies' voices); set by game features
    int bank;                    // speech: 0 for the ScrBnk, n for Load<n>.abk
} NativeImport;

// Platform: stage <mission>_<stage>'s imports (0 without any). The array
// stays valid until the next call.
int NativeLevelImports(int mission, int stage, const NativeImport** imports);

// A part of a composed soldier type: a file or pack texture of stage
// <mission>_<stage>; mission 0 keeps the base's.
typedef struct {
    int mission, stage;
    char name[64];
} NativeTypePart;

// A composed soldier type: a base soldier record (any stage's), with parts
// from other stages. The body mesh binds with its stage's pack (its other
// parts' textures); the uniform, face and face texture come from theirs.
typedef struct {
    unsigned int crc;  // crc32 of the name
    char name[48];
    int baseMission, baseStage;
    unsigned int baseCrc;
    NativeTypePart body;         // .dmf
    NativeTypePart uniform;      // the body's "mohf_body" texture
    NativeTypePart face;         // .dmf (morphing head)
    NativeTypePart faceTexture;  // the face's texture
    NativeTypePart headgear;     // .msh
    int noHeadgear;              // 1: bareheaded
    int hasHeadgearOffset;
    float headgearOffset[3];     // metres from the head joint
    int voiceMission, voiceStage;  // later (sounds): whose voice bank; 0: the base's stage
} NativeSoldierType;

// Platform: every composed soldier type (0 without the file). The array stays
// valid until the next call.
int NativeSoldierTypes(const NativeSoldierType** types);

#ifdef __cplusplus
}
#endif

#endif
