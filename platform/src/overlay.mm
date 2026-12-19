// Level overlay files: see overlay.h for the format and where they live, and
// native/overlay.h for what the game does with them.

#include "overlay.h"

#import <Foundation/Foundation.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "grade.h"
#include "gx/gx_tint.h"
#include "native/limits.h"
#include "native/overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "native/hooks.h"
#undef BOOL

namespace {

bool Exists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

std::string FileName(int mission, int stage, const std::string& variant) {
    char name[64];
    if (variant.empty()) {
        std::snprintf(name, sizeof(name), "%d_%d.json", mission, stage);
    } else {
        std::snprintf(name, sizeof(name), "%d_%d.%s.json", mission, stage, variant.c_str());
    }
    return name;
}

// The folders overlays are looked for in, in order.
std::vector<std::string> Folders() {
    std::vector<std::string> folders;
    if (const char* env = std::getenv("FRONTLINE_OVERLAYS"); env != nullptr && *env != 0) {
        folders.push_back(env);
    }
#if defined(FRONTLINE_EDITOR) && defined(FRONTLINE_SOURCE_LEVELS)
    folders.push_back(FRONTLINE_SOURCE_LEVELS);
#endif
    @autoreleasepool {
        if (NSString* resources = NSBundle.mainBundle.resourcePath) {
            folders.push_back(std::string(resources.UTF8String) + "/levels");
        }
    }
    return folders;
}

bool Floats(id value, float* out, int n) {
    if (![value isKindOfClass:NSArray.class] || [(NSArray*)value count] != (NSUInteger)n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        id v = ((NSArray*)value)[i];
        if (![v isKindOfClass:NSNumber.class]) {
            return false;
        }
        out[i] = [(NSNumber*)v floatValue];
    }
    return true;
}

// A number, or a string holding one ("0x73" or "115").
bool Integer(id value, long long* out) {
    if ([value isKindOfClass:NSNumber.class]) {
        *out = [(NSNumber*)value longLongValue];
        return true;
    }
    if ([value isKindOfClass:NSString.class]) {
        const char* text = [(NSString*)value UTF8String];
        char* end = nullptr;
        *out = std::strtoll(text, &end, 0);
        return end != text && *end == 0;
    }
    return false;
}

NSArray* FloatArray(const float* v, int n) {
    NSMutableArray* a = [NSMutableArray arrayWithCapacity:n];
    for (int i = 0; i < n; i++) {
        [a addObject:@(v[i])];
    }
    return a;
}

NSArray* IntArray(const int* v, int n) {
    NSMutableArray* a = [NSMutableArray arrayWithCapacity:n];
    for (int i = 0; i < n; i++) {
        [a addObject:@(v[i])];
    }
    return a;
}

// [r, g, b] in 0..255.
bool Color(id value, int* out) {
    float f[3];
    if (!Floats(value, f, 3)) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        out[i] = f[i] < 0 ? 0 : f[i] > 255 ? 255 : (int)(f[i] + 0.5f);
    }
    return true;
}

bool Number(id value, float* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value floatValue];
    return true;
}

