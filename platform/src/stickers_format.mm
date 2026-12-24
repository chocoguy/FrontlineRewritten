// The text of the stickers' file (stickers_file.h) and who fits its rules, on
// their own so that tests/scenetest can check them.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstring>
#include <strings.h>

#include "frontline/ranks.h"
#include "stickers_file.h"

namespace frontline::stickers {
namespace {

const char* const kRanks[NATIVE_RANK_COUNT] = {"contractor", "grunt", "guard", "nco", "officer"};

bool Numbers(id value, float* out, NSUInteger count) {
    if (![value isKindOfClass:NSArray.class] || [(NSArray*)value count] != count) {
        return false;
    }
    for (NSUInteger i = 0; i < count; i++) {
        id n = ((NSArray*)value)[i];
        if (![n isKindOfClass:NSNumber.class]) {
            return false;
        }
        out[i] = [(NSNumber*)n floatValue];
    }
    return true;
}

bool Names(id value, std::vector<std::string>* out) {
    if (![value isKindOfClass:NSArray.class] || [(NSArray*)value count] == 0) {
        return false;
    }
    for (id n in (NSArray*)value) {
        if (![n isKindOfClass:NSString.class]) {
            return false;
        }
        out->push_back([(NSString*)n UTF8String]);
    }
    return true;
}

template <typename T>
int Find(const std::vector<T>& list, const std::string& name) {
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].name == name) {
            return (int)i;
        }
    }
    return -1;
}

NSArray* Sorted(NSDictionary* d) { return [d.allKeys sortedArrayUsingSelector:@selector(compare:)]; }

// Fields a body's own spot leaves out stay as they were.
bool ReadSpot(NSDictionary* d, bool whole, Spot* spot) {
    for (NSString* key in d) {
        id v = d[key];
        bool good = true;
        if ([key isEqualToString:@"joint"]) {
            good = [v isKindOfClass:NSString.class];
            spot->joint = good ? [(NSString*)v UTF8String] : "";
        } else if ([key isEqualToString:@"at"]) {
            good = Numbers(v, spot->at, 3);
        } else if ([key isEqualToString:@"face"]) {
            good = Numbers(v, spot->face, 3);
        } else if ([key isEqualToString:@"up"]) {
            good = Numbers(v, spot->up, 3);
        } else if ([key isEqualToString:@"depth"]) {
            good = Numbers(v, spot->depth, 2) && spot->depth[0] < spot->depth[1];
        } else if ([key isEqualToString:@"stretch"]) {
            good = [v isKindOfClass:NSNumber.class] && [(NSNumber*)v floatValue] > 0.0f;
            spot->stretch = good ? [(NSNumber*)v floatValue] : 1.0f;
        } else if ([key isEqualToString:@"mirror"]) {
            good = v == (id)kCFBooleanTrue || v == (id)kCFBooleanFalse;
            spot->mirror = v == (id)kCFBooleanTrue;
        } else if ([key isEqualToString:@"panel"]) {
            good = [v isKindOfClass:NSString.class];
            spot->panel = good ? [(NSString*)v UTF8String] : "";
        } else if ([key isEqualToString:@"cloth"]) {
            good = Numbers(v, spot->cloth, 4) && spot->cloth[0] < spot->cloth[2] && spot->cloth[1] < spot->cloth[3];
        } else {
            good = [key isEqualToString:@"note"] || (whole && [key isEqualToString:@"bodies"]);
        }
        if (!good) {
            return false;
        }
    }
    const float* f = spot->face;
    const float* u = spot->up;
    const float cross[3] = {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]};
    return !spot->joint.empty() && cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2] > 1e-6f;
}

// "BM22" and "BM22.dmf" are the same body.
bool SameBody(const std::string& name, const char* body) {
    const size_t length = strcspn(body, ".");
    return name.size() == length && strncasecmp(name.c_str(), body, length) == 0;
}

