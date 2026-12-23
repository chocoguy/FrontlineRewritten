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
//       "3_1.night": { ... }    // used when Time of day is Night
//     }
//   }
//
// A stage is named by its disc folder (6_1 is DATA/6/6_1). With Time of day
// set to Night, "<stage>.night" is looked for first, then "<stage>". Fields left
// out of an entry are the default's. A stage without an entry keeps the disc's.
#pragma once

#include <map>
#include <string>

#include "render/sky.h"

namespace frontline::sky {

struct Entry {
    std::string same;     // another stage's name, or "original"; else empty
    unsigned fields = 0;  // which of the fields it sets, a bit each
    render::Sky values;
};

struct File {
    render::Sky fallback;  // "default"
    std::map<std::string, Entry> stages;
};

// The file, or an empty one if there's none; false with `error` if there is one
// and it can't be read.
bool Read(File& file, std::string& error);

// The stage's sky from `file`; false for the disc's.
bool Resolve(const File& file, int mission, int stage, render::Sky* out);

// As a stage loads (overlay.mm NativeLevelLightingFor): has its sky drawn.
void ApplyForStage(int mission, int stage);

}  // namespace frontline::sky