// The "level" block's lighting; false (with `error`) if a part is malformed.
bool ReadLighting(NSDictionary* level, frontline::overlay::Lighting& out, std::string& error) {
    NativeLevelLighting& g = out.game;
    if (id fog = level[@"fog"]) {
        if (![fog isKindOfClass:NSDictionary.class] || !Color(fog[@"color"], g.fogColor) ||
            !Number(fog[@"start"], &g.fogStart) || !Number(fog[@"end"], &g.fogEnd)) {
            error = "\"fog\" needs \"color\" [3], \"start\" and \"end\"";
            return false;
        }
        g.flags |= NATIVE_LEVEL_FOG;
    }
    if (id clear = level[@"clearColor"]) {
        if (!Color(clear, g.clearColor)) {
            error = "\"clearColor\" needs [3]";
            return false;
        }
        g.flags |= NATIVE_LEVEL_CLEAR;
    }
    if (id ambient = level[@"ambient"]) {
        if (![ambient isKindOfClass:NSDictionary.class] || !Color(ambient[@"color"], g.ambientColor) ||
            !Number(ambient[@"intensity"], &g.ambientIntensity)) {
            error = "\"ambient\" needs \"color\" [3] and \"intensity\"";
            return false;
        }
        g.flags |= NATIVE_LEVEL_AMBIENT;
    }
    if (id lights = level[@"lights"]) {
        if (![lights isKindOfClass:NSArray.class] || [(NSArray*)lights count] > 3) {
            error = "\"lights\" needs a list of up to 3";
            return false;
        }
        int i = 0;
        for (id light in (NSArray*)lights) {
            if ([light isKindOfClass:NSDictionary.class]) {
                if (!Floats(light[@"dir"], g.lightDir[i], 3) || !Color(light[@"color"], g.lightColor[i]) ||
                    !Number(light[@"intensity"], &g.lightIntensity[i])) {
                    error = "light " + std::to_string(i + 1) + " needs \"dir\" [3], \"color\" [3], \"intensity\"";
                    return false;
                }
                g.flags |= NATIVE_LEVEL_LIGHT1 << i;
            }
            i++;
        }
    }
    struct {
        NSString* key;
        float* value;
        int flag;
    } tints[] = {
        {@"worldTint", out.worldTint, frontline::overlay::kLevelWorldTint},
        {@"skyTint", out.skyTint, frontline::overlay::kLevelSkyTint},
        {@"volumeTint", g.volumeTint, NATIVE_LEVEL_VOLUME_TINT},
    };
    for (auto& t : tints) {
        if (id v = level[t.key]) {
            if (!Floats(v, t.value, 3)) {
                error = std::string("\"") + t.key.UTF8String + "\" needs [3]";
                return false;
            }
            g.flags |= t.flag;
        }
    }
    return true;
}

void WriteLighting(NSMutableDictionary* level, const frontline::overlay::Lighting& in) {
    const NativeLevelLighting& g = in.game;
    if (g.flags & NATIVE_LEVEL_FOG) {
        level[@"fog"] = @{@"color" : IntArray(g.fogColor, 3), @"start" : @(g.fogStart), @"end" : @(g.fogEnd)};
    }
    if (g.flags & NATIVE_LEVEL_CLEAR) {
        level[@"clearColor"] = IntArray(g.clearColor, 3);
    }
    if (g.flags & NATIVE_LEVEL_AMBIENT) {
        level[@"ambient"] = @{@"color" : IntArray(g.ambientColor, 3), @"intensity" : @(g.ambientIntensity)};
    }
    if (g.flags & (NATIVE_LEVEL_LIGHT1 * 7)) {
        NSMutableArray* lights = [NSMutableArray array];
        for (int i = 0; i < 3; i++) {
            if (g.flags & (NATIVE_LEVEL_LIGHT1 << i)) {
                [lights addObject:@{
                    @"dir" : FloatArray(g.lightDir[i], 3),
                    @"color" : IntArray(g.lightColor[i], 3),
                    @"intensity" : @(g.lightIntensity[i]),
                }];
            } else {
                [lights addObject:NSNull.null];
            }
        }
        level[@"lights"] = lights;
    }
    if (g.flags & frontline::overlay::kLevelWorldTint) {
        level[@"worldTint"] = FloatArray(in.worldTint, 3);
    }
    if (g.flags & frontline::overlay::kLevelSkyTint) {
        level[@"skyTint"] = FloatArray(in.skyTint, 3);
    }
    if (g.flags & NATIVE_LEVEL_VOLUME_TINT) {
        level[@"volumeTint"] = FloatArray(g.volumeTint, 3);
    }
}

}  // namespace

bool frontline::overlay::Lighting::operator==(const Lighting& o) const {
    return std::memcmp(&game, &o.game, sizeof(game)) == 0 && std::memcmp(worldTint, o.worldTint, sizeof(worldTint)) == 0 &&
           std::memcmp(skyTint, o.skyTint, sizeof(skyTint)) == 0;
}

std::string frontline::overlay::Variant() {
    return frontline::TimeOfDay() == frontline::kTimeOfDayNight ? "night" : "";
}

