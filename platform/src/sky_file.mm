// The skies' file: see sky_file.h.

#include "sky_file.h"

#import <Foundation/Foundation.h>

#include <cstdio>

#include "grade.h"
#include "overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::sky {

namespace {

constexpr const char* kFileName = "sky.json";

struct Field {
    NSString* name;
    int count;  // 1, 2, or 3 for a color or a direction
    float* (*at)(render::Sky&);
};

const Field kFields[] = {
    {@"sun", 3, [](render::Sky& s) { return s.sun; }},
    {@"sunColor", 3, [](render::Sky& s) { return s.sunColor; }},
    {@"glow", 1, [](render::Sky& s) { return &s.glow; }},
    {@"disk", 1, [](render::Sky& s) { return &s.disk; }},
    {@"moon", 1, [](render::Sky& s) { return &s.moon; }},
    {@"zenith", 3, [](render::Sky& s) { return s.zenith; }},
    {@"horizon", 3, [](render::Sky& s) { return s.horizon; }},
    {@"ambientTop", 3, [](render::Sky& s) { return s.ambientTop; }},
    {@"ambientBottom", 3, [](render::Sky& s) { return s.ambientBottom; }},
    {@"cover", 1, [](render::Sky& s) { return &s.cover; }},
    {@"density", 1, [](render::Sky& s) { return &s.density; }},
    {@"wear", 1, [](render::Sky& s) { return &s.wear; }},
    {@"base", 1, [](render::Sky& s) { return &s.base; }},
    {@"top", 1, [](render::Sky& s) { return &s.top; }},
    {@"scale", 1, [](render::Sky& s) { return &s.scale; }},
    {@"haze", 1, [](render::Sky& s) { return &s.haze; }},
    {@"highCloud", 1, [](render::Sky& s) { return &s.highCloud; }},
    {@"stars", 1, [](render::Sky& s) { return &s.stars; }},
    {@"exposure", 1, [](render::Sky& s) { return &s.exposure; }},
    {@"blend", 2, [](render::Sky& s) { return s.blend; }},
    {@"seed", 1, [](render::Sky& s) { return &s.seed; }},
};
static_assert(sizeof(kFields) / sizeof(kFields[0]) <= 32);

bool ReadFields(NSDictionary* d, Entry& entry, const std::string& where, std::string& error) {
    for (NSString* name in d) {
        unsigned bit = 1;
        const Field* field = nullptr;
        for (const Field& f : kFields) {
            if ([f.name isEqualToString:name]) {
                field = &f;
                break;
            }
            bit <<= 1;
        }
        id value = d[name];
        NSArray* numbers = [value isKindOfClass:NSArray.class] ? value : value != nil ? @[ value ] : @[];
        bool good = field != nullptr && (int)numbers.count == field->count;
        for (id n in numbers) {
            good = good && [n isKindOfClass:NSNumber.class];
        }
        if (!good) {
            error = where + ": bad \"" + name.UTF8String + "\"";
            return false;
        }
        for (int i = 0; i < field->count; i++) {
            field->at(entry.values)[i] = [(NSNumber*)numbers[(NSUInteger)i] floatValue];
        }
        entry.fields |= bit;
    }
    return true;
}

}  // namespace

bool Read(File& file, std::string& error) {
    file = File();
    const std::string path = overlay::ContentReadPath(kFileName);
    if (path.empty()) {
        return true;
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        NSError* jsonError = nil;
        id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&jsonError] : nil;
        if (![root isKindOfClass:NSDictionary.class]) {
            error = path + ": " + (jsonError != nil ? jsonError.localizedDescription.UTF8String : "not a JSON object");
            return false;
        }
        if (id fallback = root[@"default"]) {
            Entry e;
            if (![fallback isKindOfClass:NSDictionary.class] || !ReadFields(fallback, e, "\"default\"", error)) {
                error = error.empty() ? "\"default\" isn't an object" : error;
                return false;
            }
            file.fallback = e.values;
        }
        id stages = root[@"stages"];
        if (stages != nil && ![stages isKindOfClass:NSDictionary.class]) {
            error = "\"stages\" isn't an object";
            return false;
        }
        for (NSString* key in (NSDictionary*)stages) {
            id value = ((NSDictionary*)stages)[key];
            const std::string where = std::string("stage ") + key.UTF8String;
            Entry e;
            if ([value isKindOfClass:NSString.class]) {
                e.same = [(NSString*)value UTF8String];
            } else if (![value isKindOfClass:NSDictionary.class]) {
                error = where + ": not a stage's name, \"original\" or an object";
                return false;
            } else if (!ReadFields(value, e, where, error)) {
                return false;
            }
            file.stages[key.UTF8String] = e;
        }
    }
    return true;
}

bool Resolve(const File& file, int mission, int stage, render::Sky* out) {
    auto found = file.stages.find(grade::StageKey(mission, stage));
    if (found == file.stages.end()) {
        found = file.stages.find(std::to_string(mission) + "_" + std::to_string(stage));
    }
    if (found != file.stages.end() && !found->second.same.empty()) {
        found = file.stages.find(found->second.same);  // ("original" is no stage)
    }
    if (found == file.stages.end() || !found->second.same.empty()) {
        return false;
    }
    *out = file.fallback;
    render::Sky values = found->second.values;
    unsigned bit = 1;
    for (const Field& f : kFields) {
        for (int i = 0; (found->second.fields & bit) != 0 && i < f.count; i++) {
            f.at(*out)[i] = f.at(values)[i];
        }
        bit <<= 1;
    }
    return true;
}

void ApplyForStage(int mission, int stage) {
    const std::string key = grade::StageKey(mission, stage);
    render::Sky sky;
    bool drawn = false;
    if (RealisticSky()) {
        File file;
        std::string error;
        if (!Read(file, error)) {
            std::fprintf(stderr, "frontline: sky: %s\n", error.c_str());
        } else {
            drawn = Resolve(file, mission, stage, &sky);
        }
    }
    std::fprintf(stderr, "frontline: sky %s: %s\n", key.c_str(), drawn ? "drawn by the GPU" : "original");
    render::SetSky(drawn ? &sky : nullptr, key.c_str());
}

}  // namespace frontline::sky
