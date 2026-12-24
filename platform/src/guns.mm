// The player's guns by stage (frontline/guns.h): content/levels/guns.json, kept with
// the level overlays (overlay.h says where they're read from). Read again as each
// stage loads. What each field is for is in content/levels/README.md.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "guns_file.h"
#include "overlay.h"

namespace frontline::guns {
namespace {

std::mutex g_mutex;  // (the editor's are changed on the display thread)
std::vector<NativeCrate> g_crates;
unsigned g_version = 1;

}  // namespace

std::vector<NativeCrate> Crates() {
    const std::lock_guard<std::mutex> lock(g_mutex);
    return g_crates;
}

void SetCrates(const std::vector<NativeCrate>& crates) {
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_crates = crates;
    g_version++;
}

bool SaveCrates(int mission, int stage, const std::vector<NativeCrate>& crates, std::string& error) {
    const std::string from = overlay::ContentReadPath("guns.json"), to = overlay::ContentWritePath("guns.json");
    if (from.empty() || to.empty()) {
        error = from.empty() ? "there's no guns.json" : "this build can't save content";
        return false;
    }
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(from.c_str())];
        const std::string text = data != nil ? std::string(static_cast<const char*>(data.bytes), data.length) : "";
        const std::string now = WithCrates(text, mission, stage, crates);
        NSData* out = [NSData dataWithBytes:now.data() length:now.size()];
        if (now.empty() || [NSJSONSerialization JSONObjectWithData:out options:0 error:nil] == nil) {
            error = "guns.json isn't laid out as this can change it: it's as it was";
            return false;
        }
        NSError* failure = nil;
        if (![out writeToFile:@(to.c_str()) options:NSDataWritingAtomic error:&failure]) {
            error = failure != nil ? failure.localizedDescription.UTF8String : "can't write " + to;
            return false;
        }
    }
    return true;
}

}  // namespace frontline::guns

namespace {

bool Int(id value, int* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value intValue];
    return true;
}

// A list of numbers, of at most `most`. One left out is an empty one.
bool Ints(id value, int* out, int* count, int most) {
    *count = 0;
    if (value == nil) {
        return true;
    }
    if (![value isKindOfClass:NSArray.class] || [(NSArray*)value count] > (NSUInteger)most) {
        return false;
    }
    for (id number in (NSArray*)value) {
        if (!Int(number, &out[*count])) {
            return false;
        }
        (*count)++;
    }
    return true;
}

// {"<type>": number}: the ones there, nulls left as they were.
bool ByType(id value, int* out) {
    if (![value isKindOfClass:NSDictionary.class]) {
        return false;
    }
    for (NSString* key in (NSDictionary*)value) {
        const int type = key.intValue;
        id number = value[key];
        if (type < 0 || type >= NATIVE_MAX_GUN_TYPES || (number != NSNull.null && !Int(number, &out[type]))) {
            return false;
        }
    }
    return true;
}

// The stage that lends a gun: its "donors" entry.
bool Donor(NSDictionary* root, int type, NativeBorrowedGun* out) {
    NSDictionary* donors = root[@"donors"];
    id donor = [donors isKindOfClass:NSDictionary.class] ? donors[@(std::to_string(type).c_str())] : nil;
    out->type = type;
    return [donor isKindOfClass:NSString.class] &&
           std::sscanf([(NSString*)donor UTF8String], "%d_%d", &out->mission, &out->stage) == 2;
}

// A list of weapon types, each with its stage in "donors".
const char* Donated(NSDictionary* root, id value, NativeBorrowedGun* out, int* count) {
    int types[NATIVE_MAX_BORROWED];
    if (!Ints(value, types, count, NATIVE_MAX_BORROWED)) {
        return "\"borrow\" or \"looks\" isn't a list of weapon types";
    }
    for (int i = 0; i < *count; i++) {
        if (!Donor(root, types[i], &out[i])) {
            return "a gun in \"borrow\" or \"looks\" has no stage in \"donors\"";
        }
    }
    return nullptr;
}

const char* Crates(id list, std::vector<NativeCrate>& out) {
    if (list == nil) {
        return nullptr;
    }
    if (![list isKindOfClass:NSArray.class] || [(NSArray*)list count] > NATIVE_MAX_CRATES) {
        return "\"crates\" isn't a list, or a longer one than there's room for";
    }
    for (id entry in (NSArray*)list) {
        NativeCrate crate = {};
        id at = [entry isKindOfClass:NSDictionary.class] ? entry[@"at"] : nil;
        id yaw = at != nil ? entry[@"yaw"] : nil;
        if (![at isKindOfClass:NSArray.class] || [(NSArray*)at count] != 3 || ![yaw isKindOfClass:NSNumber.class]) {
            return "a crate has no \"at\" of three numbers, or no \"yaw\"";
        }
        for (NSUInteger i = 0; i < 3; i++) {
            if (![at[i] isKindOfClass:NSNumber.class]) {
                return "a crate's \"at\" isn't numbers";
            }
            crate.at[i] = [(NSNumber*)at[i] floatValue];
        }
        crate.yaw = [(NSNumber*)yaw floatValue];
        out.push_back(crate);
    }
    return nullptr;
}