std::string frontline::overlay::ReadPath(int mission, int stage) {
    const std::string variant = Variant();
    if (!variant.empty()) {
        for (const std::string& folder : Folders()) {
            std::string path = folder + "/" + FileName(mission, stage, variant);
            if (Exists(path)) {
                return path;
            }
        }
    }
    for (const std::string& folder : Folders()) {
        std::string path = folder + "/" + FileName(mission, stage, "");
        if (Exists(path)) {
            return path;
        }
    }
    return "";
}

std::string frontline::overlay::ContentReadPath(const std::string& name) {
    for (const std::string& folder : Folders()) {
        std::string path = folder + "/" + name;
        if (Exists(path)) {
            return path;
        }
    }
    return "";
}

std::string frontline::overlay::ContentWritePath(const std::string& name) {
    if (const char* env = std::getenv("FRONTLINE_OVERLAYS"); env != nullptr && *env != 0) {
        return std::string(env) + "/" + name;
    }
#if defined(FRONTLINE_EDITOR) && defined(FRONTLINE_SOURCE_LEVELS)
    return std::string(FRONTLINE_SOURCE_LEVELS) + "/" + name;
#else
    return "";
#endif
}

std::string frontline::overlay::WritePath(int mission, int stage) {
    const std::string name = FileName(mission, stage, Variant());
    if (const char* env = std::getenv("FRONTLINE_OVERLAYS"); env != nullptr && *env != 0) {
        return std::string(env) + "/" + name;
    }
#if defined(FRONTLINE_EDITOR) && defined(FRONTLINE_SOURCE_LEVELS)
    return std::string(FRONTLINE_SOURCE_LEVELS) + "/" + name;
#else
    return "";
#endif
}

bool frontline::overlay::Read(const std::string& path, File& file, std::string& error) {
    file = File();
    std::vector<Edit>& edits = file.edits;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data == nil) {
            error = "can't read the file";
            return false;
        }
        NSError* jsonError = nil;
        id root = [NSJSONSerialization JSONObjectWithData:data options:0 error:&jsonError];
        if (![root isKindOfClass:NSDictionary.class]) {
            error = jsonError != nil ? jsonError.localizedDescription.UTF8String : "not a JSON object";
            return false;
        }
        id list = root[@"edits"];
        if (![list isKindOfClass:NSArray.class]) {
            error = "no \"edits\" list";
            return false;
        }
        int n = 0;
        for (id item in (NSArray*)list) {
            n++;
            if (![item isKindOfClass:NSDictionary.class]) {
                error = "edit " + std::to_string(n) + " isn't an object";
                return false;
            }
            NSDictionary* d = item;
            Edit e;
            long long record = -1;
            e.clone = d[@"clone"] != nil;
            if (!Integer(e.clone ? d[@"clone"] : d[@"record"], &record) || record < 0 || !Floats(d[@"at"], e.at, 3)) {
                error = "edit " + std::to_string(n) + " needs \"record\" (or \"clone\") and \"at\" [3]";
                return false;
            }
            // "class" is hex digits (as the editor writes it), or a number.
            id cls = d[@"class"];
            if ([cls isKindOfClass:NSString.class]) {
                e.classCRC = (uint32_t)std::strtoul([(NSString*)cls UTF8String], nullptr, 16);
            } else if ([cls isKindOfClass:NSNumber.class]) {
                e.classCRC = [(NSNumber*)cls unsignedIntValue];
            } else {
                error = "edit " + std::to_string(n) + " needs \"class\"";
                return false;
            }
            e.record = (int)record;
            if (d[@"position"] != nil || d[@"orientation"] != nil) {
                if (!Floats(d[@"position"], e.position, 3) || !Floats(d[@"orientation"], e.orientation, 4)) {
                    error = "edit " + std::to_string(n) + ": a move needs \"position\" [3] and \"orientation\" [4]";
                    return false;
                }
                e.move = true;
            }
            e.erase = [d[@"delete"] isKindOfClass:NSNumber.class] && [(NSNumber*)d[@"delete"] boolValue];
            if ([d[@"note"] isKindOfClass:NSString.class]) {
                e.note = [(NSString*)d[@"note"] UTF8String];
            }
            if (id sets = d[@"set"]) {
                if (![sets isKindOfClass:NSArray.class]) {
                    error = "edit " + std::to_string(n) + ": \"set\" isn't a list";
                    return false;
                }
                for (id s in (NSArray*)sets) {
                    Set set;
                    long long offset = 0, width = 0, value = 0;
                    if (![s isKindOfClass:NSDictionary.class] || !Integer(s[@"offset"], &offset) ||
                        !Integer(s[@"width"], &width) || !Integer(s[@"value"], &value)) {
                        error = "edit " + std::to_string(n) + ": a \"set\" needs \"offset\", \"width\", \"value\"";
                        return false;
                    }
                    set.offset = (int)offset;
                    set.width = (int)width;
                    set.value = (uint32_t)value;
                    if ([s[@"field"] isKindOfClass:NSString.class]) {
                        set.field = [(NSString*)s[@"field"] UTF8String];
                    }
                    e.sets.push_back(set);
                }
            }
            if (id light = d[@"light"]) {
                if (![light isKindOfClass:NSDictionary.class] || !Color(light[@"color"], e.lightColor) ||
                    !Number(light[@"intensity"], &e.lightIntensity)) {
                    error = "edit " + std::to_string(n) + ": \"light\" needs \"color\" [3] and \"intensity\"";
                    return false;
                }
                e.light = true;
            }
            edits.push_back(std::move(e));
        }
        id level = root[@"level"];
        if ([level isKindOfClass:NSDictionary.class]) {
            long long max = 0;
            if (Integer(level[@"maxActiveSoldiers"], &max)) {
                file.maxActiveSoldiers = (int)max;
            }
            if (!ReadLighting(level, file.lighting, error)) {
                error = "\"level\": " + error;
                return false;
            }
        }
    }
    return true;
}

