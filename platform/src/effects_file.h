// The effects the GPU draws (ROADMAP GR11): content/levels/effects.json, kept
// with the level overlays (overlay.h says where they're read from).
// Platform-internal; render/effect_looks.h says what each field is.
//
//   {
//     "format": "frontline-effects", "version": 1,
//     "effects": {
//       "GrenadeSmoke": { "look": "smoke", "size": 1.2, "tint": [0.4, 0.38, 0.35] },
//       "ExpMdFire_Smoke1": "GrenadeSmoke",   // the same as another's
//       ...
//     },
//     "flashes": {
//       "rifle": { "guns": [14, 15, 16], "core": 0.38, "tongues": 6, ... },
//       "other": { ... }                      // no "guns": every other gun's
//     }
//   }
//
// A flash's name is only for reading; its guns are weapon types (the player's
// are listed in game/weapons/RewrittenWeapons.cpp), and render/flashes.h says
// what each field is. Without one that fits, a gun has the disc's flash.
//
// An effect is named as on the disc. The looks: flash, fireball, flame, smoke,
// puff (a small one of a gun's), dirt, splash, chunks. One that isn't here keeps
// the disc's picture. They're the same in every stage, as the disc's are. Those
// standing in a level have no name: "picture c518390f14969a8f" is all that show
// that picture (its hash in build/textures/index.json).
#pragma once

#include <map>
#include <string>

#include "render/effect_looks.h"
#include "render/flashes.h"

namespace frontline::effects {

// A field of a render::EffectLook or FlashLook, as the file names it.
template <typename Look>
struct Field {
    const char* name;
    int count;  // 1, or 3 for a color
    float* (*at)(Look&);
};
constexpr int kNumFields = 13, kNumFlashFields = 14;
extern const Field<render::EffectLook> kFields[kNumFields];
extern const Field<render::FlashLook> kFlashFields[kNumFlashFields];
extern const char* const kKindNames[render::kNumEffectKinds];

struct Entry {
    std::string same;  // another effect's name; else empty
    render::EffectLook look;
};

struct File {
    std::map<std::string, Entry> effects;
    std::map<std::string, render::FlashLook> flashes;
};

// The file's text, both ways (effects_format.mm). False with `error` if it's not
// right: a name another entry gives must have an entry of its own look.
bool Parse(const std::string& text, File& file, std::string& error);
std::string Format(const File& file);

// The looks by the effects' ids, and the flashes'.
render::EffectLooks LooksOf(const File& file);
std::vector<render::FlashLook> FlashesOf(const File& file);

// The file, or an empty one if there's none; false with `error` if there is one
// and it can't be read.
bool Read(File& file, std::string& error);
// Saves it where the editor saves (false with `error` if it can't).
bool Write(const File& file, std::string& error);

// As a stage loads (overlay.mm NativeLevelLightingFor).
void Apply();

}  // namespace frontline::effects
