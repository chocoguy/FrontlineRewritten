// Native build only: level overlays (docs/port/editor-status.md in
// FrontlineRewritten). An overlay is a stage's list of edits to the placed
// objects of its .bpd, saved by the level editor as content/levels/<m>_<s>.json
// and applied by Rewritten as the stage loads (Classic never applies one).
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

// Platform: the edits for stage <mission>_<stage>, in Rewritten (0 edits in
// Classic, or without a file). The array stays valid until the next call.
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

// Platform: stage <mission>_<stage>'s lighting, in Rewritten (flags 0 in
// Classic or without a file). It also sets the renderer's world and sky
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

// Game: the current stage's own lighting, as levelfile.lfc has it (before
// any overlay's): 1 and *out with every flag set, or 0 before a level.
int NativeLevelOwnLighting(NativeLevelLighting* out);

// Game: which of the overlay's clones record `record` is (its place among
// the file's clones, counting skipped and deleted ones), or -1.
int NativeOverlayCloneOrdinal(int record);

#ifdef __cplusplus
}
#endif

#endif
