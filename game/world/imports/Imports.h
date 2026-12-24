// Cross-stage imports: a stage borrowing models (with their textures,
// animations and sounds, in later milestones) from other stages. The list
// comes from the platform (NativeLevelImports in frontline/overlay.h: the
// overlay's "imports" block). Single player only. tools/assets.py shows what
// an import pulls in; the plan's milestones I0-I8 add the layers.
//
// Files (milestone I1): only names some import needs (its borrow set) may
// come from other stages. TLT_LoadFileFromLevelBigFile asks here after the
// stage's own archive and the disc, so a stage without imports loads exactly
// as before. A borrowed file is read once a boot into a buffer of its own and
// handed out again for later requests, so TLT_LoadFromRepository's dedupe by
// address (and the in-place relocation it guards) still happens once; it is
// never freed (TLT_CloseFile asks OwnsFile). A reboot (level change) clears
// it all with the game's memory.
//
// Player guns (milestone I6): a weapon import with "player" also imports its
// first-person record (levelfile.lfc type 0x13) from its "from" stage, bound
// with that stage's pack like a soldier; its icon may be borrowed. Every
// stage's emt already has every player gun's first-person animations
// (weapon_cb clips for all 16 types), so none are merged.
//
// Records (milestone I2): an imported soldier type or static object is the
// donor stage's levelfile.lfc record, appended to the stage's own resources
// (MergeRecords), so the factories that walk them by type (CAnimObjectFactory,
// CStaticObjectFactory: a soldier type is also its helmet's thrown-object
// template) build it like the stage's own. The stage's records come first,
// so its single resources (settings, sounds, sky) stay its own. A CRC the
// stage already has isn't imported (the stage's own wins) unless the import
// gives the copy an alias, a CRC of its own. The record's files join the
// borrow set.
//
// Composed soldier types (milestone I4): soldier-types.json (the platform's
// NativeSoldierTypes) defines named types, each a base soldier record with
// parts from other stages: body, uniform, face, face texture, headgear. An
// import of a type builds a new record from the base (CRC = the name's
// crc32) with the parts' names, and notes each part's stage.
//
// Texture packs (milestone I3): pack texture names aren't one namespace (BT01
// has six versions on the disc), so an imported soldier binds with its donor
// stage's .tpk (PartsFor), on its own copies of its body and face .dmf
// (LoadFromStage): BindTextures writes the textures into the mesh, which the
// stage's own soldiers may share. Skeletons, hit boxes and .msh helmets
// (their textures are inside) stay shared.
//
// FRONTLINE_IMPORT_TRACE=1 prints each import, record, allowed file and
// borrowed file.
#ifndef _GAME_WORLD_IMPORTS_IMPORTS_H_
#define _GAME_WORLD_IMPORTS_IMPORTS_H_

#include "types.h"
#include "frontline/overlay.h"

struct LevelFileContentsStruct_;

