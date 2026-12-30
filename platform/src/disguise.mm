// The stages played in disguise (frontline/disguise.h): reads
// content/levels/disguise.json. tools/disguise_survey.py check reads the same file.

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "frontline/disguise.h"
#include "overlay.h"

namespace {

int s_level;  // the difficulty: 0 easy, 1 medium, 2 hard, 3 unfair

// A number, or a list of four: one for each difficulty.
bool Real(id value, float* out) {
    if ([value isKindOfClass:NSArray.class] && [(NSArray*)value count] == 4) {
        value = value[s_level];
    }
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value floatValue];
    return true;
}

bool Whole(id value, int* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value intValue];
    return true;
}

bool Name(id value, char (&out)[NATIVE_DISGUISE_NAME]) {
    if (![value isKindOfClass:NSString.class] || [(NSString*)value length] == 0) {
        return false;
    }
    return std::snprintf(out, sizeof(out), "%s", [(NSString*)value UTF8String]) < (int)sizeof(out);
}

bool Point(id value, float (&out)[2]) {
    return [value isKindOfClass:NSArray.class] && [(NSArray*)value count] == 2 && Real(value[0], &out[0]) &&
           Real(value[1], &out[1]);
}

bool Lines(id value, NativeDisguiseLines& out) {
    if (![value isKindOfClass:NSArray.class] || [(NSArray*)value count] == 0 ||
        [(NSArray*)value count] > NATIVE_DISGUISE_MAX_LINES) {
        return false;
    }
    for (id entry in (NSArray*)value) {
        if (![entry isKindOfClass:NSString.class]) {
            return false;
        }
        std::snprintf(out.ids[out.num++], sizeof(out.ids[0]), "%s", [(NSString*)entry UTF8String]);
    }
    return true;
}

bool Questions(id value, NativeDisguise& out) {
    if (![value isKindOfClass:NSDictionary.class]) {
        return false;
    }
    NSDictionary* q = value;
    NSDictionary* share = [q[@"share"] isKindOfClass:NSDictionary.class] ? q[@"share"] : nil;
    NSDictionary* lines = [q[@"lines"] isKindOfClass:NSDictionary.class] ? q[@"lines"] : nil;
    return Real(q[@"reach"], &out.reach) && Real(q[@"side"], &out.side) && Real(q[@"gone"], &out.gone) &&
           Real(q[@"wait"], &out.wait) && Real(q[@"again"], &out.again) && Real(q[@"rest"], &out.rest) && Real(share[@"grunt"], &out.grunts) &&
           Real(share[@"guard"], &out.guards) && Lines(lines[@"ask"], out.ask) &&
           Lines(lines[@"insist"], out.insist) && Lines(lines[@"accept"], out.accept) &&
           Lines(lines[@"refuse"], out.refuse);
}

bool Leaders(id value, NativeDisguise& out) {
    if (![value isKindOfClass:NSDictionary.class]) {
        return false;
    }
    NSDictionary* l = value;
    NSDictionary* lines = [l[@"lines"] isKindOfClass:NSDictionary.class] ? l[@"lines"] : nil;
    return Real(l[@"study"], &out.study) && Real(l[@"reach"], &out.leaderReach) && Real(l[@"side"], &out.leaderSide) &&
           Real(l[@"gone"], &out.leaderGone) && Real(l[@"rest"], &out.leaderRest) &&
           Lines(lines[@"remark"], out.remark) && Lines(lines[@"recognize"], out.recognize);
}

