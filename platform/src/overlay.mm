// Level overlay files: see overlay.h for the format and where they live, and
// frontline/overlay.h for what the game does with them.

#include "overlay.h"

#import <Foundation/Foundation.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "effects_file.h"
#include "grade.h"
#include "render/ahead.h"
#include "render/tint.h"
#include "sky_file.h"
#include "water_file.h"
#include "frontline/limits.h"
#include "frontline/overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#include "frontline/hooks.h"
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
    if (id lift = level[@"worldLift"]) {
        if (!Number(lift, &out.worldLift) || out.worldLift < 0.0f || out.worldLift > 1.0f) {
            error = "\"worldLift\" needs a number from 0 to 1";
            return false;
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
    if (in.worldLift > 0.0f) {
        level[@"worldLift"] = FloatArray(&in.worldLift, 1)[0];
    }
}

// A stage name such as "4_2".
bool StageName(id value, int* mission, int* stage) {
    if (![value isKindOfClass:NSString.class]) {
        return false;
    }
    char rest = 0;
    return std::sscanf([(NSString*)value UTF8String], "%d_%d%c", mission, stage, &rest) == 2 && *mission > 0 &&
           *stage > 0;
}

// The CRC-32 tools/assets.py crc gives a name (zlib's).
uint32_t Crc32(const std::string& text) {
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : text) {
        crc ^= c;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

// Hex digits (with or without 0x, as tools/assets.py prints them), or a number.
bool HexCrc(id value, uint32_t* out) {
    if ([value isKindOfClass:NSString.class]) {
        const char* text = [(NSString*)value UTF8String];
        char* end = nullptr;
        *out = (uint32_t)std::strtoul(text, &end, 16);
        return end != text && *end == 0;
    }
    if ([value isKindOfClass:NSNumber.class]) {
        *out = [(NSNumber*)value unsignedIntValue];
        return true;
    }
    return false;
}

// A "soldiers" or "props" list of the "imports" block.
bool ReadRecordImports(NSDictionary* block, NSString* key, int kind, frontline::overlay::File& file,
                       std::string& error) {
    id list = block[key];
    const std::string what = std::string("\"imports\": ") + key.UTF8String;
    if (list == nil) {
        return true;
    }
    if (![list isKindOfClass:NSArray.class]) {
        error = what + " isn't a list";
        return false;
    }
    int n = 0;
    for (id item in (NSArray*)list) {
        n++;
        const std::string where = what + " " + std::to_string(n);
        if (![item isKindOfClass:NSDictionary.class]) {
            error = where + " isn't an object";
            return false;
        }
        NSDictionary* d = item;
        frontline::overlay::Import im;
        im.kind = kind;
        if (!StageName(d[@"from"], &im.fromMission, &im.fromStage) || !HexCrc(d[@"crc"], &im.crc) || im.crc == 0) {
            error = where + " needs \"from\" (a stage such as \"1_2\") and \"crc\"";
            return false;
        }
        if (id alias = d[@"alias"]) {
            if (![alias isKindOfClass:NSString.class] || [(NSString*)alias length] == 0) {
                error = where + ": \"alias\" isn't a name";
                return false;
            }
            im.aliasName = [(NSString*)alias UTF8String];
            im.alias = Crc32(im.aliasName);
        }
        if ([d[@"name"] isKindOfClass:NSString.class]) {
            im.name = [(NSString*)d[@"name"] UTF8String];
        }
        file.imports.push_back(im);
    }
    return true;
}

// The "imports" block; false (with `error`) if an entry is malformed.
bool ReadImports(id block, frontline::overlay::File& file, std::string& error) {
    if (block == nil) {
        return true;
    }
    if (![block isKindOfClass:NSDictionary.class]) {
        error = "\"imports\" isn't an object";
        return false;
    }
    id weapons = block[@"weapons"];
    if (weapons != nil && ![weapons isKindOfClass:NSArray.class]) {
        error = "\"imports\": \"weapons\" isn't a list";
        return false;
    }
    int n = 0;
    for (id item in (NSArray*)weapons) {
        n++;
        if (![item isKindOfClass:NSDictionary.class]) {
            error = "\"imports\": weapon " + std::to_string(n) + " isn't an object";
            return false;
        }
        NSDictionary* d = item;
        frontline::overlay::Import im;
        im.kind = NATIVE_IMPORT_WEAPON;
        long long value = 0;
        if (d[@"type"] != nil) {
            if (!Integer(d[@"type"], &value) || value < 0) {
                error = "\"imports\": weapon " + std::to_string(n) + ": \"type\" isn't a weapon type";
                return false;
            }
            im.weaponType = (int)value;
        }
        if (d[@"crc"] != nil && !HexCrc(d[@"crc"], &im.crc)) {
            error = "\"imports\": weapon " + std::to_string(n) + ": \"crc\" isn't hex digits";
            return false;
        }
        if (im.weaponType < 0 && im.crc == 0) {
            error = "\"imports\": weapon " + std::to_string(n) + " needs \"type\" or \"crc\"";
            return false;
        }
        if (d[@"from"] != nil && !StageName(d[@"from"], &im.fromMission, &im.fromStage)) {
            error = "\"imports\": weapon " + std::to_string(n) + ": \"from\" isn't a stage such as \"4_2\"";
            return false;
        }
        if ([d[@"name"] isKindOfClass:NSString.class]) {
            im.name = [(NSString*)d[@"name"] UTF8String];
        }
        im.player = [d[@"player"] isKindOfClass:NSNumber.class] && [(NSNumber*)d[@"player"] boolValue];
        if (im.player && im.fromMission == 0) {
            error = "\"imports\": weapon " + std::to_string(n) + ": \"player\" needs \"from\"";
            return false;
        }
        file.imports.push_back(im);
    }
    if (!ReadRecordImports(block, @"soldiers", NATIVE_IMPORT_SOLDIER, file, error) ||
        !ReadRecordImports(block, @"props", NATIVE_IMPORT_PROP, file, error)) {
        return false;
    }
    id types = block[@"types"];
    if (types != nil && ![types isKindOfClass:NSArray.class]) {
        error = "\"imports\": \"types\" isn't a list of names";
        return false;
    }
    for (id type in (NSArray*)types) {
        if (![type isKindOfClass:NSString.class] || [(NSString*)type length] == 0) {
            error = "\"imports\": \"types\" holds something other than a name";
            return false;
        }
        frontline::overlay::Import im;
        im.kind = NATIVE_IMPORT_TYPE;
        im.name = [(NSString*)type UTF8String];
        im.crc = Crc32(im.name);
        file.imports.push_back(im);
    }
    return true;
}

// "<stage>:<name>" (e.g. "1_2:BM16.dmf"); absent keeps the base's.
bool TypePart(id value, NativeTypePart* out) {
    std::memset(out, 0, sizeof(*out));
    if (value == nil) {
        return true;
    }
    if (![value isKindOfClass:NSString.class]) {
        return false;
    }
    const char* text = [(NSString*)value UTF8String];
    int used = 0;
    if (std::sscanf(text, "%d_%d:%n", &out->mission, &out->stage, &used) != 2 || used == 0 || text[used] == 0 ||
        std::strlen(text + used) >= sizeof(out->name) || out->mission <= 0 || out->stage <= 0) {
        return false;
    }
    std::strcpy(out->name, text + used);
    return true;
}

// One type of soldier-types.json; false with `error` (naming it) if malformed.
bool ReadSoldierType(id item, int n, NativeSoldierType& t, std::string& error) {
    std::string where = "type " + std::to_string(n);
    if (![item isKindOfClass:NSDictionary.class] || ![item[@"name"] isKindOfClass:NSString.class]) {
        error = where + " needs a \"name\"";
        return false;
    }
    NSDictionary* d = item;
    std::memset(&t, 0, sizeof(t));
    std::string name = [(NSString*)d[@"name"] UTF8String];
    if (name.empty() || name.size() >= sizeof(t.name)) {
        error = where + ": the name is empty or too long";
        return false;
    }
    where = "type \"" + name + "\"";
    std::strcpy(t.name, name.c_str());
    t.crc = Crc32(name);
    NativeTypePart base;
    if (!TypePart(d[@"base"], &base) || base.mission == 0 || !HexCrc(@(base.name), &t.baseCrc)) {
        error = where + " needs \"base\": \"<stage>:<soldier CRC>\" (e.g. \"1_2:FA80585F\")";
        return false;
    }
    t.baseMission = base.mission;
    t.baseStage = base.stage;
    id headgear = d[@"headgear"];
    if ([headgear isKindOfClass:NSString.class] && [(NSString*)headgear isEqualToString:@"none"]) {
        t.noHeadgear = 1;
        headgear = nil;
    }
    if (!TypePart(d[@"body"], &t.body) || !TypePart(d[@"uniform"], &t.uniform) || !TypePart(d[@"face"], &t.face) ||
        !TypePart(d[@"faceTexture"], &t.faceTexture) || !TypePart(headgear, &t.headgear)) {
        error = where + ": a part isn't \"<stage>:<name>\"";
        return false;
    }
    if (d[@"headgearOffset"] != nil) {
        if (!Floats(d[@"headgearOffset"], t.headgearOffset, 3)) {
            error = where + ": \"headgearOffset\" isn't [x, y, z]";
            return false;
        }
        t.hasHeadgearOffset = 1;
    }
    if (d[@"voice"] != nil && !StageName(d[@"voice"], &t.voiceMission, &t.voiceStage)) {
        error = where + ": \"voice\" isn't a stage";
        return false;
    }
    return true;
}

// content/levels/soldier-types.json (see overlay.h).
bool ReadSoldierTypes(const std::string& path, std::vector<NativeSoldierType>& out, std::string& error) {
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if (![root isKindOfClass:NSDictionary.class] || ![root[@"types"] isKindOfClass:NSArray.class]) {
            error = "not a JSON object with a \"types\" list";
            return false;
        }
        int n = 0;
        for (id item in (NSArray*)root[@"types"]) {
            NativeSoldierType t;
            if (!ReadSoldierType(item, ++n, t, error)) {
                return false;
            }
            for (const NativeSoldierType& other : out) {
                if (other.crc == t.crc) {
                    error = std::string("type \"") + t.name + "\" is listed twice";
                    return false;
                }
            }
            out.push_back(t);
        }
    }
    return true;
}

NSDictionary* TypeDictionary(const frontline::overlay::SoldierTypeText& t) {
    NSMutableDictionary* d = [NSMutableDictionary dictionary];
    auto put = [&](NSString* key, const std::string& value) {
        if (!value.empty()) {
            d[key] = @(value.c_str());
        }
    };
    d[@"name"] = @(t.name.c_str());
    put(@"base", t.base);
    put(@"body", t.body);
    put(@"uniform", t.uniform);
    put(@"face", t.face);
    put(@"faceTexture", t.faceTexture);
    put(@"headgear", t.headgear);
    put(@"voice", t.voice);
    put(@"note", t.note);
    if (t.hasHeadgearOffset) {
        d[@"headgearOffset"] = FloatArray(t.headgearOffset, 3);
    }
    return d;
}

std::string Text(id value) { return [value isKindOfClass:NSString.class] ? [(NSString*)value UTF8String] : ""; }

}  // namespace