bool Read(NSDictionary* root, File& file, std::string& error) {
    if (![root isKindOfClass:NSDictionary.class] || ![root[@"format"] isEqual:@"frontline-stickers"] ||
        ![root[@"version"] isEqual:@1]) {
        error = "not a frontline-stickers file of version 1";
        return false;
    }
    NSDictionary *images = root[@"images"], *places = root[@"places"], *sets = root[@"sets"];
    NSArray* rules = root[@"rules"];
    if (![images isKindOfClass:NSDictionary.class] || ![places isKindOfClass:NSDictionary.class] ||
        ![sets isKindOfClass:NSDictionary.class] || ![rules isKindOfClass:NSArray.class] || images.count > 255 ||
        places.count > 255) {
        error = "\"images\", \"places\", \"sets\" or \"rules\" is missing or wrong";
        return false;
    }
    for (NSString* name in Sorted(images)) {
        id width = images[name];
        if (![width isKindOfClass:NSNumber.class] || [(NSNumber*)width floatValue] <= 0.0f) {
            error = std::string("image \"") + name.UTF8String + "\" has no width";
            return false;
        }
        file.images.push_back({name.UTF8String, [(NSNumber*)width floatValue]});
    }
    for (NSString* name in Sorted(places)) {
        NSDictionary* d = places[name];
        Place place;
        place.name = name.UTF8String;
        bool good = [d isKindOfClass:NSDictionary.class] && ReadSpot(d, true, &place.spot);
        NSDictionary* bodies = good ? d[@"bodies"] : nil;
        good = good && (bodies == nil || [bodies isKindOfClass:NSDictionary.class]);
        for (NSString* body in good && bodies != nil ? Sorted(bodies) : @[]) {
            Spot spot = place.spot;
            good = good && [bodies[body] isKindOfClass:NSDictionary.class] && ReadSpot(bodies[body], false, &spot);
            place.bodies.push_back({body.UTF8String, spot});
        }
        if (!good) {
            error = "place \"" + place.name + "\" is wrong";
            return false;
        }
        file.places.push_back(place);
    }
    for (NSString* name in Sorted(sets)) {
        Set set;
        set.name = name.UTF8String;
        if (![sets[name] isKindOfClass:NSArray.class]) {
            error = "set \"" + set.name + "\" isn't a list";
            return false;
        }
        for (id pair in (NSArray*)sets[name]) {
            std::vector<std::string> names;
            const bool two = Names(pair, &names) && names.size() == 2;
            const int image = two ? Find(file.images, names[0]) : -1, place = two ? Find(file.places, names[1]) : -1;
            if (image < 0 || place < 0) {
                error = "set \"" + set.name + "\" has something that isn't an image and a place";
                return false;
            }
            set.stickers.push_back(Sticker(image, place));
        }
        file.sets.push_back(set);
    }
    int number = 0;
    for (NSDictionary* d in rules) {
        const std::string where = "rule " + std::to_string(++number);
        if (![d isKindOfClass:NSDictionary.class]) {
            error = where + " is wrong";
            return false;
        }
        Rule rule;
        for (NSString* key in d) {
            id v = d[key];
            bool good = true;
            std::vector<std::string> names;
            if ([key isEqualToString:@"uniforms"]) {
                good = Names(v, &rule.uniforms);
            } else if ([key isEqualToString:@"bodies"]) {
                good = Names(v, &rule.bodies);
            } else if ([key isEqualToString:@"stages"]) {
                good = Names(v, &rule.stages);
            } else if ([key isEqualToString:@"ranks"]) {
                good = Names(v, &names);
                for (const std::string& n : names) {
                    const auto* at = std::find(std::begin(kRanks), std::end(kRanks), n);
                    good = good && at != std::end(kRanks);
                    rule.ranks |= good ? 1u << (at - std::begin(kRanks)) : 0;
                }
            } else if ([key isEqualToString:@"wear"]) {
                good = Names(v, &names);
                for (const std::string& n : names) {
                    const int set = Find(file.sets, n);
                    good = good && set >= 0;
                    rule.wear.push_back(set);
                }
            } else if ([key isEqualToString:@"group"]) {
                good = [v isKindOfClass:NSString.class];
                rule.group = good ? [(NSString*)v UTF8String] : "";
            } else {
                good = [key isEqualToString:@"note"];
            }
            if (!good) {
                error = where + ": bad \"" + key.UTF8String + "\"";
                return false;
            }
        }
        if (rule.wear.empty()) {
            error = where + " wears nothing";
            return false;
        }
        file.rules.push_back(rule);
    }
    return true;
}

bool Fits(const Rule& rule, const NativeStickerWearer& w) {
    auto any = [](const std::vector<std::string>& names, auto same) {
        return names.empty() || std::any_of(names.begin(), names.end(), same);
    };
    const std::string stage = std::to_string(w.mission) + "_" + std::to_string(w.stage);
    return any(rule.uniforms, [&](const std::string& n) { return w.uniform != nullptr && strcasecmp(n.c_str(), w.uniform) == 0; }) &&
           any(rule.bodies, [&](const std::string& n) { return w.body != nullptr && SameBody(n, w.body); }) &&
           any(rule.stages, [&](const std::string& n) { return n == stage; }) &&
           (rule.ranks == 0 || (w.rank >= 0 && w.rank < NATIVE_RANK_COUNT && (rule.ranks >> w.rank & 1) != 0));
}

}  // namespace

bool Parse(const std::string& text, File& file, std::string& error) {
    file = File();
    bool good = false;
    @autoreleasepool {
        NSError* failure = nil;
        NSData* data = [NSData dataWithBytes:text.data() length:text.size()];
        id root = [NSJSONSerialization JSONObjectWithData:data options:NSJSONReadingJSON5Allowed error:&failure];
        if (root == nil) {
            error = failure.localizedDescription.UTF8String;
        } else {
            good = Read(root, file, error);
        }
    }
    if (!good) {
        file = File();
    }
    return good;
}

int Wear(const File& file, int set, NativeSticker* out, int count, int max) {
    for (NativeSticker s : file.sets[(size_t)set].stickers) {
        if (count < max && std::find(out, out + count, s) == out + count) {
            out[count++] = s;
        }
    }
    return count;
}

std::vector<int> RuleSets(const File& file, const NativeStickerWearer& wearer) {
    std::vector<int> sets;
    std::vector<const std::string*> groups;
    for (const Rule& rule : file.rules) {
        const bool taken = !rule.group.empty() && std::any_of(groups.begin(), groups.end(), [&](const std::string* g) {
            return *g == rule.group;
        });
        if (taken || !Fits(rule, wearer)) {
            continue;
        }
        groups.push_back(&rule.group);
        sets.insert(sets.end(), rule.wear.begin(), rule.wear.end());
    }
    return sets;
}

int Worn(const File& file, const NativeStickerWearer& wearer, NativeSticker* out, int max) {
    int count = 0;
    for (int set : RuleSets(file, wearer)) {
        count = Wear(file, set, out, count, max);
    }
    return count;
}

int SetNamed(const File& file, const std::string& name) { return Find(file.sets, name); }

const Spot* SpotOn(const File& file, int place, const char* body) {
    if (place < 0 || place >= (int)file.places.size()) {
        return nullptr;
    }
    const Place& p = file.places[(size_t)place];
    for (const auto& own : p.bodies) {
        if (body != nullptr && SameBody(own.first, body)) {
            return &own.second;
        }
    }
    return &p.spot;
}

}  // namespace frontline::stickers
