// The stickers' file (frontline/stickers.h): content/levels/stickers.json, kept
// with the level overlays (overlay.h says where they're read from). The pictures
// are content/stickers/<name>.png, beside that folder. Platform-internal.
//
//   {
//     "format": "frontline-stickers", "version": 1,
//     "images": { "101st-airborne": 0.062, ... },     // how wide each is, in meters
//     "places": {
//       // In a joint's space at rest: the middle of the picture, the way it
//       // faces, its up, and how far out from there the cloth may be.
//       // (The joint "prop" is a prop's own space: NativeStickersNamed's sets.)
//       "left-patch": { "joint": "uparm_L", "at": [0, -0.03, -0.09], "face": [-1, 0, 0],
//                       "up": [0, 0, 1], "depth": [0, 0.12],
//                       "stretch": 1.1,             // the picture is this much taller (left out: 1)
//                       "mirror": true,             // its left and right change places
//                       // The part of the body with this texture loses what's painted on it:
//                       // it gets this box of the texture (left, top, right, bottom), plain cloth.
//                       "panel": "US7_Left", "cloth": [0.3, 0.09, 0.45, 0.15],
//                       "bodies": { "BM41": { "at": [0, 0, -0.1] } } },   // its own, in part
//       ...
//     },
//     "sets": {                                        // what's worn together
//       "us-sergeant": [["us-sergeant", "chevrons-left"], ["us-sergeant", "chevrons-right"]],
//       ...
//     },
//     "rules": [
//       // A soldier wears the sets of every rule he fits. A key left out fits
//       // everyone. Of the rules with the same "group", only the first he fits counts.
//       { "uniforms": ["BT21"], "bodies": ["BM22"], "stages": ["1_1"], "ranks": ["nco"],
//         "group": "rank", "wear": ["101st"], "note": "..." },
//       ...
//     ]
//   }
//
// "stages" are those a look comes from, not where the soldier stands: one name is
// SS in one stage and Luftwaffe in another. Ranks are ranks.json's.
//
// A picture has kStickerMargin clear pixels on every side (tools/stickers/
// render.swift leaves them); its width in "images" is without them.
#pragma once

#include <string>
#include <vector>

#include "frontline/stickers.h"

namespace frontline::stickers {

constexpr int kStickerMargin = 32;

struct Image {
    std::string name;
    float width = 0.0f;
};

struct Spot {
    std::string joint;
    float at[3] = {0, 0, 0}, face[3] = {-1, 0, 0}, up[3] = {0, 0, 1}, depth[2] = {0, 0.12f};
    float stretch = 1.0f;
    bool mirror = false;
    std::string panel;
    float cloth[4] = {0, 0, 1, 1};
};
struct Place {
    std::string name;
    Spot spot;
    std::vector<std::pair<std::string, Spot>> bodies;  // whole, with what they leave out filled in
};

struct Set {
    std::string name;
    std::vector<NativeSticker> stickers;
};

struct Rule {
    std::vector<std::string> uniforms, bodies, stages;  // empty: any
    unsigned ranks = 0;                                 // a bit per NATIVE_RANK_*; 0: any, or none
    std::string group;
    std::vector<int> wear;  // sets
};

struct File {
    std::vector<Image> images;
    std::vector<Place> places;
    std::vector<Set> sets;
    std::vector<Rule> rules;
};

inline NativeSticker Sticker(int image, int place) { return (NativeSticker)(image << 8 | place); }
inline int ImageOf(NativeSticker s) { return s >> 8; }
inline int PlaceOf(NativeSticker s) { return s & 0xFF; }

// The file's text (stickers_format.mm). False with `error` if it's not right.
bool Parse(const std::string& text, File& file, std::string& error);

// The sets the rules give, as numbers in file.sets.
std::vector<int> RuleSets(const File& file, const NativeStickerWearer& wearer);
// Adds their stickers to `out`, up to `max` in all; how many there are then.
int Worn(const File& file, const NativeStickerWearer& wearer, NativeSticker* out, int max);
// Adds a set's (each sticker once).
int Wear(const File& file, int set, NativeSticker* out, int count, int max);
// A set by its name, or -1.
int SetNamed(const File& file, const std::string& name);
// The spot of a place on `body` ("BM22" or "BM22.dmf").
const Spot* SpotOn(const File& file, int place, const char* body);

// The file as it is on disk now, for the editor; true and empty if there's none
// (stickers.mm).
bool ReadFile(File& file, std::string& error);
// This level's file, and a picture's path (stickers.mm).
const File& Current();
std::string ImagePath(int image);

}  // namespace frontline::stickers
