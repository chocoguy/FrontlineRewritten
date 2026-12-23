// Rewritten: how loud each stage is, from content/levels/sound.json, kept with
// the level overlays (overlay.h says where they're read from).
//
//   {
//     "format": "frontline-sound", "version": 1,
//     "default": { "all": 0, "guns": 3, "blasts": 3, "squeeze": 2, "reach": 1 },
//     "stages": { "6_1": { "all": 6 } }   // the default, with these changed
//   }
//
// In dB, but for reach (frontline/sound.h NativeLoudness has what each does). A
// stage is named by its disc folder: 6_1 and 6_2 are D-Day. It's read as a stage
// loads, so a restart hears a change. No file: all as the disc has it.
// - FRONTLINE_LOUDNESS=<all>,<guns>,<blasts>,<squeeze>,<reach> instead of it.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "frontline/sound.h"
#include "overlay.h"

namespace {

enum { kAll, kGuns, kBlasts, kSqueeze, kReach, kValues };

struct {
    NSString* name;
    double least, most;
} const kFields[kValues] = {
    {@"all", -20, 20}, {@"guns", -20, 20}, {@"blasts", -20, 20}, {@"squeeze", 0, 12}, {@"reach", 0.25, 4},
};

// An object's values over those there are.
void Read(id object, double* values, const char* where) {
    if (object == nil) {
        return;
    }
    if (![object isKindOfClass:NSDictionary.class]) {
        std::fprintf(stderr, "frontline: sound.json: %s isn't an object\n", where);
        return;
    }
    for (int i = 0; i < kValues; i++) {
        id value = ((NSDictionary*)object)[kFields[i].name];
        if ([value isKindOfClass:NSNumber.class]) {
            values[i] = std::clamp([(NSNumber*)value doubleValue], kFields[i].least, kFields[i].most);
        } else if (value != nil) {
            std::fprintf(stderr, "frontline: sound.json: %s: \"%s\" isn't a number\n", where, kFields[i].name.UTF8String);
        }
    }
}

float Gain(double db) { return (float)std::pow(10.0, db / 20.0); }

}  // namespace

extern "C" void NativeLoudnessFor(int mission, int stage, NativeLoudness* out) {
    double v[kValues] = {0, 0, 0, 0, 1};
    const std::string key = std::to_string(mission) + "_" + std::to_string(stage);
    if (const char* env = std::getenv("FRONTLINE_LOUDNESS")) {
        std::sscanf(env, "%lf,%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3], &v[4]);
        for (int i = 0; i < kValues; i++) {
            v[i] = std::clamp(v[i], kFields[i].least, kFields[i].most);
        }
    } else if (const std::string path = frontline::overlay::ContentReadPath("sound.json"); !path.empty()) {
        @autoreleasepool {
            NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
            NSError* error = nil;
            id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&error] : nil;
            if ([root isKindOfClass:NSDictionary.class]) {
                Read(root[@"default"], v, "\"default\"");
                id stages = root[@"stages"];
                if ([stages isKindOfClass:NSDictionary.class]) {
                    Read(((NSDictionary*)stages)[@(key.c_str())], v, key.c_str());
                }
            } else {
                std::fprintf(stderr, "frontline: %s: %s\n", path.c_str(),
                             error != nil ? error.localizedDescription.UTF8String : "not a JSON object");
            }
        }
    }
    *out = {Gain(v[kAll]), Gain(v[kGuns]), Gain(v[kBlasts]), Gain(v[kSqueeze]), (float)v[kReach]};
    std::fprintf(stderr, "frontline: loudness %s: all %+.1f dB, guns %+.1f, blasts %+.1f, squeeze %.1f, reach %.2f\n", key.c_str(),
                 v[kAll], v[kGuns], v[kBlasts], v[kSqueeze], v[kReach]);
}
