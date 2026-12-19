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
//       "worldTint": [0.3, 0.35, 0.5], "skyTint": [...], "volumeTint": [...]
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
// vertex colors, "skyTint" the sky box, "volumeTint" the light volumes'
// lights (characters and props indoors).
//
// Variants: <mission>_<stage>.<variant>.json (e.g. 6_2.night.json) is a whole
// overlay of its own, used instead of the plain file when the Time of day
// setting asks for that variant and the stage has one.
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
    Lighting() { game.volumeTint[0] = game.volumeTint[1] = game.volumeTint[2] = 1.0f; }
    bool operator==(const Lighting& o) const;
};

// The variant the Time of day setting asks for ("" for the plain files, or
// "night").
std::string Variant();

// The stage's file to read, or "" if there's none: the variant's if the
// stage has one, else the plain file.
std::string ReadPath(int mission, int stage);
// Where the editor saves the stage's file (the variant's, with one asked
// for), or "" if this build can't.
std::string WritePath(int mission, int stage);

// Another content file kept with the overlays (e.g. "grade.json"): where to
// read it from (the first folder that has it), or "", and where the editor
// saves it, or "" if this build can't.
std::string ContentReadPath(const std::string& name);
std::string ContentWritePath(const std::string& name);

struct File {
    std::vector<Edit> edits;  // the edits to records, then the clones, in order
    int maxActiveSoldiers = 0;
    Lighting lighting;
};

bool Read(const std::string& path, File& file, std::string& error);
bool Write(const std::string& path, int mission, int stage, const File& file, std::string& error);

}  // namespace frontline::overlay
