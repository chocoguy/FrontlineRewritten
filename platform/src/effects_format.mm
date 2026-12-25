// The text of the effects' file (effects_file.h), on its own so that
// tests/scenetest can check it.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "effects_file.h"

namespace frontline::effects {

const Field<render::EffectLook> kFields[kNumFields] = {
    {"size", 1, [](render::EffectLook& l) { return &l.size; }},
    {"light", 1, [](render::EffectLook& l) { return &l.light; }},
    {"cover", 1, [](render::EffectLook& l) { return &l.cover; }},
    {"tint", 3, [](render::EffectLook& l) { return l.tint; }},
    {"ground", 1, [](render::EffectLook& l) { return &l.ground; }},
    {"share", 1, [](render::EffectLook& l) { return &l.share; }},
    {"most", 1, [](render::EffectLook& l) { return &l.most; }},
    {"burst", 1, [](render::EffectLook& l) { return &l.burst; }},
    {"frames", 1, [](render::EffectLook& l) { return &l.frames; }},
    {"flash", 1, [](render::EffectLook& l) { return &l.flash; }},
    {"spray", 1, [](render::EffectLook& l) { return &l.spray; }},
    {"own", 1, [](render::EffectLook& l) { return &l.own; }},
    {"over", 1, [](render::EffectLook& l) { return &l.over; }},
};

const Field<render::FlashLook> kFlashFields[kNumFlashFields] = {
    {"size", 1, [](render::FlashLook& l) { return &l.size; }},
    {"world", 1, [](render::FlashLook& l) { return &l.world; }},
    {"jet", 1, [](render::FlashLook& l) { return &l.jet; }},
    {"frames", 1, [](render::FlashLook& l) { return &l.frames; }},
    {"ahead", 1, [](render::FlashLook& l) { return &l.ahead; }},
    {"vary", 1, [](render::FlashLook& l) { return &l.vary; }},
    {"core", 1, [](render::FlashLook& l) { return &l.core; }},
    {"ball", 1, [](render::FlashLook& l) { return &l.ball; }},
    {"tongues", 1, [](render::FlashLook& l) { return &l.tongues; }},
    {"reach", 1, [](render::FlashLook& l) { return &l.reach; }},
    {"light", 1, [](render::FlashLook& l) { return &l.light; }},
    {"smoke", 1, [](render::FlashLook& l) { return &l.smoke; }},
    {"over", 1, [](render::FlashLook& l) { return &l.over; }},
    {"tint", 3, [](render::FlashLook& l) { return l.tint; }},
};

const char* const kKindNames[render::kNumEffectKinds] = {"flash", "fireball", "flame", "smoke", "puff",
                                                         "dirt",  "splash",   "chunks"};

namespace {

bool ReadKind(id value, render::EffectKind* kind) {
    if (![value isKindOfClass:NSString.class]) {
        return false;
    }
    const char* const* end = std::end(kKindNames);
    const char* const* found = std::find_if(
        kKindNames, end, [&](const char* name) { return std::strcmp(name, [(NSString*)value UTF8String]) == 0; });
    *kind = (render::EffectKind)(found - kKindNames);
    return found != end;
}

template <typename Look>
bool ReadField(const Field<Look>& field, id value, Look& look) {
    NSArray* numbers = [value isKindOfClass:NSArray.class] ? value : @[ value ];
    if ((int)numbers.count != field.count) {
        return false;
    }
    for (int i = 0; i < field.count; i++) {
        id n = numbers[(NSUInteger)i];
        if (![n isKindOfClass:NSNumber.class]) {
            return false;
        }
        field.at(look)[i] = [(NSNumber*)n floatValue];
    }
    return true;
}

// Every field of `d` but `other`, which isn't a number's.
template <typename Look, int N>
bool ReadFields(NSDictionary* d, const Field<Look> (&fields)[N], NSString* other, Look& look, const std::string& where,
                std::string& error) {
    for (NSString* name in d) {
        if ([name isEqualToString:other]) {
            continue;
        }
        const Field<Look>* field = std::find_if(std::begin(fields), std::end(fields), [&](const Field<Look>& f) {
            return std::strcmp(f.name, name.UTF8String) == 0;
        });
        if (field == std::end(fields) || !ReadField(*field, d[name], look)) {
            error = where + ": bad \"" + name.UTF8String + "\"";
            return false;
        }
    }
    return true;
}

bool ReadLook(NSDictionary* d, render::EffectLook& look, const std::string& where, std::string& error) {
    if (!ReadKind(d[@"look"], &look.kind)) {
        error = where + ": no \"look\", or not one there is";
        return false;
    }
    return ReadFields(d, kFields, @"look", look, where, error);
}

bool ReadFlash(NSDictionary* d, render::FlashLook& look, const std::string& where, std::string& error) {
    id guns = d[@"guns"];
    bool good = guns == nil || ([guns isKindOfClass:NSArray.class] && ((NSArray*)guns).count != 0);
    for (id gun in good ? (NSArray*)guns : nil) {
        good = good && [gun isKindOfClass:NSNumber.class];
        look.guns.push_back(good ? [(NSNumber*)gun intValue] : 0);
    }
    if (!good) {
        error = where + ": \"guns\" isn't a list of weapon types";
        return false;
    }
    return ReadFields(d, kFlashFields, @"guns", look, where, error);
}

// `root`'s object called `name`, empty if there's none; nil if it isn't one.
NSDictionary* ObjectIn(NSDictionary* root, NSString* name, std::string& error) {
    id value = root[name];
    if (value != nil && ![value isKindOfClass:NSDictionary.class]) {
        error = std::string("\"") + name.UTF8String + "\" isn't an object";
        return nil;
    }
    return value != nil ? value : @{};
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

// `first`, and the fields that aren't as they'd be without being named.
template <typename Look, int N>
std::string LookText(std::string first, const Field<Look> (&fields)[N], Look look) {
    Look plain;
    std::string out = "{ " + first;
    for (const Field<Look>& f : fields) {
        if (std::equal(f.at(look), f.at(look) + f.count, f.at(plain))) {
            continue;
        }
        out += std::string(out.size() > 2 ? ", \"" : "\"") + f.name + "\": ";
        for (int c = 0; c < f.count; c++) {
            out += (f.count > 1 ? c == 0 ? "[" : ", " : "") + Number(f.at(look)[c]);
        }
        out += f.count > 1 ? "]" : "";
    }
    return out + " }";
}

}  // namespace

bool Parse(const std::string& text, File& file, std::string& error) {
    file = File();
    @autoreleasepool {
        NSData* data = [NSData dataWithBytes:text.data() length:text.size()];
        NSError* jsonError = nil;
        id root = [NSJSONSerialization JSONObjectWithData:data options:0 error:&jsonError];
        if (![root isKindOfClass:NSDictionary.class]) {
            error = jsonError != nil ? jsonError.localizedDescription.UTF8String : "not a JSON object";
            return false;
        }
        NSDictionary* effects = ObjectIn(root, @"effects", error);
        NSDictionary* flashes = ObjectIn(root, @"flashes", error);
        if (effects == nil || flashes == nil) {
            return false;
        }
        for (NSString* key in flashes) {
            const std::string where = std::string("flash ") + key.UTF8String;
            id value = flashes[key];
            if (![value isKindOfClass:NSDictionary.class]) {
                error = where + ": not an object";
                return false;
            }
            if (!ReadFlash(value, file.flashes[key.UTF8String], where, error)) {
                return false;
            }
        }
        for (NSString* key in effects) {
            id value = effects[key];
            const std::string where = std::string("effect ") + key.UTF8String;
            Entry e;
            if ([value isKindOfClass:NSString.class]) {
                e.same = [(NSString*)value UTF8String];
            } else if (![value isKindOfClass:NSDictionary.class]) {
                error = where + ": not an effect's name or an object";
                return false;
            } else if (!ReadLook(value, e.look, where, error)) {
                return false;
            }
            file.effects[key.UTF8String] = e;
        }
    }
    for (const auto& [name, e] : file.effects) {
        const auto other = file.effects.find(e.same);
        if (!e.same.empty() && (other == file.effects.end() || !other->second.same.empty())) {
            error = "effect " + name + ": \"" + e.same + "\" has no look of its own";
            return false;
        }
    }
    return true;
}

std::string Format(const File& file) {
    std::string text = "{\n  \"format\": \"frontline-effects\",\n  \"version\": 1,\n  \"effects\": {";
    bool first = true;
    for (const auto& [name, e] : file.effects) {
        text += std::string(first ? "\n" : ",\n") + "    \"" + name + "\": ";
        text += !e.same.empty() ? "\"" + e.same + "\""
                                : LookText(std::string("\"look\": \"") + kKindNames[(int)e.look.kind] + "\"", kFields, e.look);
        first = false;
    }
    text += std::string(first ? "}" : "\n  }") + ",\n  \"flashes\": {";
    first = true;
    for (const auto& [name, look] : file.flashes) {
        std::string guns;
        for (const int gun : look.guns) {
            guns += (guns.empty() ? "\"guns\": [" : ", ") + std::to_string(gun);
        }
        text += std::string(first ? "\n" : ",\n") + "    \"" + name + "\": ";
        text += LookText(guns.empty() ? guns : guns + "]", kFlashFields, look);
        first = false;
    }
    return text + (first ? "}\n}\n" : "\n  }\n}\n");
}

render::EffectLooks LooksOf(const File& file) {
    render::EffectLooks looks;
    for (const auto& [name, e] : file.effects) {
        looks[render::EffectId(name.c_str())] = e.same.empty() ? e.look : file.effects.at(e.same).look;
    }
    return looks;
}

std::vector<render::FlashLook> FlashesOf(const File& file) {
    std::vector<render::FlashLook> looks;
    for (const auto& [name, look] : file.flashes) {
        looks.push_back(look);
    }
    return looks;
}

}  // namespace frontline::effects
