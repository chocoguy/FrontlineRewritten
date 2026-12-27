// D-Day's beach (frontline/beach.h): reads content/levels/beach.json.
// tools/beach_survey.py check reads the same file and looks at its places.

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "frontline/beach.h"
#include "overlay.h"

namespace {

bool Real(id value, float* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value floatValue];
    return true;
}

// `list` holds `count` numbers.
bool Reals(id list, float* out, NSUInteger count) {
    if (![list isKindOfClass:NSArray.class] || [(NSArray*)list count] != count) {
        return false;
    }
    for (NSUInteger i = 0; i < count; i++) {
        if (!Real(((NSArray*)list)[i], &out[i])) {
            return false;
        }
    }
    return true;
}

bool Range(NSDictionary* from, NSString* key, float* low, float* high) {
    float two[2];
    if (!Reals(from[key], two, 2) || two[0] > two[1]) {
        return false;
    }
    *low = two[0];
    *high = two[1];
    return true;
}

bool Spots(id list, NativeBeachSpot* out, int* count, int max) {
    if (![list isKindOfClass:NSArray.class] || (int)[(NSArray*)list count] > max) {
        return false;
    }
    for (id entry in (NSArray*)list) {
        if (![entry isKindOfClass:NSArray.class] || [(NSArray*)entry count] != 3) {
            return false;
        }
        NativeBeachSpot& s = out[*count];
        NSArray* e = entry;
        const bool kneel = [e[2] isEqual:@"kneel"];
        if (!Real(e[0], &s.x) || !Real(e[1], &s.y) || (!kneel && ![e[2] isEqual:@"huddle"])) {
            return false;
        }
        s.kneel = kneel;
        (*count)++;
    }
    return true;
}