bool Parse(NSDictionary* root, NSDictionary* stage, NativeDisguise& out, std::string& error) {
    out.callTrigger = out.endsAt = -1;
    if (!Real(root[@"forget"], &out.forget) || !Real(root[@"sight"], &out.sight) || !Real(root[@"near"], &out.near) ||
        !Real(root[@"shot"], &out.shot)) {
        error = "\"forget\", \"sight\", \"near\" and \"shot\" are numbers";
        return false;
    }
    if (!Questions(root[@"questions"], out)) {
        error = "\"questions\" lack a number or some lines";
        return false;
    }
    if (!Leaders(root[@"leaders"], out)) {
        error = "\"leaders\" lack a number or some lines";
        return false;
    }
    id sleepers = root[@"sleepers"];
    if (![sleepers isKindOfClass:NSArray.class] || [(NSArray*)sleepers count] > NATIVE_DISGUISE_MAX_SLEEPERS) {
        error = "\"sleepers\" isn't a list, or it's too long";
        return false;
    }
    for (id entry in (NSArray*)sleepers) {
        if (!Name(entry, out.sleepers[out.numSleepers++])) {
            error = "\"sleepers\" are names of scripts";
            return false;
        }
    }
    if (id alarm = stage[@"alarm"]) {
        if (![alarm isKindOfClass:NSDictionary.class] || !Name(alarm[@"scripts"], out.alarmScripts) ||
            !Whole(alarm[@"sound"], &out.alarmSound)) {
            error = "\"alarm\" has \"scripts\" and their \"sound\"";
            return false;
        }
    }
    if (id call = stage[@"reinforcements"]) {
        id men = [call isKindOfClass:NSDictionary.class] ? call[@"men"] : nil;
        id area = men != nil ? call[@"area"] : nil;
        if (![men isKindOfClass:NSArray.class] || [(NSArray*)men count] > NATIVE_DISGUISE_MAX_MEN ||
            !Whole(call[@"trigger"], &out.callTrigger) || ![area isKindOfClass:NSArray.class] ||
            [(NSArray*)area count] != 2 || !Point(area[0], out.callFrom) || !Point(area[1], out.callTo)) {
            error = "\"reinforcements\" have a \"trigger\", \"men\" (records) and an \"area\" [[x, y], [x, y]]";
            return false;
        }
        for (id entry in (NSArray*)men) {
            if (!Whole(entry, &out.men[out.numMen++])) {
                error = "\"men\" are records";
                return false;
            }
        }
    }
    if (id gestures = stage[@"gestures"]) {
        id states = [gestures isKindOfClass:NSDictionary.class] ? gestures[@"states"] : nil;
        id from = states != nil ? gestures[@"from"] : nil;
        if (![states isKindOfClass:NSArray.class] || ![from isKindOfClass:NSString.class] ||
            std::sscanf([(NSString*)from UTF8String], "%d_%d", &out.gesturesFrom[0], &out.gesturesFrom[1]) != 2 ||
            [(NSArray*)states count] > NATIVE_DISGUISE_MAX_GESTURES) {
            error = "\"gestures\" have a stage (\"from\") and its animation \"states\"";
            return false;
        }
        for (id entry in (NSArray*)states) {
            if (!Whole(entry, &out.gestures[out.numGestures++])) {
                error = "\"states\" are numbers";
                return false;
            }
        }
    }
    if (id patrols = stage[@"patrols"]) {
        if (![patrols isKindOfClass:NSArray.class] || [(NSArray*)patrols count] > NATIVE_DISGUISE_MAX_PATROLS) {
            error = "\"patrols\" isn't a list, or it's too long";
            return false;
        }
        for (id entry in (NSArray*)patrols) {
            NativeDisguisePatrol& patrol = out.patrols[out.numPatrols++];
            id points = [entry isKindOfClass:NSDictionary.class] ? entry[@"points"] : nil;
            bool ok = [points isKindOfClass:NSArray.class] && [(NSArray*)points count] >= 2 &&
                      [(NSArray*)points count] <= NATIVE_DISGUISE_MAX_POINTS && Whole(entry[@"clone"], &patrol.clone) &&
                      Whole(entry[@"group"], &patrol.group);
            for (id at in ok ? (NSArray*)points : @[]) {
                float* point = patrol.points[patrol.numPoints++];
                ok = ok && [at isKindOfClass:NSArray.class] && [(NSArray*)at count] == 3 && Real(at[0], &point[0]) &&
                     Real(at[1], &point[1]) && Real(at[2], &point[2]);
            }
            if (!ok) {
                error = "\"patrols\" have a \"clone\", a \"group\" and \"points\" [[x, y, z], ...]";
                return false;
            }
        }
    }
    if (id ends = stage[@"endsAt"]) {
        if (!Whole(ends, &out.endsAt)) {
            error = "\"endsAt\" is a message";
            return false;
        }
    }
    return true;
}

}  // namespace

extern "C" int NativeDisguiseRead(int mission, int stage, int level, NativeDisguise* out) {
    s_level = level < 0 ? 0 : level > 3 ? 3 : level;
    std::memset(out, 0, sizeof(*out));
    const std::string path = frontline::overlay::ContentReadPath("disguise.json");
    if (path.empty()) {
        return 0;
    }
    std::string error;
    bool ok = false;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        if (data == nil) {
            return 0;  // no such file: the disc's rules
        }
        NSError* failure = nil;
        id root = [NSJSONSerialization JSONObjectWithData:data options:0 error:&failure];
        if (![root isKindOfClass:NSDictionary.class] || ![root[@"format"] isEqual:@"frontline-disguise"] ||
            ![root[@"version"] isEqual:@1] || ![root[@"stages"] isKindOfClass:NSDictionary.class]) {
            error = failure != nil ? failure.localizedDescription.UTF8String
                                   : "\"format\" must be \"frontline-disguise\", \"version\" 1, with \"stages\"";
        } else {
            id there = root[@"stages"][[NSString stringWithFormat:@"%d_%d", mission, stage]];
            if (there == nil) {
                return 0;
            }
            ok = [there isKindOfClass:NSDictionary.class] && Parse(root, there, *out, error);
        }
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: disguise %s: %s; the disc's rules\n", path.c_str(), error.c_str());
        std::memset(out, 0, sizeof(*out));
        return 0;
    }
    return 1;
}
