// The text of the water's file (water_file.h), on its own so that
// tests/scenetest can check it.

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "frontline/scene.h"
#include "water_file.h"

namespace frontline::water {

const Field kFields[kNumFields] = {
    {"level", 1, [](render::Water& w) { return &w.level; }},
    {"tolerance", 1, [](render::Water& w) { return &w.tolerance; }},
    {"reach", 1, [](render::Water& w) { return &w.reach; }},
    {"slope", 1, [](render::Water& w) { return &w.slope; }},
    {"height", 1, [](render::Water& w) { return &w.sea.height; }},
    {"length", 1, [](render::Water& w) { return &w.sea.length; }},
    {"wind", 1, [](render::Water& w) { return &w.sea.wind; }},
    {"chop", 1, [](render::Water& w) { return &w.sea.chop; }},
    {"ripples", 1, [](render::Water& w) { return &w.sea.ripples; }},
    {"whitecaps", 1, [](render::Water& w) { return &w.whitecaps; }},
    {"reflect", 1, [](render::Water& w) { return &w.reflect; }},
    {"around", 1, [](render::Water& w) { return &w.around; }},
    {"mirrored", 1, [](render::Water& w) { return &w.mirrored; }},
    {"murk", 1, [](render::Water& w) { return &w.murk; }},
    {"surf", 1, [](render::Water& w) { return &w.surf; }},
    {"surfLength", 1, [](render::Water& w) { return &w.surfLength; }},
    {"wash", 1, [](render::Water& w) { return &w.wash; }},
    {"shallow", 3, [](render::Water& w) { return w.shallow; }},
    {"deep", 3, [](render::Water& w) { return w.deep; }},
    {"crest", 3, [](render::Water& w) { return w.crest; }},
    {"foam", 3, [](render::Water& w) { return w.foam; }},
};
static_assert(kNumFields <= 32);

std::string MaterialName(render::WaterMaterial m) {
    const int compartment = (int)(m >> 20) - 1;
    char text[48];
    std::snprintf(text, sizeof(text), "%s %u", (m >> 16 & 1) != 0 ? "alpha" : "opaque", m & 0xFFFF);
    return (compartment >= 0 ? std::to_string(compartment) + ": " : "") + text;
}

namespace {

// "opaque 167", "13: alpha 0".
bool MaterialNamed(const char* name, render::WaterMaterial* out) {
    int compartment = -1, number = -1, used = 0;
    if (std::sscanf(name, "%d: %n", &compartment, &used) != 1 || used == 0) {
        compartment = -1;
        used = 0;
    } else if (compartment < 0) {
        return false;
    }
    char kind[8], rest;
    if (std::sscanf(name + used, "%7s %d%c", kind, &number, &rest) != 2 || number < 0) {
        return false;
    }
    const bool alpha = std::strcmp(kind, "alpha") == 0;
    *out = NATIVE_WATER_MATERIAL(compartment, alpha, number);
    return alpha || std::strcmp(kind, "opaque") == 0;
}

bool ReadList(NSString* name, id value, render::Water& water) {
    if (![value isKindOfClass:NSArray.class]) {
        return false;
    }
    const bool materials = [name isEqualToString:@"materials"], area = [name isEqualToString:@"area"];
    const bool also = [name isEqualToString:@"also"];
    std::vector<std::string>& meshes = [name isEqualToString:@"calm"] ? water.calm : water.hide;
    for (id item in (NSArray*)value) {
        if (also) {
            if (![item isKindOfClass:NSNumber.class]) {
                return false;
            }
            water.also.push_back([(NSNumber*)item floatValue]);
            continue;
        }
        if (area) {
            float box[4];
            if (![item isKindOfClass:NSArray.class] || ((NSArray*)item).count != 4) {
                return false;
            }
            for (NSUInteger i = 0; i < 4; i++) {
                id n = ((NSArray*)item)[i];
                if (![n isKindOfClass:NSNumber.class]) {
                    return false;
                }
                box[i] = [(NSNumber*)n floatValue];
            }
            water.area.push_back({box[0], box[1], box[2], box[3]});
            continue;
        }
        if (![item isKindOfClass:NSString.class]) {
            return false;
        }
        const char* text = [(NSString*)item UTF8String];
        if (!materials) {
            meshes.push_back(text);
            continue;
        }
        render::WaterMaterial m;
        if (!MaterialNamed(text, &m)) {
            return false;
        }
        water.materials.push_back(m);
    }
    return true;
}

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
        bool good;
        if (field == nullptr) {
            good = [@[ @"materials", @"hide", @"calm", @"area", @"also" ] containsObject:name] && ReadList(name, value, entry.values);
        } else {
            NSArray* numbers = [value isKindOfClass:NSArray.class] ? value : @[ value ];
            good = (int)numbers.count == field->count;
            for (id n in numbers) {
                good = good && [n isKindOfClass:NSNumber.class];
            }
            for (int i = 0; good && i < field->count; i++) {
                field->at(entry.values)[i] = [(NSNumber*)numbers[(NSUInteger)i] floatValue];
            }
            entry.fields |= bit;
        }
        if (!good) {
            error = where + ": bad \"" + name.UTF8String + "\"";
            return false;
        }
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

template <typename T, typename F>
std::string List(const char* name, const std::vector<T>& items, F text) {
    std::string out = std::string("\"") + name + "\": [";
    for (size_t i = 0; i < items.size(); i++) {
        out += (i != 0 ? ", " : "") + text(items[i]);
    }
    return out + "]";
}

// An object's fields, a few to a line, as wide as `indent` leaves of 100.
std::string FieldsText(const render::Water& values, unsigned fields, const std::string& indent) {
    std::vector<std::string> items;
    render::Water water = values;
    const auto quoted = [](const std::string& s) { return "\"" + s + "\""; };
    if (!water.materials.empty()) {
        items.push_back(List("materials", water.materials, [&](render::WaterMaterial m) { return quoted(MaterialName(m)); }));
    }
    if (!water.hide.empty()) {
        items.push_back(List("hide", water.hide, quoted));
    }
    if (!water.calm.empty()) {
        items.push_back(List("calm", water.calm, quoted));
    }
    if (!water.area.empty()) {
        items.push_back(List("area", water.area, [](const render::WaterBox& b) {
            return "[" + Number(b.x0) + ", " + Number(b.y0) + ", " + Number(b.x1) + ", " + Number(b.y1) + "]";
        }));
    }
    if (!water.also.empty()) {
        items.push_back(List("also", water.also, Number));
    }
    for (int i = 0; i < kNumFields; i++) {
        if ((fields >> i & 1) == 0) {
            continue;
        }
        const Field& f = kFields[i];
        std::string item = std::string("\"") + f.name + "\": ";
        for (int c = 0; c < f.count; c++) {
            item += (f.count > 1 ? c == 0 ? "[" : ", " : "") + Number(f.at(water)[c]);
        }
        items.push_back(item + (f.count > 1 ? "]" : ""));
    }
    std::string out, line;
    for (const std::string& item : items) {
        if (!line.empty() && indent.size() + line.size() + item.size() > 96) {
            out += indent + line + ",\n";
            line.clear();
        }
        line += (line.empty() ? "" : ", ") + item;
    }
    return line.empty() ? out : out + indent + line + "\n";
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

std::string Format(const File& file) {
    render::Water fallback = file.fallback, plain;
    unsigned fields = 0;
    for (int i = 0; i < kNumFields; i++) {
        const Field& f = kFields[i];
        if (std::memcmp(f.at(fallback), f.at(plain), sizeof(float) * (size_t)f.count) != 0) {
            fields |= 1u << i;
        }
    }
    std::string text = "{\n  \"format\": \"frontline-water\",\n  \"version\": 1,\n  \"default\": {";
    text += fields != 0 ? "\n" + FieldsText(fallback, fields, "    ") + "  }" : "}";
    text += ",\n  \"stages\": {";
    bool first = true;
    for (const auto& [key, e] : file.stages) {
        text += std::string(first ? "\n" : ",\n") + "    \"" + key + "\": ";
        text += !e.same.empty() ? "\"" + e.same + "\"" : "{\n" + FieldsText(e.values, e.fields, "      ") + "    }";
        first = false;
    }
    return text + "\n  }\n}\n";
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

render::Water WaterOf(const File& file, const Entry& entry) {
    render::Water water = file.fallback, values = entry.values;
    water.materials = values.materials;
    water.hide = values.hide;
    water.calm = values.calm;
    water.area = values.area;
    water.also = values.also;
    for (int i = 0; i < kNumFields; i++) {
        const Field& f = kFields[i];
        for (int c = 0; (entry.fields >> i & 1) != 0 && c < f.count; c++) {
            f.at(water)[c] = f.at(values)[c];
        }
    }
    return water;
}

}  // namespace frontline::water