namespace frontline {
namespace imports {

enum {
    // Borrowed files a boot can hold. The file repository (LevelFile.cpp)
    // reserves room for this many more than the stage's archive holds: its
    // hash map never grows.
    kMaxFiles = 256,
};

// Gameloop_Init, before TLT_Init: reads the stage's imports (none in
// multiplayer) and forgets any earlier state.
void LevelStart(int mission, int stage, bool multiplayer);

// For game features (roles, loadouts): adds an import, after LevelStart and
// before TLT_Init (a feature's own level-start hook in Gameloop_Init).
void AddImport(const NativeImport& import);

// Like AddImport, for a gun of the player's the stage has, but without its textures in
// the stage's pack (2_3's P38 and Panzerschreck): PartsFor has it drawn with
// <mission>_<stage>'s model and pack. All else about it stays the stage's own.
void DrawGunAs(u32 crc, int mission, int stage);

// TLT_Init, right after the stage's levelfile.lfc loads: a new resource array
// holding the stage's `hostCount` resources and then the imported records
// (*count set), or `host` itself if nothing is imported.
LevelFileContentsStruct_* MergeRecords(LevelFileContentsStruct_* host, int hostCount, int* count);

// How many imported records of levelfile.lfc type `type` there are (player
// guns, 0x13, take anim object slots: Gameloop_Init adds room).
int ImportedCount(int type);

// Whether `res` is an imported record, and its donor stage.
bool ImportedFrom(const LevelFileContentsStruct_* res, int* mission, int* stage);

// CWeaponFactory::Init, for each weapon type before its icon and model load:
// if the type (or its CRC) is imported, they may be borrowed.
void AllowWeaponFiles(int type, u32 crc, const char* model, const char* icon);

// PlayReloadSound: the donor bank (as GunRoute) the reload of `owner`'s gun
// goes to (a player's gun object, or a soldier's current gun); -1 for none.
int ReloadRoute(class CAnimObject* owner);

// TLT_LoadFileFromLevelBigFile, after the stage's archive and the disc: the
// borrowed file (shared and never freed; *size set if size isn't NULL), or
// NULL if `path` isn't in the borrow set or no stage has it.
void* LoadBorrowed(const char* path, int* size);

// Stage <mission>_<stage>'s own copy of a file, read once a boot (later
// calls return the same buffer, *alreadyLoaded set): for files an imported
// record changes in place in a way that depends on its stage (a .dmf's
// textures bound to its stage's pack). NULL if that stage lacks it. `owner`: 0
// for everyone's copy, or a CRC whose copy is only its own.
void* LoadFromStage(const char* path, int mission, int stage, int* size, bool* alreadyLoaded, u32 owner = 0);

// Where a part of an imported soldier comes from: its stage, and that stage's
// pack (loaded once a boot), or NULL for the stage being loaded's own pack
// (the part is the stage's own, or its stage shares the pack's file).
struct PartSource {
    int mission, stage;
    class CTexturePack* pack;
};
struct RecordParts {
    PartSource body;         // the body .dmf, bound with its stage's pack
    PartSource uniform;      // the "mohf_body" texture
    PartSource face;         // the face .dmf
    PartSource faceTexture;  // the face's texture
};

// CAnimObjectFactory: an imported record's parts (all its donor's; a composed
// type's from their own stages), or false for the stage's own records (but
// DrawGunAs's guns).
bool PartsFor(const LevelFileContentsStruct_* res, RecordParts* parts);

// TLT_CloseFile: whether `data` is a borrowed file, which isn't freed.
bool OwnsFile(const void* data);

// LoadLevelSoundModules, after the stage's banks: its speech banks
// (Load<n>.abk), and the donor stages' gun, voice and speech banks the imports
// need (milestone I5, Sounds.cpp).
void LoadSoundBanks();

// The donor bank (for SNDAEMS_NativeRoute) a weapon's fire goes to: its
// import's "from" stage's GunBnk; -1 for the stage's own.
int GunRoute(int weaponType, u32 crc);

// The donor bank an imported or composed soldier type's voice goes to; -1
// for the stage's own.
int VoiceRoute(u32 kindCrc);

// The donor bank a speech line of stage <mission>_<stage>'s bank `bank` (0:
// ScrBnk, n: Load<n>.abk) goes to, if a NATIVE_IMPORT_SPEECH import loaded
// it: >= 0; kSpeechHostBank for a line of the stage's own ScrBnk (no route);
// kSpeechMissing if it isn't loaded.
enum { kSpeechHostBank = -1, kSpeechMissing = -2 };
int SpeechRoute(int mission, int stage, int bank);

// The stage's own speech banks: how many (Load1 on), and Load<n>'s SpeechRoute.
int NumLoadBanks();
int LoadBankRoute(int n);
// Stops what they're playing.
void SilenceLoadBanks();

// Loads that bank now, mid-level (the editor's auditions), if it isn't
// already: SpeechRoute's answer afterwards. Reads the disc on the game thread.
int LoadSpeechBankNow(int mission, int stage, int bank);

// Sends the next AEMS event begun to donor bank `donor` (GunRoute's,
// VoiceRoute's or SpeechRoute's; -1 for the stage's own banks).
void RouteNextSound(int donor);

// Whether FRONTLINE_IMPORT_TRACE is on.
bool Tracing();

}  // namespace imports
}  // namespace frontline

#endif