bool frontline::overlay::Write(const std::string& path, int mission, int stage, const File& file,
                               std::string& error) {
    @autoreleasepool {
        NSMutableArray* list = [NSMutableArray array];
        for (const Edit& e : file.edits) {
            NSMutableDictionary* d = [NSMutableDictionary dictionary];
            d[e.clone ? @"clone" : @"record"] = @(e.record);
            d[@"class"] = [NSString stringWithFormat:@"%08X", e.classCRC];
            d[@"at"] = FloatArray(e.at, 3);
            if (e.move) {
                d[@"position"] = FloatArray(e.position, 3);
                d[@"orientation"] = FloatArray(e.orientation, 4);
            }
            if (e.erase) {
                d[@"delete"] = @YES;
            }
            if (!e.note.empty()) {
                d[@"note"] = @(e.note.c_str());
            }
            if (e.light) {
                d[@"light"] = @{@"color" : IntArray(e.lightColor, 3), @"intensity" : @(e.lightIntensity)};
            }
            if (!e.sets.empty()) {
                NSMutableArray* sets = [NSMutableArray array];
                for (const Set& s : e.sets) {
                    NSMutableDictionary* sd = [NSMutableDictionary dictionary];
                    sd[@"offset"] = [NSString stringWithFormat:@"0x%X", s.offset];
                    sd[@"width"] = @(s.width);
                    sd[@"value"] = @(s.value);
                    if (!s.field.empty()) {
                        sd[@"field"] = @(s.field.c_str());
                    }
                    [sets addObject:sd];
                }
                d[@"set"] = sets;
            }
            [list addObject:d];
        }
        NSMutableDictionary* root = [@{
            @"format" : @"frontline-level-overlay",
            @"version" : @1,
            @"stage" : [NSString stringWithFormat:@"%d_%d", mission, stage],
            @"edits" : list,
        } mutableCopy];
        NSMutableDictionary* level = [NSMutableDictionary dictionary];
        if (file.maxActiveSoldiers > 0) {
            level[@"maxActiveSoldiers"] = @(file.maxActiveSoldiers);
        }
        WriteLighting(level, file.lighting);
        if (level.count > 0) {
            root[@"level"] = level;
        }
        NSError* jsonError = nil;
        NSData* data = [NSJSONSerialization
            dataWithJSONObject:root
                       options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes
                         error:&jsonError];
        if (data == nil) {
            error = jsonError.localizedDescription.UTF8String;
            return false;
        }
        NSString* file = @(path.c_str());
        [NSFileManager.defaultManager createDirectoryAtPath:file.stringByDeletingLastPathComponent
                                withIntermediateDirectories:YES
                                                 attributes:nil
                                                      error:nil];
        if (![data writeToFile:file options:NSDataWritingAtomic error:&jsonError]) {
            error = jsonError.localizedDescription.UTF8String;
            return false;
        }
    }
    return true;
}