bool frontline::overlay::Import::operator==(const Import& o) const {
    return kind == o.kind && fromMission == o.fromMission && fromStage == o.fromStage && weaponType == o.weaponType &&
           crc == o.crc && alias == o.alias && player == o.player && name == o.name && aliasName == o.aliasName;
}

bool frontline::overlay::SoldierTypeText::operator==(const SoldierTypeText& o) const {
    return name == o.name && base == o.base && body == o.body && uniform == o.uniform && face == o.face &&
           faceTexture == o.faceTexture && headgear == o.headgear && voice == o.voice && note == o.note &&
           hasHeadgearOffset == o.hasHeadgearOffset &&
           (!hasHeadgearOffset || std::memcmp(headgearOffset, o.headgearOffset, sizeof(headgearOffset)) == 0);
}

bool frontline::overlay::ReadSoldierTypesText(const std::string& path, std::vector<SoldierTypeText>& types,
                                              std::string& error) {
    types.clear();
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if (![root isKindOfClass:NSDictionary.class] || ![root[@"types"] isKindOfClass:NSArray.class]) {
            error = "not a JSON object with a \"types\" list";
            return false;
        }
        for (id item in (NSArray*)root[@"types"]) {
            if (![item isKindOfClass:NSDictionary.class]) {
                continue;
            }
            NSDictionary* d = item;
            SoldierTypeText t;
            t.name = Text(d[@"name"]);
            t.base = Text(d[@"base"]);
            t.body = Text(d[@"body"]);
            t.uniform = Text(d[@"uniform"]);
            t.face = Text(d[@"face"]);
            t.faceTexture = Text(d[@"faceTexture"]);
            t.headgear = Text(d[@"headgear"]);
            t.voice = Text(d[@"voice"]);
            t.note = Text(d[@"note"]);
            t.hasHeadgearOffset = Floats(d[@"headgearOffset"], t.headgearOffset, 3);
            types.push_back(t);
        }
    }
    return true;
}

