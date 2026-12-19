// Rewritten's color palette file (ROADMAP GR7): content/levels/grade.json,
// kept with the level overlays (overlay.h says where they're read from and
// saved to). Platform-internal; the renderer's side is gx/gx_grade.h.
//
//   {
//     "format": "frontline-grade", "version": 1,
//     "default": { "temperature": 0.04, "tint": 0, "exposure": 1.04, "contrast": 1.06,
//                  "saturation": 1.18, "vibrance": 0.3,
//                  "shadows": [0, 0, 0.01], "highlights": [0.01, 0.005, 0] },
//     "stages": {
//       "6_1": "original",              // D-Day keeps the original's picture
//       "2_2": { "temperature": 0.08 }, // the default, with these changed
//       "3_1.night": { ... }            // used when Time of day is Night
//     }
//   }
//
// A stage is named by its disc folder (6_1 is DATA/6/6_1). With Time of day
// set to Night, "<stage>.night" is looked for first, then "<stage>", then the
// default. Fields left out of a stage's entry are the default's; fields left
// out of the default change nothing (gx_grade.h Grade). No file, no grade.
#pragma once

#include <map>
#include <string>

#include "gx/gx_grade.h"

namespace frontline::grade {

// Which of Grade's fields an entry sets.
enum : unsigned {
    kTemperature = 1 << 0,
    kTint = 1 << 1,
    kExposure = 1 << 2,
    kContrast = 1 << 3,
    kSaturation = 1 << 4,
    kVibrance = 1 << 5,
    kShadows = 1 << 6,
    kHighlights = 1 << 7,
    kAllFields = (1 << 8) - 1,
};

struct Entry {
    bool original = false;  // "original": no grade
    unsigned fields = 0;    // the kField bits set in `values`
    gx::Grade values;
};

struct File {
    gx::Grade fallback;  // "default"
    std::map<std::string, Entry> stages;
};

// The file, or an empty one (no default, no stages) if there's none; false
// with `error` if there is one and it can't be read.
bool Read(File& file, std::string& error);
// Saves it where the editor saves (false with `error` if it can't).
bool Write(const File& file, std::string& error);

// The stage's key for the Time of day setting now ("6_1" or "6_1.night").
std::string StageKey(int mission, int stage);
// The stage's grade from `file`; false for none ("original").
bool Resolve(const File& file, int mission, int stage, gx::Grade* out);

// As a stage loads (overlay.mm NativeLevelLightingFor): the renderer's grade
// for it, from the file (Rewritten only; Classic gets none).
void ApplyForStage(int mission, int stage);

}  // namespace frontline::grade