extern "C" int NativeLevelOverlay(int mission, int stage, const NativeOverlayEdit** out) {
    static std::vector<NativeOverlayEdit> s_edits;
    s_edits.clear();
    *out = nullptr;
    if (NativeGameMode() != NATIVE_MODE_REWRITTEN) {
        return 0;
    }
    const std::string path = frontline::overlay::ReadPath(mission, stage);
    if (path.empty()) {
        return 0;
    }
    frontline::overlay::File file;
    std::string error;
    if (!frontline::overlay::Read(path, file, error)) {
        std::fprintf(stderr, "frontline: overlay %s: %s; not applied\n", path.c_str(), error.c_str());
        return 0;
    }
    for (const auto& e : file.edits) {
        NativeOverlayEdit c;
        std::memset(&c, 0, sizeof(c));
        c.record = e.record;
        c.classCRC = e.classCRC;
        std::memcpy(c.at, e.at, sizeof(c.at));
        c.flags = (e.move ? NATIVE_OVERLAY_MOVE : 0) | (e.erase ? NATIVE_OVERLAY_DELETE : 0) |
                  (e.clone ? NATIVE_OVERLAY_CLONE : 0) | (e.light ? NATIVE_OVERLAY_LIGHT : 0);
        std::memcpy(c.lightColor, e.lightColor, sizeof(c.lightColor));
        c.lightIntensity = e.lightIntensity;
        std::memcpy(c.position, e.position, sizeof(c.position));
        std::memcpy(c.orientation, e.orientation, sizeof(c.orientation));
        for (const auto& s : e.sets) {
            if (c.numSets == NATIVE_OVERLAY_MAX_SETS) {
                std::fprintf(stderr, "frontline: overlay %s: record %d has more than %d sets; the rest dropped\n",
                             path.c_str(), e.record, NATIVE_OVERLAY_MAX_SETS);
                break;
            }
            c.sets[c.numSets++] = {s.offset, s.width, s.value};
        }
        s_edits.push_back(c);
    }
    std::fprintf(stderr, "frontline: overlay %s: %zu edit(s)\n", path.c_str(), s_edits.size());
    *out = s_edits.data();
    return (int)s_edits.size();
}

extern "C" int NativeMaxActiveSoldiers(int mission, int stage, int levelValue) {
    if (NativeGameMode() != NATIVE_MODE_REWRITTEN) {
        return levelValue;
    }
    const std::string path = frontline::overlay::ReadPath(mission, stage);
    frontline::overlay::File file;
    std::string error;
    if (path.empty() || !frontline::overlay::Read(path, file, error) || file.maxActiveSoldiers <= 0) {
        return levelValue;
    }
    int max = file.maxActiveSoldiers > NATIVE_MAX_ACTORS ? NATIVE_MAX_ACTORS : file.maxActiveSoldiers;
    std::fprintf(stderr, "frontline: overlay %d_%d: up to %d soldiers alive at once (the level's own: %d)\n", mission,
                 stage, max, levelValue);
    return max;
}

extern "C" void NativeLevelLightingFor(int mission, int stage, NativeLevelLighting* out) {
    frontline::overlay::Lighting lighting;
    if (NativeGameMode() == NATIVE_MODE_REWRITTEN) {
        const std::string path = frontline::overlay::ReadPath(mission, stage);
        frontline::overlay::File file;
        std::string error;
        if (!path.empty() && frontline::overlay::Read(path, file, error)) {
            lighting = file.lighting;
        }
    }
    frontline::grade::ApplyForStage(mission, stage);
    const int flags = lighting.game.flags;
    frontline::gx::SetLevelTints((flags & frontline::overlay::kLevelWorldTint) ? lighting.worldTint : nullptr,
                                 (flags & frontline::overlay::kLevelSkyTint) ? lighting.skyTint : nullptr);
    *out = lighting.game;
    out->flags &= 0xFFFF;  // the game's flags only
}
