// The water the GPU draws (ROADMAP GR10): content/levels/water.json, kept with
// the level overlays (overlay.h says where they're read from and saved to).
// Platform-internal; what draws it is render/water.h, which says what each
// field is.
//
//   {
//     "format": "frontline-water", "version": 1,
//     "default": { "reach": 6, ... },
//     "stages": {
//       "6_1": {
//         "level": -22.7, "shallow": [0.2, 0.27, 0.29], ...
//         // Which of the disc's materials it is: the shared compartment's, or
//         // another's by its number.
//         "materials": ["opaque 167", "alpha 4"],
//         "hide": ["wavesurf", "wavefoam"],     // meshes to leave out
//         "calm": ["dday_higginsboat1"],        // boats, to keep dry
//         "area": [[-39, -142, 151, -107]]      // boxes where only those were
//         "also": [-20.1]                       // other heights some of it's at
//       },
//       "6_2": { "materials": ["13: opaque 0"], ... },
//       "1_2": "1_1",           // the same water as another stage's
//       "1_4": "original",      // the disc's
//       "6_1.night": { ... }    // used when the stage is played by night (.day: by day)
//     }
//   }
//
// Stages are named and found as in sky.json (sky_file.h). Fields left out of an
// entry are the default's; the lists are always the entry's own.
#pragma once

#include <map>
#include <string>

#include "render/water.h"

namespace frontline::water {

// A field of render::Water, as the file names it.
struct Field {
    const char* name;
    int count;  // 1, or 3 for a color
    float* (*at)(render::Water&);
};
constexpr int kNumFields = 21;
constexpr int kNumPlace = 4;  // the first ones: where the water is, not how it looks
extern const Field kFields[kNumFields];

struct Entry {
    std::string same;     // another stage's name, or "original"; else empty
    unsigned fields = 0;  // which of kFields it sets, a bit each
    render::Water values;
};

struct File {
    render::Water fallback;  // "default"
    std::map<std::string, Entry> stages;
};

// The file's text, both ways (water_format.mm). False with `error` if it's not right.
bool Parse(const std::string& text, File& file, std::string& error);
std::string Format(const File& file);
// A material as the file names it.
std::string MaterialName(render::WaterMaterial material);

// The file, or an empty one if there's none; false with `error` if there is one
// and it can't be read.
bool Read(File& file, std::string& error);
// Saves it where the editor saves (false with `error` if it can't).
bool Write(const File& file, std::string& error);

// The entry stage `key` ("6_1", or "6_1.night") gets its water from, and `*from`
// its name: its own, its day's, or the one either names. Null for the disc's.
Entry* EntryFor(File& file, const std::string& key, std::string* from);

// An entry's water, with the default's for what it leaves out.
render::Water WaterOf(const File& file, const Entry& entry);

// As a stage loads (overlay.mm NativeLevelLightingFor).
void ApplyForStage(int mission, int stage);

}  // namespace frontline::water