const char* Parse(id root, const char* key, NativeStageGuns* guns, std::vector<NativeCrate>& crates) {
    if (![root isKindOfClass:NSDictionary.class]) {
        return "not a JSON object";
    }
    int version = 0;
    if (![root[@"format"] isEqual:@"frontline-guns"] || !Int(root[@"version"], &version) || version != 1) {
        return "not a frontline-guns file, version 1";
    }
    NSDictionary* stages = root[@"stages"];
    NSDictionary* stage = [stages isKindOfClass:NSDictionary.class] ? stages[@(key)] : nil;
    if (![stage isKindOfClass:NSDictionary.class]) {
        return "the stage isn't in it";
    }
    std::fill(std::begin(guns->enemyGuns), std::end(guns->enemyGuns), -1);
    if (!ByType(root[@"enemyGuns"], guns->enemyGuns)) {
        return "\"enemyGuns\" isn't guns by weapon type";
    }
    if (!ByType(root[@"rounds"], guns->rounds) || !ByType(root[@"most"], guns->most)) {
        return "\"rounds\" or \"most\" isn't rounds by weapon type";
    }
    if (!Ints(stage[@"unlocks"], guns->unlocks, &guns->numUnlocks, NATIVE_MAX_UNLOCKS)) {
        return "\"unlocks\" isn't a list of weapon types";
    }
    for (int type = 0; type < NATIVE_MAX_GUN_TYPES; type++) {
        Donor(root, type, &guns->donors[type]);
    }
    if (const char* why = Donated(root, stage[@"borrow"], guns->borrowed, &guns->numBorrowed)) {
        return why;
    }
    if (const char* why = Donated(root, stage[@"looks"], guns->looks, &guns->numLooks)) {
        return why;
    }
    if (const char* why = Crates(stage[@"crates"], crates)) {
        return why;
    }
    guns->story = [stage[@"story"] isEqual:@YES];
    if (!Ints(stage[@"start"], guns->start, &guns->numStart, NATIVE_GUN_SLOTS)) {
        return "\"start\" isn't one or two weapon types";
    }
    if (!Ints(stage[@"skip"], guns->skipped, &guns->numSkipped, NATIVE_MAX_SKIPPED)) {
        return "\"skip\" isn't a list of records";
    }
    if (id least = stage[@"least"]) {
        if (![least isKindOfClass:NSDictionary.class] || [(NSDictionary*)least count] > NATIVE_MAX_LEAST) {
            return "\"least\" isn't rounds by weapon type";
        }
        for (NSString* type in (NSDictionary*)least) {
            NativeGunRounds& gun = guns->least[guns->numLeast++];
            gun.type = type.intValue;
            if (!Int(least[type], &gun.rounds)) {
                return "\"least\" isn't rounds by weapon type";
            }
        }
    }
    return nullptr;
}

}  // namespace

static bool ReadGuns(int mission, int stage, NativeStageGuns* guns, std::vector<NativeCrate>& crates) {
    *guns = {};
    const std::string path = frontline::overlay::ContentReadPath("guns.json");
    char key[16];
    std::snprintf(key, sizeof(key), "%d_%d", mission, stage);
    const char* why = "there's no guns.json";
    if (!path.empty()) {
        @autoreleasepool {
            NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
            why = Parse(data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil, key, guns, crates);
        }
    }
    if (why == nullptr) {
        return true;
    }
    std::fprintf(stderr, "frontline: guns for %s: %s; it keeps the disc's start\n", key, why);
    *guns = {};
    crates.clear();
    return false;
}

extern "C" int NativeGunsFor(int mission, int stage, NativeStageGuns* guns) {
    std::vector<NativeCrate> crates;
    const bool there = ReadGuns(mission, stage, guns, crates);
    frontline::guns::SetCrates(crates);
    return there;
}

extern "C" int NativeGunsIn(int mission, int stage, NativeStageGuns* guns) {
    std::vector<NativeCrate> crates;
    return ReadGuns(mission, stage, guns, crates);
}

extern "C" int NativeCrates(NativeCrate crates[NATIVE_MAX_CRATES], unsigned* version) {
    using namespace frontline::guns;
    const std::lock_guard<std::mutex> lock(g_mutex);
    std::copy(g_crates.begin(), g_crates.end(), crates);
    *version = g_version;
    return (int)g_crates.size();
}
