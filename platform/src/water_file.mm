// The water's file: see water_file.h.

#include "water_file.h"

#import <Foundation/Foundation.h>

#include <cstdio>

#include "grade.h"
#include "overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::water {
namespace {

constexpr const char* kFileName = "water.json";

}  // namespace

bool Read(File& file, std::string& error) {
    file = File();
    const std::string path = overlay::ContentReadPath(kFileName);
    if (path.empty()) {
        return true;
    }
    std::string text;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data != nil) {
            text.assign(static_cast<const char*>(data.bytes), data.length);
        }
    }
    const bool good = Parse(text, file, error);
    error = good ? "" : path + ": " + error;
    return good;
}

bool Write(const File& file, std::string& error) {
    const std::string path = overlay::ContentWritePath(kFileName);
    if (path.empty()) {
        error = "this build can't save content";
        return false;
    }
    const std::string text = Format(file);
    @autoreleasepool {
        NSError* failure = nil;
        NSData* data = [NSData dataWithBytes:text.data() length:text.size()];
        if (![data writeToFile:@(path.c_str()) options:NSDataWritingAtomic error:&failure]) {
            error = failure != nil ? failure.localizedDescription.UTF8String : "can't write " + path;
            return false;
        }
    }
    return true;
}

void ApplyForStage(int mission, int stage) {
    const std::string key = grade::StageKey(mission, stage);
    render::Water water;
    bool drawn = false;
    if (RealisticWater()) {
        File file;
        std::string error, from;
        if (!Read(file, error)) {
            std::fprintf(stderr, "frontline: water: %s\n", error.c_str());
        } else if (const Entry* entry = EntryFor(file, key, &from)) {
            water = WaterOf(file, *entry);
            drawn = true;
        }
    }
    render::SetWater(drawn ? &water : nullptr, key.c_str());
}

}  // namespace frontline::water
