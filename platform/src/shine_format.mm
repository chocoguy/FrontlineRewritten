// The text of the shine file (shine_file.h), on its own so that tests/scenetest can
// check it.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "shine_file.h"

namespace frontline::shine {

const Field kFields[kNumFields] = {
    {"share", &Look::share}, {"rim", &Look::rim}, {"blur", &Look::blur}, {"cover", &Look::cover}, {"dark", &Look::dark},
};

namespace {

// Reads a field by its name, and adds its bit to `*fields`.
bool ReadLook(NSString* name, id value, Look& look, unsigned* fields) {
    for (int i = 0; i < kNumFields; i++) {
        if (std::strcmp(kFields[i].name, name.UTF8String) == 0) {
            float& to = look.*kFields[i].at;
            to = [value isKindOfClass:NSNumber.class] ? [(NSNumber*)value floatValue] : -1.0f;
            *fields |= 1u << i;
            return to >= 0.0f && to <= 1.0f;
        }
    }
    return false;
}

// Where the file says a name's object is: a dictionary doesn't keep them in order.
size_t PlaceOf(const std::string& text, const std::string& name) {
    const std::string quoted = "\"" + name + "\"";
    for (size_t at = text.find(quoted); at != std::string::npos; at = text.find(quoted, at + 1)) {
        const size_t next = text.find_first_not_of(" \t\r\n", at + quoted.size());
        if (next != std::string::npos && text[next] == ':') {
            return at;
        }
    }
    return std::string::npos;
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

std::string Quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += (unsigned char)c < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

std::string LookText(const Look& look, unsigned fields) {
    std::string out;
    for (int i = 0; i < kNumFields; i++) {
        if (fields >> i & 1) {
            out += std::string(out.empty() ? "" : ", ") + "\"" + kFields[i].name + "\": " + Number(look.*kFields[i].at);
        }
    }
    return out;
}

std::string AreasText(const char* name, const std::vector<Area>& areas) {
    std::string out;
    for (const Area& a : areas) {
        out += (out.empty() ? "[" : ", [") + Number(a.x0) + ", " + Number(a.y0) + ", " + Number(a.x1) + ", " + Number(a.y1) + "]";
    }
    return out.empty() ? out : std::string(", \"") + name + "\": [" + out + "]";
}

bool ReadAreas(id value, std::vector<Area>& areas) {
    if (![value isKindOfClass:NSArray.class]) {
        return false;
    }
    for (id item in (NSArray*)value) {
        if (![item isKindOfClass:NSArray.class] || ((NSArray*)item).count != 4) {
            return false;
        }
        float at[4];
        for (NSUInteger i = 0; i < 4; i++) {
            id n = ((NSArray*)item)[i];
            if (![n isKindOfClass:NSNumber.class]) {
                return false;
            }
            at[i] = [(NSNumber*)n floatValue];
        }
        if (!(at[0] >= 0.0f && at[0] < at[2] && at[2] <= 1.0f && at[1] >= 0.0f && at[1] < at[3] && at[3] <= 1.0f)) {
            return false;
        }
        areas.push_back({at[0], at[1], at[2], at[3]});
    }
    return true;
}

bool ReadTexture(NSDictionary* d, const File& file, Texture& texture, std::string& bad) {
    id kind = d[@"kind"];
    const auto found = [kind isKindOfClass:NSString.class] ? file.kinds.find([(NSString*)kind UTF8String]) : file.kinds.end();
    if (found == file.kinds.end()) {
        bad = "kind";
        return false;
    }
    texture.kind = found->first;
    texture.look = found->second;
    for (NSString* name in d) {
        id value = d[name];
        bool good;
        if ([name isEqualToString:@"kind"]) {
            good = true;
        } else if ([name isEqualToString:@"what"]) {
            good = [value isKindOfClass:NSString.class];
            texture.what = good ? [(NSString*)value UTF8String] : "";
        } else if ([name isEqualToString:@"areas"]) {
            good = ReadAreas(value, texture.areas);
        } else if ([name isEqualToString:@"always"]) {
            good = ReadAreas(value, texture.always);
        } else if ([name isEqualToString:@"only"]) {
            good = texture.gray = [value isEqual:@"gray"];
        } else {
            good = ReadLook(name, value, texture.look, &texture.own);
        }
        if (!good) {
            bad = name.UTF8String;
            return false;
        }
    }
    return true;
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
        for (NSString* part in @[ @"kinds", @"textures" ]) {
            id entries = root[part];
            if (entries != nil && ![entries isKindOfClass:NSDictionary.class]) {
                error = std::string("\"") + part.UTF8String + "\" isn't an object";
                return false;
            }
            for (NSString* key in (NSDictionary*)entries) {
                const std::string where = std::string(part.UTF8String) + " \"" + key.UTF8String + "\": ";
                id value = ((NSDictionary*)entries)[key];
                if (![value isKindOfClass:NSDictionary.class]) {
                    error = where + "not an object";
                    return false;
                }
                if ([part isEqualToString:@"kinds"]) {
                    Look look;
                    unsigned fields = 0;
                    for (NSString* name in (NSDictionary*)value) {
                        if (!ReadLook(name, ((NSDictionary*)value)[name], look, &fields)) {
                            error = where + "bad \"" + name.UTF8String + "\"";
                            return false;
                        }
                    }
                    file.kinds[key.UTF8String] = look;
                    file.kindOrder.push_back(key.UTF8String);
                    continue;
                }
                char* end;
                const uint64_t hash = std::strtoull(key.UTF8String, &end, 16);
                Texture texture;
                std::string bad;
                if (key.length != 16 || *end != 0) {
                    error = where + "not a texture's key";
                    return false;
                }
                if (!ReadTexture(value, file, texture, bad)) {
                    error = where + "bad \"" + bad + "\"";
                    return false;
                }
                file.textures[hash] = texture;
            }
        }
    }
    std::sort(file.kindOrder.begin(), file.kindOrder.end(), [&](const std::string& a, const std::string& b) {
        return PlaceOf(text, a) < PlaceOf(text, b);
    });
    // (All at once: there are hundreds of them.)
    std::vector<std::pair<size_t, uint64_t>> places;
    for (size_t at = text.find('"'); at != std::string::npos; at = text.find('"', at + 1)) {
        const std::string name = text.substr(at + 1, 17);
        char* end;
        const uint64_t hash = std::strtoull(name.c_str(), &end, 16);
        if (name.size() == 17 && end == name.c_str() + 16 && *end == '"' && file.textures.contains(hash)) {
            places.push_back({at, hash});
        }
    }
    for (size_t i = 0; i < places.size(); i++) {
        file.textures[places[i].second].order = (int)i;
    }
    return true;
}

std::string Format(const File& file) {
    std::string text = "{\n  \"format\": \"frontline-shine\",\n  \"version\": 1,\n  \"kinds\": {";
    for (size_t i = 0; i < file.kindOrder.size(); i++) {
        const Look& look = file.kinds.at(file.kindOrder[i]);
        text += std::string(i != 0 ? ",\n" : "\n") + "    " + Quoted(file.kindOrder[i]) + ": {" +
                LookText(look, (1u << kNumFields) - 1) + "}";
    }
    text += "\n  },\n  \"textures\": {";
    std::vector<std::pair<int, uint64_t>> order;
    for (const auto& [key, t] : file.textures) {
        order.push_back({t.order, key});
    }
    std::sort(order.begin(), order.end());
    for (size_t i = 0; i < order.size(); i++) {
        const Texture& t = file.textures.at(order[i].second);
        char key[24];
        std::snprintf(key, sizeof(key), "%016llx", (unsigned long long)order[i].second);
        text += std::string(i != 0 ? ",\n" : "\n") + "    \"" + key + "\": {";
        text += t.what.empty() ? "" : "\"what\": " + Quoted(t.what) + ", ";
        text += "\"kind\": " + Quoted(t.kind);
        text += t.own != 0 ? ", " + LookText(t.look, t.own) : "";
        text += t.gray ? ", \"only\": \"gray\"" : "";
        text += AreasText("areas", t.areas) + AreasText("always", t.always) + "}";
    }
    return text + "\n  }\n}\n";
}

void Resolve(const File& file, Texture& texture) {
    const auto kind = file.kinds.find(texture.kind);
    for (int i = 0; kind != file.kinds.end() && i < kNumFields; i++) {
        if ((texture.own >> i & 1) == 0) {
            texture.look.*kFields[i].at = kind->second.*kFields[i].at;
        }
    }
}

bool SameMask(const Texture& a, const Texture& b) {
    const auto same = [](const std::vector<Area>& x, const std::vector<Area>& y) {
        return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof(Area)) == 0);
    };
    return a.gray == b.gray && a.look.dark == b.look.dark && same(a.areas, b.areas) && same(a.always, b.always);
}

