// The skies' file: see sky_file.h.

#include "sky_file.h"

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "grade.h"
#include "overlay.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::sky {

const Field kFields[kNumFields] = {
    {"sun", 3, [](render::Sky& s) { return s.sun; }},
    {"sunColor", 3, [](render::Sky& s) { return s.sunColor; }},
    {"glow", 1, [](render::Sky& s) { return &s.glow; }},
    {"disk", 1, [](render::Sky& s) { return &s.disk; }},
    {"moon", 1, [](render::Sky& s) { return &s.moon; }},
    {"zenith", 3, [](render::Sky& s) { return s.zenith; }},
    {"horizon", 3, [](render::Sky& s) { return s.horizon; }},
    {"ambientTop", 3, [](render::Sky& s) { return s.ambientTop; }},
    {"ambientBottom", 3, [](render::Sky& s) { return s.ambientBottom; }},
    {"cover", 1, [](render::Sky& s) { return &s.cover; }},
    {"density", 1, [](render::Sky& s) { return &s.density; }},
    {"wear", 1, [](render::Sky& s) { return &s.wear; }},
    {"base", 1, [](render::Sky& s) { return &s.base; }},
    {"top", 1, [](render::Sky& s) { return &s.top; }},
    {"scale", 1, [](render::Sky& s) { return &s.scale; }},
    {"haze", 1, [](render::Sky& s) { return &s.haze; }},
    {"highCloud", 1, [](render::Sky& s) { return &s.highCloud; }},
    {"stars", 1, [](render::Sky& s) { return &s.stars; }},
    {"exposure", 1, [](render::Sky& s) { return &s.exposure; }},
    {"blend", 2, [](render::Sky& s) { return s.blend; }},
    {"seed", 1, [](render::Sky& s) { return &s.seed; }},
    {"over", 1, [](render::Sky& s) { return &s.over; }},
    {"land", 3, [](render::Sky& s) { return s.land; }},
};
static_assert(kNumFields <= 32);

namespace {

constexpr const char* kFileName = "sky.json";

bool ReadFields(NSDictionary* d, Entry& entry, const std::string& where, std::string& error) {
    for (NSString* name in d) {
        unsigned bit = 1;
        const Field* field = nullptr;
        for (const Field& f : kFields) {
            if (std::strcmp(f.name, name.UTF8String) == 0) {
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

// A number as short as it can be and still the one.
std::string Number(float v) {
    char text[32];
    for (int digits = 3; digits <= 9; digits++) {
        std::snprintf(text, sizeof(text), "%.*g", digits, (double)v);
        if (std::strtof(text, nullptr) == v) {
            break;
        }
    }
    return text;
}

// An object's fields, a few to a line, as wide as `indent` leaves of 100.
std::string FieldsText(const render::Sky& values, unsigned fields, const std::string& indent) {
    std::string out, line;
    render::Sky sky = values;
    for (int i = 0; i < kNumFields; i++) {
        if ((fields >> i & 1) == 0) {
            continue;
        }
        const Field& f = kFields[i];
        std::string item = std::string("\"") + f.name + "\": ";
        for (int c = 0; c < f.count; c++) {
            item += (f.count > 1 ? c == 0 ? "[" : ", " : "") + Number(f.at(sky)[c]);
        }
        item += f.count > 1 ? "]" : "";
        if (!line.empty() && indent.size() + line.size() + item.size() > 96) {
            out += indent + line + ",\n";
            line.clear();
        }
        line += (line.empty() ? "" : ", ") + item;
    }
    return line.empty() ? out : out + indent + line + "\n";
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

bool Write(const File& file, std::string& error) {
    const std::string path = overlay::ContentWritePath(kFileName);
    if (path.empty()) {
        error = "this build can't save content";
        return false;
    }
    const Entry nothing;
    unsigned fields = 0;
    render::Sky fallback = file.fallback, plain = nothing.values;
    for (int i = 0; i < kNumFields; i++) {
        const Field& f = kFields[i];
        if (std::memcmp(f.at(fallback), f.at(plain), sizeof(float) * (size_t)f.count) != 0) {
            fields |= 1u << i;
        }
    }
    std::string text = "{\n  \"format\": \"frontline-sky\",\n  \"version\": 1,\n  \"default\": {";
    text += fields != 0 ? "\n" + FieldsText(fallback, fields, "    ") + "  }" : "}";
    text += ",\n  \"stages\": {";
    bool first = true;
    for (const auto& [key, e] : file.stages) {
        text += std::string(first ? "\n" : ",\n") + "    \"" + key + "\": ";
        text += !e.same.empty() ? "\"" + e.same + "\"" : "{\n" + FieldsText(e.values, e.fields, "      ") + "    }";
        first = false;
    }
    text += "\n  }\n}\n";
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

Entry* EntryFor(File& file, const std::string& key, std::string* from) {
    auto found = file.stages.find(key);
    if (found == file.stages.end()) {
        found = file.stages.find(key.substr(0, key.find('.')));
    }
    if (found != file.stages.end() && !found->second.same.empty()) {
        found = file.stages.find(found->second.same);  // ("original" is no stage)
    }
    if (found == file.stages.end() || !found->second.same.empty()) {
        return nullptr;
    }
    *from = found->first;
    return &found->second;
}

render::Sky SkyOf(const File& file, const Entry& entry) {
    render::Sky sky = file.fallback, values = entry.values;
    for (int i = 0; i < kNumFields; i++) {
        const Field& f = kFields[i];
        for (int c = 0; (entry.fields >> i & 1) != 0 && c < f.count; c++) {
            f.at(sky)[c] = f.at(values)[c];
        }
    }
    return sky;
}

bool Resolve(const File& file, int mission, int stage, render::Sky* out) {
    std::string from;
    const Entry* entry = EntryFor(const_cast<File&>(file), grade::StageKey(mission, stage), &from);
    if (entry != nullptr) {
        *out = SkyOf(file, *entry);
    }
    return entry != nullptr;
}

void ApplyForStage(int mission, int stage) {
    const std::string key = grade::StageKey(mission, stage);
    render::Sky sky;
    bool drawn = false;
    // (At another time of day than the disc's the disc has no sky to go back to.)
    if (RealisticSky() || !overlay::Variant().empty()) {
        File file;
        std::string error;
        if (!Read(file, error)) {
            std::fprintf(stderr, "frontline: sky: %s\n", error.c_str());
        } else if (RealisticSky() || file.stages.count(key) != 0) {
            drawn = Resolve(file, mission, stage, &sky);
        }
    }
    std::fprintf(stderr, "frontline: sky %s: %s\n", key.c_str(), drawn ? "drawn by the GPU" : "original");
    render::SetSky(drawn ? &sky : nullptr, key.c_str());
}

}  // namespace frontline::sky
