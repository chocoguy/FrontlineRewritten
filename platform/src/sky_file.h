// The skies the GPU draws (ROADMAP GR9): content/levels/sky.json, kept with the
// level overlays (overlay.h says where they're read from and saved to).
// Platform-internal; what draws them is render/sky.h, which says what each
// field is.
//
//   {
//     "format": "frontline-sky", "version": 1,
//     "default": { "cover": 0.5, ... },
//     "stages": {
//       "3_2": { "sun": [-0.49, 0.3, 0.82], "cover": 0.47, ... },
//       "1_2": "1_1",           // the same sky as another stage's
//       "6_1": "original",      // the disc's
//       "3_2.night": { ... }    // used when the stage is played by night (.day: by day)
//     }
//   }
//
// A stage is named by its disc folder (6_1 is DATA/6/6_1). At another time of day than
// the disc's, "<stage>.night" or ".day" is looked for first, then "<stage>". Fields left
// out of an entry are the default's. A stage without an entry keeps the disc's. A
// ".night" or ".day" is drawn with the Sky setting on Original too: the disc has none.
#pragma once

#include <map>
#include <string>

#include "render/sky.h"

namespace frontline::sky {

// A field of render::Sky, as the file names it.
struct Field {
    const char* name;
    int count;  // 1, 2, or 3 for a color or a direction
    float* (*at)(render::Sky&);
};
constexpr int kNumFields = 23;
extern const Field kFields[kNumFields];

struct Entry {
    std::string same;     // another stage's name, or "original"; else empty
    unsigned fields = 0;  // which of kFields it sets, a bit each
    render::Sky values;
};

struct File {
    render::Sky fallback;  // "default"
    std::map<std::string, Entry> stages;
};

// The file, or an empty one if there's none; false with `error` if there is one
// and it can't be read.
bool Read(File& file, std::string& error);
// Saves it where the editor saves (false with `error` if it can't).
bool Write(const File& file, std::string& error);

// The entry stage `key` ("6_1", or "6_1.night") gets its sky from, and `*from`
// its name: its own, its day's, or the one either names. Null for the disc's.
Entry* EntryFor(File& file, const std::string& key, std::string* from);

// An entry's sky, with the default's for what it leaves out.
render::Sky SkyOf(const File& file, const Entry& entry);
// The stage's sky from `file`; false for the disc's.
bool Resolve(const File& file, int mission, int stage, render::Sky* out);

// As a stage loads (overlay.mm NativeLevelLightingFor): has its sky drawn.
void ApplyForStage(int mission, int stage);

}  // namespace frontline::sky