bool Parse(NSDictionary* b, NativeBeach& out, std::string& error) {
    float alive, hold;
    if (!Real(b[@"alive"], &alive) || !Real(b[@"survive"], &out.survive) || !Real(b[@"hold"], &hold) ||
        !Real(b[@"rushReach"], &out.rushReach) || !Real(b[@"surfY"], &out.surfY) ||
        !Real(b[@"shingleY"], &out.shingleY) || !Real(b[@"firstDeathY"], &out.firstDeathY) ||
        !Real(b[@"helmets"], &out.helmets) || !Real(b[@"gunnersEvery"], &out.gunnersEvery) || !Real(b[@"gunnersSpare"], &out.gunnersSpare)) {
        error = "a number is missing";
        return false;
    }
    out.alive = (int)alive;
    out.hold = (int)hold;
    if (!Range(b, @"rush", &out.rushMin, &out.rushMax) ||
        !Range(b, @"rushEvery", &out.rushEveryMin, &out.rushEveryMax) || !Range(b, @"leg", &out.legMin, &out.legMax) ||
        !Range(b, @"wait", &out.waitMin, &out.waitMax) || !Range(b, @"landX", &out.landMinX, &out.landMaxX) ||
        !Range(b, @"shoutEvery", &out.shoutEveryMin, &out.shoutEveryMax) ||
        !Range(b, @"scorch", &out.scorchMin, &out.scorchMax)) {
        error = "\"rush\", \"rushEvery\", \"leg\", \"wait\", \"landX\", \"shoutEvery\" and \"scorch\" are each [least, most]";
        return false;
    }
    id gunners = b[@"gunners"];
    if (![gunners isKindOfClass:NSArray.class] || [(NSArray*)gunners count] > NATIVE_BEACH_MAX_GUNNERS) {
        error = "\"gunners\" isn't a list, or it's too long";
        return false;
    }
    for (id entry in (NSArray*)gunners) {
        float three[3];
        if (!Reals(entry, three, 3)) {
            error = "\"gunners\": each is [record, from x, to x]";
            return false;
        }
        out.gunners[out.numGunners++] = {(int)three[0], three[1], three[2]};
    }
    id boats = b[@"boats"], lanes = [boats isKindOfClass:NSDictionary.class] ? boats[@"lanes"] : nil;
    float atOnce, load, wrecks, sound;
    if (![lanes isKindOfClass:NSArray.class] || [(NSArray*)lanes count] > NATIVE_BEACH_MAX_LANES ||
        !Real(boats[@"atOnce"], &atOnce) || !Real(boats[@"load"], &load) || !Real(boats[@"pace"], &out.boatPace) ||
        !Real(boats[@"speed"], &out.boatSpeed) || !Range(boats, @"every", &out.boatEveryMin, &out.boatEveryMax) ||
        !Real(boats[@"hit"], &out.boatHit) || !Real(boats[@"wrecks"], &wrecks) || !Real(boats[@"sound"], &sound)) {
        error = "\"boats\": \"lanes\", \"atOnce\", \"load\", \"pace\", \"speed\", \"every\", \"hit\", \"wrecks\" and \"sound\"";
        return false;
    }
    out.boatsAtOnce = (int)atOnce;
    out.boatLoad = (int)load;
    out.boatWrecks = (int)wrecks;
    out.boatSound = (int)sound;
    for (id entry in (NSArray*)lanes) {
        float two[2];
        if (!Reals(entry, two, 2)) {
            error = "\"boats\": each of \"lanes\" is [x, y]";
            return false;
        }
        out.lanes[out.numLanes++] = {two[0], two[1]};
    }
    id solid = b[@"solid"];
    if (![solid isKindOfClass:NSArray.class] || [(NSArray*)solid count] > NATIVE_BEACH_MAX_SOLID) {
        error = "\"solid\" isn't a list, or it's too long";
        return false;
    }
    for (id entry in (NSArray*)solid) {
        float four[4];
        if (!Reals(entry, four, 4)) {
            error = "\"solid\": each is [x, y, half its width, half its length]";
            return false;
        }
        out.solid[out.numSolid++] = {four[0], four[1], four[2], four[3]};
    }
    id keepOut = b[@"keepOut"];
    if (![keepOut isKindOfClass:NSArray.class] || [(NSArray*)keepOut count] > NATIVE_BEACH_MAX_KEEP_OUT) {
        error = "\"keepOut\" isn't a list, or it's too long";
        return false;
    }
    for (id entry in (NSArray*)keepOut) {
        float three[3];
        if (!Reals(entry, three, 3)) {
            error = "\"keepOut\": each is [x, y, radius]";
            return false;
        }
        out.keepOut[out.numKeepOut++] = {three[0], three[1], three[2]};
    }
    if (!Spots(b[@"cover"], out.cover, &out.numCover, NATIVE_BEACH_MAX_COVER) ||
        !Spots(b[@"holds"], out.holds, &out.numHold, NATIVE_BEACH_MAX_HOLD) || out.numHold == 0) {
        error = "\"cover\" and \"holds\": each is [x, y, \"huddle\" or \"kneel\"], and there may be too many";
        return false;
    }
    return true;
}

}  // namespace

extern "C" int NativeBeachRead(int mission, int stage, NativeBeach* out) {
    std::memset(out, 0, sizeof(*out));
    const std::string path = frontline::overlay::ContentReadPath("beach.json");
    if (path.empty()) {
        return 0;
    }
    std::string error;
    bool ok = false;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data == nil) {
            return 0;  // no such file: no beach
        }
        NSError* failure = nil;
        id root = [NSJSONSerialization JSONObjectWithData:data options:0 error:&failure];
        if (![root isKindOfClass:NSDictionary.class] || ![root[@"format"] isEqual:@"frontline-beach"] ||
            ![root[@"version"] isEqual:@1] || ![root[@"stages"] isKindOfClass:NSDictionary.class]) {
            error = failure != nil ? failure.localizedDescription.UTF8String
                                   : "\"format\" must be \"frontline-beach\", \"version\" 1, with \"stages\"";
        } else {
            id beach = root[@"stages"][[NSString stringWithFormat:@"%d_%d", mission, stage]];
            if (beach == nil) {
                return 0;
            }
            ok = [beach isKindOfClass:NSDictionary.class] && Parse(beach, *out, error);
        }
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: beach %s: %s; the disc's beach\n", path.c_str(), error.c_str());
        std::memset(out, 0, sizeof(*out));
        return 0;
    }
    return 1;
}
