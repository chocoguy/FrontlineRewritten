// Rewritten's color palette file: see grade.h.

#include "grade.h"

#import <Foundation/Foundation.h>

#include <cstdio>

#include "overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "native/hooks.h"
#undef BOOL

namespace frontline::grade {

namespace {

constexpr const char* kFileName = "grade.json";

struct Field {
    NSString* name;
    unsigned bit;
    int count;  // 1, or 3 for a color
    float* (*at)(gx::Grade&);
};

const Field kFields[] = {
    {@"temperature", kTemperature, 1, [](gx::Grade& g) { return &g.temperature; }},
    {@"tint", kTint, 1, [](gx::Grade& g) { return &g.tint; }},
    {@"exposure", kExposure, 1, [](gx::Grade& g) { return &g.exposure; }},
    {@"contrast", kContrast, 1, [](gx::Grade& g) { return &g.contrast; }},
    {@"saturation", kSaturation, 1, [](gx::Grade& g) { return &g.saturation; }},
    {@"vibrance", kVibrance, 1, [](gx::Grade& g) { return &g.vibrance; }},
    {@"shadows", kShadows, 3, [](gx::Grade& g) { return g.shadows; }},
    {@"highlights", kHighlights, 3, [](gx::Grade& g) { return g.highlights; }},
};

// An object's fields into `entry`; false with `error` for a bad one.
bool ReadFields(NSDictionary* d, Entry& entry, const std::string& where, std::string& error) {
    for (const Field& f : kFields) {
        id value = d[f.name];
        if (value == nil) {
            continue;
        }
        float* out = f.at(entry.values);
        if (f.count == 1 && [value isKindOfClass:NSNumber.class]) {
            *out = [(NSNumber*)value floatValue];
        } else if (f.count == 3 && [value isKindOfClass:NSArray.class] && [(NSArray*)value count] == 3) {
            for (int i = 0; i < 3; i++) {
                id v = ((NSArray*)value)[i];
                if (![v isKindOfClass:NSNumber.class]) {
                    error = where + ": \"" + f.name.UTF8String + "\" needs 3 numbers";
                    return false;
                }
                out[i] = [(NSNumber*)v floatValue];
            }
        } else {
            error = where + ": bad \"" + f.name.UTF8String + "\"";
            return false;
        }
        entry.fields |= f.bit;
    }
    return true;
}

NSDictionary* FieldsObject(const gx::Grade& values, unsigned fields) {
    NSMutableDictionary* d = [NSMutableDictionary dictionary];
    gx::Grade g = values;
    for (const Field& f : kFields) {
        if (!(fields & f.bit)) {
            continue;
        }
        const float* v = f.at(g);
        if (f.count == 1) {
            d[f.name] = @(v[0]);
        } else {
            d[f.name] = @[ @(v[0]), @(v[1]), @(v[2]) ];
        }
    }
    return d;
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
            Entry e;
            if ([value isKindOfClass:NSString.class] && [(NSString*)value isEqualToString:@"original"]) {
                e.original = true;
            } else if (![value isKindOfClass:NSDictionary.class] ||
                       !ReadFields(value, e, std::string("stage ") + key.UTF8String, error)) {
                error = error.empty() ? std::string("stage ") + key.UTF8String + ": not \"original\" or an object"
                                      : error;
                return false;
            }
            file.stages[key.UTF8String] = e;
        }
    }
    return true;
}

bool Write(const File& file, std::string& error) {
    const std::string path = overlay::ContentWritePath(kFileName);
    if (path.empty()) {
        error = "this build can't save content";
        return false;
    }
    @autoreleasepool {
        NSMutableDictionary* stages = [NSMutableDictionary dictionary];
        for (const auto& [key, e] : file.stages) {
            stages[@(key.c_str())] = e.original ? @"original" : FieldsObject(e.values, e.fields);
        }
        NSDictionary* root = @{
            @"format" : @"frontline-grade",
            @"version" : @1,
            @"default" : FieldsObject(file.fallback, kAllFields),
            @"stages" : stages,
        };
        NSError* jsonError = nil;
        NSData* data = [NSJSONSerialization
            dataWithJSONObject:root
                       options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                         error:&jsonError];
        if (data == nil || ![data writeToFile:@(path.c_str()) options:NSDataWritingAtomic error:&jsonError]) {
            error = jsonError != nil ? jsonError.localizedDescription.UTF8String : "can't write " + path;
            return false;
        }
    }
    return true;
}

std::string StageKey(int mission, int stage) {
    std::string key = std::to_string(mission) + "_" + std::to_string(stage);
    const std::string variant = overlay::Variant();
    return variant.empty() ? key : key + "." + variant;
}

bool Resolve(const File& file, int mission, int stage, gx::Grade* out) {
    *out = file.fallback;
    const std::string plain = std::to_string(mission) + "_" + std::to_string(stage);
    const std::string key = StageKey(mission, stage);
    auto found = file.stages.find(key);
    if (found == file.stages.end()) {
        found = file.stages.find(plain);
    }
    if (found != file.stages.end()) {
        const Entry& e = found->second;
        if (e.original) {
            *out = gx::Grade();
            return false;
        }
        gx::Grade values = e.values;
        for (const Field& f : kFields) {
            if (e.fields & f.bit) {
                const float* from = f.at(values);
                float* to = f.at(*out);
                for (int i = 0; i < f.count; i++) {
                    to[i] = from[i];
                }
            }
        }
    }
    return !out->Identity();
}

void ApplyForStage(int mission, int stage) {
    if (NativeGameMode() != NATIVE_MODE_REWRITTEN) {
        gx::SetGrade(nullptr);
        return;
    }
    File file;
    std::string error;
    if (!Read(file, error)) {
        std::fprintf(stderr, "frontline: color grade: %s\n", error.c_str());
        gx::SetGrade(nullptr);
        return;
    }
    gx::Grade grade;
    const bool on = Resolve(file, mission, stage, &grade);
    gx::SetGrade(on ? &grade : nullptr);
    std::fprintf(stderr, "frontline: color grade %s: %s\n", StageKey(mission, stage).c_str(),
                 on ? "graded" : "original");
}

}  // namespace frontline::grade