// Adds to a mask as much of each texel as an area covers.
static void Cover(const Area& a, std::vector<uint8_t>& mask, uint32_t width, uint32_t height) {
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            const float w = std::min(a.x1 * (float)width, (float)x + 1.0f) - std::max(a.x0 * (float)width, (float)x);
            const float h = std::min(a.y1 * (float)height, (float)y + 1.0f) - std::max(a.y0 * (float)height, (float)y);
            uint8_t& to = mask[(size_t)y * width + x];
            to = std::max(to, (uint8_t)(std::max(w, 0.0f) * std::max(h, 0.0f) * 255.0f + 0.5f));
        }
    }
}

std::vector<uint8_t> MaskOf(const Texture& texture, const uint8_t* rgba, uint32_t width, uint32_t height) {
    std::vector<uint8_t> mask((size_t)width * height, texture.areas.empty() ? 255 : 0);
    for (const Area& a : texture.areas) {
        Cover(a, mask, width, height);
    }
    for (size_t i = 0; texture.gray && i < mask.size(); i++) {
        const uint8_t* p = rgba + i * 4;
        const float most = (float)std::max({p[0], p[1], p[2]}), least = (float)std::min({p[0], p[1], p[2]});
        // (What's nearly black has no color to go by.)
        // (Wood is told from steel by being warm more than by how much color it has.)
        const float warm = ((float)p[0] - (float)p[2]) / std::max(most, 40.0f);
        const float colorful = std::max((most - least) / std::max(most, 40.0f) * 0.8f, warm * 1.7f);
        const float t = std::clamp((colorful - 0.18f) / 0.17f, 0.0f, 1.0f);
        mask[i] = (uint8_t)((float)mask[i] * (1.0f - t * t * (3.0f - 2.0f * t)) + 0.5f);
    }
    for (size_t i = 0; texture.look.dark < 1.0f && i < mask.size(); i++) {
        const uint8_t* p = rgba + i * 4;
        const float light = 0.3f * (float)p[0] + 0.59f * (float)p[1] + 0.11f * (float)p[2];
        const float t = std::clamp((light - 12.0f) / 60.0f, 0.0f, 1.0f);
        mask[i] = (uint8_t)((float)mask[i] * (texture.look.dark + (1.0f - texture.look.dark) * t) + 0.5f);
    }
    for (const Area& a : texture.always) {
        Cover(a, mask, width, height);
    }
    return mask;
}

}  // namespace frontline::shine
