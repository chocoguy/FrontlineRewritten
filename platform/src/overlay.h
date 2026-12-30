// Level overlay files (frontline/overlay.h): reading, for the game's loader and
// the editor, and writing, for the editor. Platform-internal.
//
// content/levels/<mission>_<stage>.json:
//   {
//     "format": "frontline-level-overlay", "version": 1, "stage": "6_1",
//     "edits": [
//       { "record": 12, "class": "3A5E75AD", "at": [219.29, -162.68, -41.88],
//         "position": [x, y, z], "orientation": [w, x, y, z],   // a move (both)
//         "delete": true,                                       // or not
//         "set": [ { "offset": "0x73", "width": 1, "value": 2, "field": "skill" } ],
//         "note": "anything" },
//       { "clone": 12, "class": "3A5E75AD", "at": [...],         // a copy of record 12
//         "position": [x, y, z], "orientation": [w, x, y, z], "set": [...] },
//       { "record": 40, ..., "light": { "color": [255, 200, 150], "intensity": 1.0 } }
//     ],
//     "level": {
//       "maxActiveSoldiers": 60,
//       "fog": { "color": [r, g, b], "start": 20, "end": 120 },
//       "clearColor": [r, g, b],
//       "ambient": { "color": [r, g, b], "intensity": 0.4 },
//       "lights": [ { "dir": [x, y, z], "color": [r, g, b], "intensity": 0.5 }, null, null ],
//       "worldTint": [0.3, 0.35, 0.5], "skyTint": [...], "volumeTint": [...],
//       "worldLift": 0.5, "stamp": "2100 hrs August 17, 1944"
//     },
//     "imports": {
//       "weapons": [ { "type": 22, "from": "4_2", "name": "ENEMYSTG44" },
//                    { "type": 24, "from": "2_3", "player": true, "name": "STG-44" } ],
//       "soldiers": [ { "from": "1_2", "crc": "FA80585F", "alias": "officer_1_2", "name": "..." } ],
//       "props": [ { "from": "2_2", "crc": "D4F81A06" } ],
//       "types": [ "kriegsmarine_officer" ]
//     }
//   }
// "at" is the record's position on the disc: with "record" (or "clone") and
// "class" it says which object the edit was made for (or copies). A clone is
// a new placed object: the source record copied (before the source's own
// edits), placed at its position, with its sets; "delete" leaves it out.
// "light" (animated lights only) gives the light one steady color (0..255)
// and intensity. "level" holds the stage's settings: "maxActiveSoldiers", how
// many soldiers may be alive at once (0 or absent: the level's own), and its
// lighting (day/night). Each lighting part replaces the level's own setting
// only if present: the fog (color 0..255, start and end distances), the
// screen's clear color, the ambient and up to three directional lights that
// light characters and props outdoors ("lights": null keeps one), and tints
// (times each color channel, 1 = unchanged): "worldTint" the level's baked
// vertex colors, "skyTint" the disc's sky box (the GPU's has a sky.json entry
// of its own), "volumeTint" the light volumes' lights (characters and props
// indoors). "worldLift" (0 to 1) evens the baked colors out before their tint:
// the dark ones come up more than the bright, and lose their color, so the pools
// under a night's lamps don't show by day. "stamp" is the date the stage opens with.
//
// "imports" lists what the stage borrows from other stages (frontline/overlay.h,
// NativeLevelImports; tools/assets.py shows what each would pull in). A
// weapon is named by its "type" (its index in weapbul_*.dat, as tools/assets.py
// catalog enemy-guns lists them) or its "crc"; "from" is the donor stage
// (its gun bank: the gun's fire and reloads sound as there), "name" a note
// for people. "player": true also brings the player's first-person version
// (its levelfile.lfc record, model and pack from "from", which is then
// needed); the player still has to be given it. A soldier type or prop
// is its record's "crc" in stage "from" (both needed); a stage that has the
// CRC already keeps its own unless "alias" names the copy (its CRC is the
// name's crc32, as tools/assets.py crc prints; put that CRC in a soldier's
// kind to use it). "types" names composed soldier types from
// soldier-types.json (below); a type's CRC is its name's crc32. The editor's
// Imports window edits the block. FRONTLINE_IMPORTS=<file>
// replaces every stage's block with that file's "imports" block (for tests).
//
// "ranks" sets enemy ranks by hand (frontline/ranks.h; the rules are in
// ranks.json, tools/ranks.py shows what they give):
//   "ranks": { "branches": ["ss", "army"],
//              "records": [ { "record": 12 (or "clone": 0), "class": "3A5E75AD",
//                             "at": [...], "rank": "officer", "note": "..." } ] }
// "branches" replaces the stage's own (army, ss, air, navy); a record's rank is
// contractor, grunt, guard, nco or officer. A clone is named by its ordinal
// among the file's clones (counting deleted ones), "at" being its source's.
//
// "speech" gives soldiers their own lines (the speech director, frontline/speech.h;
// line ids are content/speech/lines.json's):
//   "speech": { "records": [ { "record": 12 (or "clone": 0), "class": "3A5E75AD",
//                              "at": [...], "lines": ["3_1:0:24", ...], "only": false,
//                              "voice": 3, "note": "..." } ] }
// Soldiers are named as in "ranks". His lines are his alone in the stage (no one
// else says them); he says them when their category's moment comes (a line of a
// category with no moment, such as story, as a calm mutter), whatever the
// stage's fit tags. "only": he says no other lines (shouts still). "voice": his
// shouts come from the stage's Load<voice>.abk voice set.
//
// "insignia" gives soldiers patches and rank insignia by hand, on top of what
// stickers.json's rules give them (stickers_file.h, whose sets it names):
//   "insignia": { "records": [ { "record": 12 (or "clone": 0), "class": "3A5E75AD",
//                                "at": [...], "wear": ["us-sergeant"], "note": "..." } ] }
// Soldiers are named as in "ranks".
//
// Variants: <mission>_<stage>.night.json or .day.json is the stage at the other
// time of day than the disc has it at, and only that: its "level" lighting and
// stamp stand in for the plain file's when that time is asked for, and all else
// is the plain file's still. That the file is there is also what has the menus
// offer it (NativeOtherTime). Its sky, grade and water are "<stage>.night" or
// "<stage>.day" in those files.
//
// soldier-types.json, kept with the overlays, defines composed soldier types
// (NativeSoldierTypes) any stage can import by name:
//   { "format": "frontline-soldier-types", "version": 1,
//     "types": [ { "name": "kriegsmarine_officer", "base": "1_2:FA80585F",
//                  "body": "1_2:BM16.dmf", "uniform": "1_2:BT10",
//                  "face": "1_3:UHM1_3.dmf", "faceTexture": "1_3:HT00",
//                  "headgear": "2_3:GM04GT10_SideCapGermanKrieg.msh" (or "none"),
//                  "headgearOffset": [x, y, z], "voice": "1_2", "note": "..." } ] }
// "base" (a soldier record, <stage>:<CRC>) gives everything a part doesn't
// replace: the skeleton, hit boxes, helmet settings. A part is
// "<stage>:<file or pack texture>"; the body mesh binds with its stage's pack.
// tools/assets.py check validates the file.
//
// Where they're read from, the first that has the stage's file:
//   FRONTLINE_OVERLAYS=<folder>; the source tree's content/levels (builds
//   with the editor); the app's Resources/levels.
// The editor saves to FRONTLINE_OVERLAYS, else the source tree's.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "frontline/overlay.h"