bool frontline::overlay::WriteSoldierTypesText(const std::string& path, const std::vector<SoldierTypeText>& types,
                                               std::string& error) {
    @autoreleasepool {
        NSMutableArray* list = [NSMutableArray array];
        for (const SoldierTypeText& t : types) {
            [list addObject:TypeDictionary(t)];
        }
        NSDictionary* root = @{@"format" : @"frontline-soldier-types", @"version" : @1, @"types" : list};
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

bool frontline::overlay::CheckSoldierType(const SoldierTypeText& type, std::string& error) {
    @autoreleasepool {
        NativeSoldierType t;
        return ReadSoldierType(TypeDictionary(type), 1, t, error);
    }
}

bool frontline::overlay::Lighting::operator==(const Lighting& o) const {
    return std::memcmp(&game, &o.game, sizeof(game)) == 0 && std::memcmp(worldTint, o.worldTint, sizeof(worldTint)) == 0 &&
           std::memcmp(skyTint, o.skyTint, sizeof(skyTint)) == 0 && worldLift == o.worldLift;
}

std::string frontline::overlay::Variant() {
    const int time = frontline::TimeOfDay();
    return time == frontline::kTimeOfDayNight ? "night" : time == frontline::kTimeOfDayDay ? "day" : "";
}

std::string frontline::overlay::ReadPath(int mission, int stage) { return VariantReadPath(mission, stage, ""); }

std::string frontline::overlay::VariantReadPath(int mission, int stage, const std::string& variant) {
    return ContentReadPath(FileName(mission, stage, variant));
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

std::string frontline::overlay::WritePath(int mission, int stage) { return VariantWritePath(mission, stage, ""); }

std::string frontline::overlay::VariantWritePath(int mission, int stage, const std::string& variant) {
    return ContentWritePath(FileName(mission, stage, variant));
}

// The "ranks" block (see overlay.h); false (with `error`) if an entry is malformed.
static bool ReadRanks(id block, frontline::overlay::File& file, std::string& error) {
    if (block == nil) {
        return true;
    }
    if (![block isKindOfClass:NSDictionary.class]) {
        error = "\"ranks\" isn't an object";
        return false;
    }
    NSDictionary* d = block;
    if (id branches = d[@"branches"]) {
        if (![branches isKindOfClass:NSArray.class]) {
            error = "\"ranks\" \"branches\" isn't a list";
            return false;
        }
        for (id b in (NSArray*)branches) {
            if (![b isKindOfClass:NSString.class]) {
                error = "\"ranks\" \"branches\" holds a non-string";
                return false;
            }
            file.rankBranches.push_back([(NSString*)b UTF8String]);
        }
    }
    id records = d[@"records"];
    if (records != nil && ![records isKindOfClass:NSArray.class]) {
        error = "\"ranks\" \"records\" isn't a list";
        return false;
    }
    int n = 0;
    for (id item in (NSArray*)records) {
        n++;
        frontline::overlay::RankEntry r;
        long long record = -1;
        if (![item isKindOfClass:NSDictionary.class]) {
            error = "\"ranks\" record " + std::to_string(n) + " isn't an object";
            return false;
        }
        NSDictionary* e = item;
        r.clone = e[@"clone"] != nil;
        if (!Integer(r.clone ? e[@"clone"] : e[@"record"], &record) || record < 0 || !Floats(e[@"at"], r.at, 3) ||
            ![e[@"rank"] isKindOfClass:NSString.class]) {
            error = "\"ranks\" record " + std::to_string(n) + " needs \"record\" (or \"clone\"), \"at\" [3] and \"rank\"";
            return false;
        }
        r.record = (int)record;
        r.rank = [(NSString*)e[@"rank"] UTF8String];
        id cls = e[@"class"];
        if ([cls isKindOfClass:NSString.class]) {
            r.classCRC = (uint32_t)std::strtoul([(NSString*)cls UTF8String], nullptr, 16);
        } else if ([cls isKindOfClass:NSNumber.class]) {
            r.classCRC = [(NSNumber*)cls unsignedIntValue];
        } else {
            error = "\"ranks\" record " + std::to_string(n) + " needs \"class\"";
            return false;
        }
        if ([e[@"note"] isKindOfClass:NSString.class]) {
            r.note = [(NSString*)e[@"note"] UTF8String];
        }
        file.ranks.push_back(r);
    }
    return true;
}

bool frontline::overlay::SpeechEntry::operator==(const SpeechEntry& o) const {
    return record == o.record && clone == o.clone && classCRC == o.classCRC && lines == o.lines && only == o.only &&
           voice == o.voice && note == o.note && std::memcmp(at, o.at, sizeof(at)) == 0;
}

// The "speech" block (see overlay.h); false (with `error`) if an entry is malformed.
static bool ReadSpeech(id block, frontline::overlay::File& file, std::string& error) {
    if (block == nil) {
        return true;
    }
    if (![block isKindOfClass:NSDictionary.class]) {
        error = "\"speech\" isn't an object";
        return false;
    }
    id records = ((NSDictionary*)block)[@"records"];
    if (records != nil && ![records isKindOfClass:NSArray.class]) {
        error = "\"speech\" \"records\" isn't a list";
        return false;
    }
    int n = 0;
    for (id item in (NSArray*)records) {
        n++;
        frontline::overlay::SpeechEntry r;
        long long record = -1;
        const std::string what = "\"speech\" record " + std::to_string(n);
        if (![item isKindOfClass:NSDictionary.class]) {
            error = what + " isn't an object";
            return false;
        }
        NSDictionary* e = item;
        r.clone = e[@"clone"] != nil;
        if (!Integer(r.clone ? e[@"clone"] : e[@"record"], &record) || record < 0 || !Floats(e[@"at"], r.at, 3) ||
            ![e[@"lines"] isKindOfClass:NSArray.class]) {
            error = what + " needs \"record\" (or \"clone\"), \"at\" [3] and \"lines\"";
            return false;
        }
        r.record = (int)record;
        for (id l in (NSArray*)e[@"lines"]) {
            if (![l isKindOfClass:NSString.class]) {
                error = what + ": \"lines\" holds a non-string";
                return false;
            }
            r.lines.push_back([(NSString*)l UTF8String]);
        }
        id cls = e[@"class"];
        if ([cls isKindOfClass:NSString.class]) {
            r.classCRC = (uint32_t)std::strtoul([(NSString*)cls UTF8String], nullptr, 16);
        } else if ([cls isKindOfClass:NSNumber.class]) {
            r.classCRC = [(NSNumber*)cls unsignedIntValue];
        } else {
            error = what + " needs \"class\"";
            return false;
        }
        r.only = [e[@"only"] isKindOfClass:NSNumber.class] && [(NSNumber*)e[@"only"] boolValue];
        long long voice = 0;
        if (e[@"voice"] != nil && (!Integer(e[@"voice"], &voice) || voice < 0 || voice > 10)) {
            error = what + ": \"voice\" is a Load bank number (1-10)";
            return false;
        }
        r.voice = (int)voice;
        if ([e[@"note"] isKindOfClass:NSString.class]) {
            r.note = [(NSString*)e[@"note"] UTF8String];
        }
        file.speech.push_back(r);
    }
    return true;
}

bool frontline::overlay::InsigniaEntry::operator==(const InsigniaEntry& o) const {
    return record == o.record && clone == o.clone && classCRC == o.classCRC && wear == o.wear && note == o.note &&
           std::memcmp(at, o.at, sizeof(at)) == 0;
}

// The "insignia" block (see overlay.h); false (with `error`) if an entry is malformed.
static bool ReadInsignia(id block, frontline::overlay::File& file, std::string& error) {
    if (block == nil) {
        return true;
    }
    id records = [block isKindOfClass:NSDictionary.class] ? ((NSDictionary*)block)[@"records"] : nil;
    if (![records isKindOfClass:NSArray.class]) {
        error = "\"insignia\" has no \"records\" list";
        return false;
    }
    int n = 0;
    for (id item in (NSArray*)records) {
        const std::string what = "\"insignia\" record " + std::to_string(++n);
        NSDictionary* e = [item isKindOfClass:NSDictionary.class] ? item : @{};
        frontline::overlay::InsigniaEntry r;
        long long record = -1;
        r.clone = e[@"clone"] != nil;
        id cls = e[@"class"], wear = e[@"wear"];
        bool good = Integer(r.clone ? e[@"clone"] : e[@"record"], &record) && record >= 0 && Floats(e[@"at"], r.at, 3) &&
                    [cls isKindOfClass:NSString.class] && [wear isKindOfClass:NSArray.class];
        for (id name in good ? (NSArray*)wear : @[]) {
            good = good && [name isKindOfClass:NSString.class];
            r.wear.push_back(good ? [(NSString*)name UTF8String] : "");
        }
        if (!good) {
            error = what + " needs \"record\" (or \"clone\"), \"class\", \"at\" [3] and \"wear\"";
            return false;
        }
        r.record = (int)record;
        r.classCRC = (uint32_t)std::strtoul([(NSString*)cls UTF8String], nullptr, 16);
        if ([e[@"note"] isKindOfClass:NSString.class]) {
            r.note = [(NSString*)e[@"note"] UTF8String];
        }
        file.insignia.push_back(r);
    }
    return true;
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
            if ([level[@"stamp"] isKindOfClass:NSString.class]) {
                file.stamp = [(NSString*)level[@"stamp"] UTF8String];
            }
        }
        if (!ReadImports(root[@"imports"], file, error)) {
            return false;
        }
        if (!ReadSpeech(root[@"speech"], file, error)) {
            return false;
        }
        if (!ReadRanks(root[@"ranks"], file, error)) {
            return false;
        }
        if (!ReadInsignia(root[@"insignia"], file, error)) {
            return false;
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
        if (!file.stamp.empty()) {
            level[@"stamp"] = @(file.stamp.c_str());
        }
        if (level.count > 0) {
            root[@"level"] = level;
        }
        if (!file.imports.empty()) {
            NSMutableArray* weapons = [NSMutableArray array];
            NSMutableArray* soldiers = [NSMutableArray array];
            NSMutableArray* props = [NSMutableArray array];
            NSMutableArray* types = [NSMutableArray array];
            for (const Import& im : file.imports) {
                NSString* from = im.fromMission > 0
                                     ? [NSString stringWithFormat:@"%d_%d", im.fromMission, im.fromStage]
                                     : nil;
                if (im.kind == NATIVE_IMPORT_TYPE) {
                    [types addObject:@(im.name.c_str())];
                    continue;
                }
                NSMutableDictionary* d = [NSMutableDictionary dictionary];
                if (from != nil) {
                    d[@"from"] = from;
                }
                if (!im.name.empty()) {
                    d[@"name"] = @(im.name.c_str());
                }
                if (im.kind == NATIVE_IMPORT_WEAPON) {
                    if (im.weaponType >= 0) {
                        d[@"type"] = @(im.weaponType);
                    } else {
                        d[@"crc"] = [NSString stringWithFormat:@"%08X", im.crc];
                    }
                    if (im.player) {
                        d[@"player"] = @YES;
                    }
                    [weapons addObject:d];
                } else {
                    d[@"crc"] = [NSString stringWithFormat:@"%08X", im.crc];
                    if (!im.aliasName.empty()) {
                        d[@"alias"] = @(im.aliasName.c_str());
                    }
                    [(im.kind == NATIVE_IMPORT_SOLDIER ? soldiers : props) addObject:d];
                }
            }
            NSMutableDictionary* block = [NSMutableDictionary dictionary];
            if (weapons.count > 0) {
                block[@"weapons"] = weapons;
            }
            if (soldiers.count > 0) {
                block[@"soldiers"] = soldiers;
            }
            if (props.count > 0) {
                block[@"props"] = props;
            }
            if (types.count > 0) {
                block[@"types"] = types;
            }
            root[@"imports"] = block;
        }
        if (!file.ranks.empty() || !file.rankBranches.empty()) {
            NSMutableDictionary* block = [NSMutableDictionary dictionary];
            if (!file.rankBranches.empty()) {
                NSMutableArray* branches = [NSMutableArray array];
                for (const std::string& b : file.rankBranches) {
                    [branches addObject:@(b.c_str())];
                }
                block[@"branches"] = branches;
            }
            if (!file.ranks.empty()) {
                NSMutableArray* records = [NSMutableArray array];
                for (const RankEntry& r : file.ranks) {
                    NSMutableDictionary* d = [NSMutableDictionary dictionary];
                    d[r.clone ? @"clone" : @"record"] = @(r.record);
                    d[@"class"] = [NSString stringWithFormat:@"%08X", r.classCRC];
                    d[@"at"] = FloatArray(r.at, 3);
                    d[@"rank"] = @(r.rank.c_str());
                    if (!r.note.empty()) {
                        d[@"note"] = @(r.note.c_str());
                    }
                    [records addObject:d];
                }
                block[@"records"] = records;
            }
            root[@"ranks"] = block;
        }
        if (!file.speech.empty()) {
            NSMutableArray* records = [NSMutableArray array];
            for (const SpeechEntry& r : file.speech) {
                NSMutableDictionary* d = [NSMutableDictionary dictionary];
                d[r.clone ? @"clone" : @"record"] = @(r.record);
                d[@"class"] = [NSString stringWithFormat:@"%08X", r.classCRC];
                d[@"at"] = FloatArray(r.at, 3);
                NSMutableArray* lines = [NSMutableArray array];
                for (const std::string& l : r.lines) {
                    [lines addObject:@(l.c_str())];
                }
                d[@"lines"] = lines;
                if (r.only) {
                    d[@"only"] = @YES;
                }
                if (r.voice > 0) {
                    d[@"voice"] = @(r.voice);
                }
                if (!r.note.empty()) {
                    d[@"note"] = @(r.note.c_str());
                }
                [records addObject:d];
            }
            root[@"speech"] = @{@"records" : records};
        }
        if (!file.insignia.empty()) {
            NSMutableArray* records = [NSMutableArray array];
            for (const InsigniaEntry& r : file.insignia) {
                NSMutableDictionary* d = [NSMutableDictionary dictionary];
                d[r.clone ? @"clone" : @"record"] = @(r.record);
                d[@"class"] = [NSString stringWithFormat:@"%08X", r.classCRC];
                d[@"at"] = FloatArray(r.at, 3);
                NSMutableArray* wear = [NSMutableArray array];
                for (const std::string& name : r.wear) {
                    [wear addObject:@(name.c_str())];
                }
                d[@"wear"] = wear;
                if (!r.note.empty()) {
                    d[@"note"] = @(r.note.c_str());
                }
                [records addObject:d];
            }
            root[@"insignia"] = @{@"records" : records};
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

extern "C" int NativeLevelImports(int mission, int stage, const NativeImport** out) {
    static std::vector<NativeImport> s_imports;
    s_imports.clear();
    *out = nullptr;
    // FRONTLINE_IMPORTS: a file whose "imports" block every stage uses (it
    // needs no "edits"), else the stage's overlay.
    frontline::overlay::File file;
    std::string error;
    std::string path;
    bool ok = true;
    if (const char* env = std::getenv("FRONTLINE_IMPORTS"); env != nullptr && *env != 0) {
        path = env;
        @autoreleasepool {
            NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
            id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
            if (![root isKindOfClass:NSDictionary.class]) {
                ok = false;
                error = "can't read it as a JSON object";
            } else {
                ok = ReadImports(root[@"imports"], file, error);
            }
        }
    } else {
        path = frontline::overlay::ReadPath(mission, stage);
        if (path.empty()) {
            return 0;
        }
        ok = frontline::overlay::Read(path, file, error);
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: imports %s: %s; none applied\n", path.c_str(), error.c_str());
        return 0;
    }
    for (const auto& im : file.imports) {
        NativeImport c;
        std::memset(&c, 0, sizeof(c));
        c.kind = im.kind;
        c.fromMission = im.fromMission;
        c.fromStage = im.fromStage;
        c.weaponType = im.weaponType;
        c.crc = im.crc;
        c.alias = im.alias;
        c.player = im.player ? 1 : 0;
        s_imports.push_back(c);
    }
    if (!s_imports.empty()) {
        std::fprintf(stderr, "frontline: imports %s: %zu import(s) for %d_%d\n", path.c_str(), s_imports.size(), mission,
                     stage);
    }
    *out = s_imports.data();
    return (int)s_imports.size();
}

extern "C" int NativeSoldierTypes(const NativeSoldierType** out) {
    static std::vector<NativeSoldierType> s_types;
    s_types.clear();
    *out = nullptr;
    const std::string path = frontline::overlay::ContentReadPath("soldier-types.json");
    if (path.empty()) {
        return 0;
    }
    std::string error;
    if (!ReadSoldierTypes(path, s_types, error)) {
        std::fprintf(stderr, "frontline: soldier types %s: %s; none used\n", path.c_str(), error.c_str());
        s_types.clear();
        return 0;
    }
    *out = s_types.data();
    return (int)s_types.size();
}

extern "C" int NativeMaxActiveSoldiers(int mission, int stage, int levelValue) {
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

// The file the stage's lighting and stamp come from now: its variant's, if it has the
// one that's asked for, else the plain one.
static bool ReadLit(int mission, int stage, frontline::overlay::File& file) {
    using namespace frontline::overlay;
    const std::string variant = Variant();
    std::string path = variant.empty() ? "" : VariantReadPath(mission, stage, variant);
    if (path.empty()) {
        path = ReadPath(mission, stage);
    }
    std::string error;
    if (!path.empty() && !Read(path, file, error)) {
        std::fprintf(stderr, "frontline: overlay %s: %s; its lighting isn't used\n", path.c_str(), error.c_str());
        file = File();
        return false;
    }
    return !path.empty();
}

extern "C" int NativeOtherTime(int mission, int stage) {
    using frontline::overlay::VariantReadPath;
    return !VariantReadPath(mission, stage, "night").empty() ? NATIVE_TIME_NIGHT
           : !VariantReadPath(mission, stage, "day").empty() ? NATIVE_TIME_DAY
                                                             : NATIVE_TIME_ORIGINAL;
}

extern "C" const char* NativeTimeStamp(int mission, int stage) {
    static std::string s_stamp;
    frontline::overlay::File file;
    ReadLit(mission, stage, file);
    s_stamp = file.stamp;
    return s_stamp.empty() ? nullptr : s_stamp.c_str();
}

extern "C" void NativeLevelLightingFor(int mission, int stage, NativeLevelLighting* out) {
    frontline::overlay::File file;
    ReadLit(mission, stage, file);
    const frontline::overlay::Lighting& lighting = file.lighting;
    frontline::grade::ApplyForStage(mission, stage);
    frontline::sky::ApplyForStage(mission, stage);
    frontline::water::ApplyForStage(mission, stage);
    frontline::effects::Apply();
    const int flags = lighting.game.flags;
    frontline::render::SetLevelTints((flags & frontline::overlay::kLevelWorldTint) ? lighting.worldTint : nullptr,
                                 (flags & frontline::overlay::kLevelSkyTint) ? lighting.skyTint : nullptr,
                                 lighting.worldLift);
    frontline::render::PlanForLevel();
    *out = lighting.game;
    out->flags &= 0xFFFF;  // the game's flags only
}