namespace frontline::overlay {

struct Set {
    int offset = 0;
    int width = 1;
    uint32_t value = 0;
    std::string field;  // a name for people; ignored by the game
};

struct Edit {
    int record = -1;    // the record edited, or the clone's source
    bool clone = false; // a new object copied from `record`
    uint32_t classCRC = 0;
    float at[3] = {0, 0, 0};
    bool move = false;
    float position[3] = {0, 0, 0};
    float orientation[4] = {1, 0, 0, 0};
    bool erase = false;  // "delete"
    std::vector<Set> sets;
    bool light = false;  // "light": an animated light's steady color
    int lightColor[3] = {255, 255, 255};
    float lightIntensity = 1.0f;
    std::string note;
};

// The stage's lighting: the game's part (NATIVE_LEVEL_* flags), plus the
// renderer's tints.
enum : int {
    kLevelWorldTint = 1 << 16,
    kLevelSkyTint = 1 << 17,
};
struct Lighting {
    NativeLevelLighting game = {};  // flags: NATIVE_LEVEL_* and kLevel*
    float worldTint[3] = {1, 1, 1};
    float skyTint[3] = {1, 1, 1};
    float worldLift = 0;
    Lighting() { game.volumeTint[0] = game.volumeTint[1] = game.volumeTint[2] = 1.0f; }
    bool operator==(const Lighting& o) const;
};

// The variant the time of day asks for: "" for the plain files, "night" or "day".
std::string Variant();

// The stage's file to read, or "" if there's none.
std::string ReadPath(int mission, int stage);
// Where the editor saves it, or "" if this build can't.
std::string WritePath(int mission, int stage);
// The same for its file for a variant.
std::string VariantReadPath(int mission, int stage, const std::string& variant);
std::string VariantWritePath(int mission, int stage, const std::string& variant);

// Another content file kept with the overlays (e.g. "grade.json"): where to
// read it from (the first folder that has it), or "", and where the editor
// saves it, or "" if this build can't.
std::string ContentReadPath(const std::string& name);
std::string ContentWritePath(const std::string& name);

// One entry of the "imports" block.
struct Import {
    int kind = 0;  // NATIVE_IMPORT_*
    int fromMission = 0, fromStage = 0;
    int weaponType = -1;
    uint32_t crc = 0;
    uint32_t alias = 0;
    bool player = false;
    std::string name;       // "name" (a note); a composed type's name for NATIVE_IMPORT_TYPE
    std::string aliasName;  // "alias" (alias is its crc32)
    bool operator==(const Import& o) const;
};

// One entry of the "ranks" block.
struct RankEntry {
    int record = -1;  // the record, or the clone's ordinal
    bool clone = false;
    uint32_t classCRC = 0;
    float at[3] = {0, 0, 0};
    std::string rank;  // contractor, grunt, guard, nco, officer
    std::string note;
};

// One entry of the "speech" block.
struct SpeechEntry {
    int record = -1;  // the record, or the clone's ordinal
    bool clone = false;
    uint32_t classCRC = 0;
    float at[3] = {0, 0, 0};
    std::vector<std::string> lines;  // line ids
    bool only = false;
    int voice = 0;  // a Load bank of the stage, 0 the director's choice
    std::string note;
    bool operator==(const SpeechEntry& o) const;
};

// One entry of the "insignia" block.
struct InsigniaEntry {
    int record = -1;  // the record, or the clone's ordinal
    bool clone = false;
    uint32_t classCRC = 0;
    float at[3] = {0, 0, 0};
    std::vector<std::string> wear;  // stickers.json's sets
    std::string note;
    bool operator==(const InsigniaEntry& o) const;
};

struct File {
    std::vector<Edit> edits;  // the edits to records, then the clones, in order
    int maxActiveSoldiers = 0;
    Lighting lighting;
    std::string stamp;
    std::vector<Import> imports;  // weapons, soldiers, props, types: in the order read
    std::vector<RankEntry> ranks;           // "ranks" "records"
    std::vector<std::string> rankBranches;  // "ranks" "branches" (empty: the stage's own)
    std::vector<SpeechEntry> speech;        // "speech" "records"
    std::vector<InsigniaEntry> insignia;    // "insignia" "records"
};

bool Read(const std::string& path, File& file, std::string& error);
bool Write(const std::string& path, int mission, int stage, const File& file, std::string& error);

// soldier-types.json as text, for the editor: each part as the file has it
// ("<stage>:<name>", "" to keep the base's; headgear also "none").
struct SoldierTypeText {
    std::string name, base, body, uniform, face, faceTexture, headgear, voice, note;
    bool hasHeadgearOffset = false;
    float headgearOffset[3] = {0, 0, 0};
    bool operator==(const SoldierTypeText& o) const;
};
bool ReadSoldierTypesText(const std::string& path, std::vector<SoldierTypeText>& types, std::string& error);
bool WriteSoldierTypesText(const std::string& path, const std::vector<SoldierTypeText>& types, std::string& error);
// Whether the game would take the type (the file's rules; not whether its
// parts exist on the disc), with the reason if not.
bool CheckSoldierType(const SoldierTypeText& type, std::string& error);

}  // namespace frontline::overlay
