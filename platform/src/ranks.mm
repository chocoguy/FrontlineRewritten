// Enemy ranks (frontline/ranks.h): reads content/levels/ranks.json into the
// rules the game uses, and a stage's hand-set ranks from its overlay.
// tools/ranks.py reads the same file and documents the rules.

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "frontline/ranks.h"
#include "overlay.h"

namespace {

const char* const kRankNames[NATIVE_RANK_COUNT] = {"contractor", "grunt", "guard", "nco", "officer"};

int Lookup(const char* name, const char* const* names, const int* values, int count) {
    for (int i = 0; i < count; i++) {
        if (std::strcmp(name, names[i]) == 0) {
            return values[i];
        }
    }
    return -1;
}

int DressOf(const char* name) {
    static const char* const names[] = {"field", "officer", "worker", "civilian", "offduty", "special", "allied"};
    static const int values[] = {NATIVE_DRESS_FIELD,    NATIVE_DRESS_OFFICER, NATIVE_DRESS_WORKER, NATIVE_DRESS_CIVILIAN,
                                 NATIVE_DRESS_OFFDUTY,  NATIVE_DRESS_SPECIAL, NATIVE_DRESS_ALLIED};
    return Lookup(name, names, values, 7);
}

int HeadOf(const char* name) {
    static const char* const names[] = {"bare", "helmet", "sidecap", "fieldcap", "officercap", "worker", "civhat",
                                        "allied"};
    static const int values[] = {NATIVE_HEAD_BARE,       NATIVE_HEAD_HELMET, NATIVE_HEAD_SIDECAP,
                                 NATIVE_HEAD_FIELDCAP,   NATIVE_HEAD_OFFICERCAP, NATIVE_HEAD_WORKER,
                                 NATIVE_HEAD_CIVHAT,     NATIVE_HEAD_ALLIED};
    return Lookup(name, names, values, 8);
}

int BranchOf(const char* name) {
    static const char* const names[] = {"army", "ss", "air", "navy", "special"};
    static const int values[] = {NATIVE_BRANCH_ARMY, NATIVE_BRANCH_SS, NATIVE_BRANCH_AIR, NATIVE_BRANCH_NAVY,
                                 NATIVE_BRANCH_SPECIAL};
    return Lookup(name, names, values, 5);
}

int RankOf(const std::string& name) {
    for (int i = 0; i < NATIVE_RANK_COUNT; i++) {
        if (name == kRankNames[i]) {
            return i;
        }
    }
    return NATIVE_RANK_NONE;
}

bool Copy(char* out, id value) {
    if (![value isKindOfClass:NSString.class]) {
        return false;
    }
    std::snprintf(out, NATIVE_RANK_NAME, "%s", [(NSString*)value UTF8String]);
    return true;
}

void Lower(char* s) {
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z') {
            *s = (char)(*s - 'A' + 'a');
        }
    }
}

bool Int(id value, int* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value intValue];
    return true;
}

bool Real(id value, float* out) {
    if (![value isKindOfClass:NSNumber.class]) {
        return false;
    }
    *out = [(NSNumber*)value floatValue];
    return true;
}

// A [pattern, value] list.
bool Patterns(id list, NativeRankPattern* out, int* count, int (*parse)(const char*), const char* what,
              std::string& error) {
    *count = 0;
    if (![list isKindOfClass:NSArray.class]) {
        error = std::string("\"") + what + "\" isn't a list";
        return false;
    }
    for (id pair in (NSArray*)list) {
        if (*count == NATIVE_RANK_MAX_PATTERNS) {
            error = std::string("\"") + what + "\" has too many entries";
            return false;
        }
        NativeRankPattern& p = out[*count];
        if (![pair isKindOfClass:NSArray.class] || [(NSArray*)pair count] != 2 || !Copy(p.pattern, pair[0]) ||
            ![pair[1] isKindOfClass:NSString.class] || (p.value = parse([(NSString*)pair[1] UTF8String])) < 0) {
            error = std::string("\"") + what + "\": each entry is [pattern, known name]";
            return false;
        }
        (*count)++;
    }
    return true;
}

bool Ints(id list, int* out, int* count, int max, const char* what, std::string& error) {
    *count = 0;
    if (![list isKindOfClass:NSArray.class]) {
        error = std::string("\"guns\" \"") + what + "\" isn't a list";
        return false;
    }
    for (id v in (NSArray*)list) {
        if (*count == max || !Int(v, &out[*count])) {
            error = std::string("\"guns\" \"") + what + "\": too many, or not a number";
            return false;
        }
        (*count)++;
    }
    return true;
}

bool Strings(id list, char (*out)[NATIVE_RANK_NAME], int* count, int max, const char* what, std::string& error) {
    *count = 0;
    if (list == nil) {
        return true;
    }
    if (![list isKindOfClass:NSArray.class]) {
        error = std::string("\"assign\" \"") + what + "\" isn't a list";
        return false;
    }
    for (id v in (NSArray*)list) {
        if (*count == max || !Copy(out[*count], v)) {
            error = std::string("\"assign\" \"") + what + "\": too many, or not a string";
            return false;
        }
        (*count)++;
    }
    return true;
}

// A ["dress:headgear", ...] list.
bool Looks(id list, int* dress, int* head, int* count, int max) {
    *count = 0;
    if (![list isKindOfClass:NSArray.class]) {
        return false;
    }
    for (id look in (NSArray*)list) {
        NSArray* parts = [look isKindOfClass:NSString.class] ? [(NSString*)look componentsSeparatedByString:@":"] : nil;
        int dv = parts.count == 2 ? DressOf([parts[0] UTF8String]) : -1;
        int hv = parts.count == 2 ? HeadOf([parts[1] UTF8String]) : -1;
        if (dv < 0 || hv < 0 || *count == max) {
            return false;
        }
        dress[*count] = dv;
        head[*count] = hv;
        (*count)++;
    }
    return true;
}

bool Parse(NSDictionary* root, NativeRankRules& r, std::string& error) {
    std::memset(&r, 0, sizeof(r));
    if (![root[@"format"] isEqual:@"frontline-ranks"] || ![root[@"version"] isEqual:@1]) {
        error = "\"format\" must be \"frontline-ranks\", \"version\" 1";
        return false;
    }
    NSDictionary* stages = root[@"stages"];
    if (![stages isKindOfClass:NSDictionary.class]) {
        error = "no \"stages\"";
        return false;
    }
    for (NSString* key in [stages.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NativeRankStage& st = r.stages[r.numStages];
        NSArray* list = stages[key];
        if (r.numStages == NATIVE_RANK_MAX_STAGES || std::sscanf(key.UTF8String, "%d_%d", &st.mission, &st.stage) != 2 ||
            ![list isKindOfClass:NSArray.class]) {
            error = "\"stages\": each is \"<m>_<s>\": [branches]";
            return false;
        }
        for (id b in list) {
            int v = [b isKindOfClass:NSString.class] ? BranchOf([(NSString*)b UTF8String]) : -1;
            if (v < 0 || st.numBranches == 4) {
                error = std::string("\"stages\" ") + key.UTF8String + ": unknown branch, or more than 4";
                return false;
            }
            st.branches[st.numBranches++] = v;
        }
        r.numStages++;
    }
    if (id helmets = root[@"helmets"]) {
        if (![helmets isKindOfClass:NSArray.class]) {
            error = "\"helmets\" isn't a list of stages";
            return false;
        }
        for (id key in (NSArray*)helmets) {
            int m = 0, s = 0;
            NativeRankStage* found = nullptr;
            if ([key isKindOfClass:NSString.class] && std::sscanf([(NSString*)key UTF8String], "%d_%d", &m, &s) == 2) {
                for (int i = 0; i < r.numStages; i++) {
                    if (r.stages[i].mission == m && r.stages[i].stage == s) {
                        found = &r.stages[i];
                    }
                }
            }
            if (found == nullptr) {
                error = "\"helmets\": each is a stage of \"stages\"";
                return false;
            }
            found->helmets = 1;
        }
    }
    NSDictionary* dress = root[@"dress"];
    if (![dress isKindOfClass:NSDictionary.class]) {
        error = "no \"dress\"";
        return false;
    }
    for (NSString* key in [dress.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NativeRankDress& d = r.dress[r.numDress];
        id v = dress[key];
        if (r.numDress == NATIVE_RANK_MAX_DRESS || !Copy(d.key, key) || ![v isKindOfClass:NSString.class] ||
            (d.value = DressOf([(NSString*)v UTF8String])) < 0) {
            error = std::string("\"dress\" ") + key.UTF8String + ": unknown dress, or too many";
            return false;
        }
        Lower(d.key);
        r.numDress++;
    }
    if (!Patterns(root[@"headgear"], r.headgear, &r.numHeadgear, HeadOf, "headgear", error) ||
        !Patterns(root[@"branches"], r.branches, &r.numBranches, BranchOf, "branches", error)) {
        return false;
    }
    NSDictionary* uniforms = root[@"uniformBranches"];
    if ([uniforms isKindOfClass:NSDictionary.class]) {
        for (NSString* key in [uniforms.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            NativeRankPattern& p = r.uniformBranches[r.numUniformBranches];
            id v = uniforms[key];
            if (r.numUniformBranches == NATIVE_RANK_MAX_PATTERNS || !Copy(p.pattern, key) ||
                ![v isKindOfClass:NSString.class] || (p.value = BranchOf([(NSString*)v UTF8String])) < 0) {
                error = "\"uniformBranches\": unknown branch, or too many";
                return false;
            }
            Lower(p.pattern);
            r.numUniformBranches++;
        }
    }
    NSDictionary* ranks = root[@"ranks"];
    if (![ranks isKindOfClass:NSDictionary.class]) {
        error = "no \"ranks\"";
        return false;
    }
    for (int i = 0; i < NATIVE_RANK_COUNT; i++) {
        NSDictionary* d = ranks[@(kRankNames[i])];
        NativeRankRule& rule = r.ranks[i];
        rule.primary = -1;
        if (![d isKindOfClass:NSDictionary.class] || ![d[@"looks"] isKindOfClass:NSArray.class]) {
            error = std::string("\"ranks\" needs \"") + kRankNames[i] + "\" with \"looks\"";
            return false;
        }
        for (id look in (NSArray*)d[@"looks"]) {
            NSArray* parts = [look isKindOfClass:NSString.class] ? [(NSString*)look componentsSeparatedByString:@":"] : nil;
            int dv = parts.count == 2 ? DressOf([parts[0] UTF8String]) : -1;
            int hv = parts.count == 2 ? HeadOf([parts[1] UTF8String]) : -1;
            if (dv < 0 || hv < 0 || rule.numLooks == NATIVE_RANK_MAX_LOOKS) {
                error = std::string("\"ranks\" ") + kRankNames[i] + ": a look isn't dress:headgear";
                return false;
            }
            rule.lookDress[rule.numLooks] = dv;
            rule.lookHead[rule.numLooks] = hv;
            rule.numLooks++;
        }
        NSString* guns = d[@"guns"];
        static const char* const gunNames[] = {"keep", "handgun", "only", "long"};
        static const int gunValues[] = {NATIVE_GUNS_KEEP, NATIVE_GUNS_HANDGUN, NATIVE_GUNS_ONLY, NATIVE_GUNS_LONG};
        rule.guns = [guns isKindOfClass:NSString.class] ? Lookup(guns.UTF8String, gunNames, gunValues, 4) : -1;
        if (rule.guns < 0) {
            error = std::string("\"ranks\" ") + kRankNames[i] + ": \"guns\" is keep, handgun, only or long";
            return false;
        }
        Int(d[@"primary"], &rule.primary);
        rule.grenade = [d[@"grenade"] boolValue] ? 1 : 0;
        rule.aiMove = rule.aiFlank = rule.aiCharge = 1;
        rule.aiAimScale = rule.aiReactScale = 1.0f;
        if (id ai = d[@"ai"]) {
            if (![ai isKindOfClass:NSDictionary.class]) {
                error = std::string("\"ranks\" ") + kRankNames[i] + ": \"ai\" isn't a {...} block";
                return false;
            }
            NSDictionary* a = ai;
            auto flag = [&](NSString* key, int* out) {
                if (a[key] != nil) {
                    *out = [a[key] boolValue] ? 1 : 0;
                }
            };
            flag(@"move", &rule.aiMove);
            flag(@"flank", &rule.aiFlank);
            flag(@"charge", &rule.aiCharge);
            flag(@"first", &rule.aiFirst);
            flag(@"boundLast", &rule.aiBoundLast);
            flag(@"behind", &rule.aiBehind);
            Real(a[@"post"], &rule.aiPost);
            Real(a[@"aimScale"], &rule.aiAimScale);
            Real(a[@"reactScale"], &rule.aiReactScale);
        }
        if (!Strings(d[@"avoid"], rule.avoid, &rule.numAvoid, 4, "avoid", error)) {
            return false;
        }
        for (int b = 0; b < rule.numAvoid; b++) {
            Lower(rule.avoid[b]);
        }
        if (NSDictionary* c = d[@"civvies"]) {
            if (![c isKindOfClass:NSDictionary.class] || !Real(c[@"share"], &rule.civviesShare) ||
                !Looks(c[@"from"], rule.civviesFromDress, rule.civviesFromHead, &rule.numCivviesFrom, 4) ||
                !Looks(c[@"looks"], rule.civviesDress, rule.civviesHead, &rule.numCivviesLooks, 4) ||
                !Strings(c[@"bodies"], rule.civviesBodies, &rule.numCivviesBodies, 8, "civvies bodies", error)) {
                if (error.empty()) {
                    error = std::string("\"ranks\" ") + kRankNames[i] +
                            ": \"civvies\" needs \"share\", and \"from\" and \"looks\" of dress:headgear (at most 4)";
                }
                return false;
            }
            for (int b = 0; b < rule.numCivviesBodies; b++) {
                Lower(rule.civviesBodies[b]);
            }
        }
    }
    NSDictionary* guns = root[@"guns"];
    if (![guns isKindOfClass:NSDictionary.class] ||
        !Ints(guns[@"handgun"], r.handguns, &r.numHandguns, NATIVE_RANK_MAX_GUNS, "handgun", error) ||
        !Ints(guns[@"long"], r.longGuns, &r.numLong, NATIVE_RANK_MAX_GUNS, "long", error) ||
        !Ints(guns[@"grenade"], r.grenades, &r.numGrenades, 4, "grenade", error)) {
        if (error.empty()) {
            error = "no \"guns\"";
        }
        return false;
    }
    NSDictionary* weights = guns[@"longWeights"];
    if ([weights isKindOfClass:NSDictionary.class]) {
        NSArray* keys = [weights.allKeys sortedArrayUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
          return [@(a.intValue) compare:@(b.intValue)];
        }];
        for (NSString* key in keys) {
            if (r.numLongWeights == 16 || !Real(weights[key], &r.longWeight[r.numLongWeights])) {
                error = "\"guns\" \"longWeights\": too many, or not a number";
                return false;
            }
            r.longWeightType[r.numLongWeights++] = key.intValue;
        }
    }
    if (NSArray* checks = guns[@"animationChecks"]) {
        if (![checks isKindOfClass:NSArray.class]) {
            error = "\"guns\" \"animationChecks\" isn't a list";
            return false;
        }
        for (NSDictionary* c in checks) {
            if (r.numAnimationChecks == 8 || ![c isKindOfClass:NSDictionary.class] ||
                !Int(c[@"state"], &r.animationChecks[r.numAnimationChecks].state) ||
                !Ints(c[@"guns"], r.animationChecks[r.numAnimationChecks].guns,
                      &r.animationChecks[r.numAnimationChecks].numGuns, 16, "animationChecks guns", error)) {
                if (error.empty()) {
                    error = "\"guns\" \"animationChecks\": each needs \"state\" and \"guns\" (at most 8)";
                }
                return false;
            }
            r.numAnimationChecks++;
        }
    }
    NSDictionary* a = root[@"assign"];
    if (![a isKindOfClass:NSDictionary.class]) {
        error = "no \"assign\"";
        return false;
    }
    r.areaJoin = 40;
    r.officerMin = 6;
    r.ncoMin = 3;
    r.ncoPer = 4.5f;
    Real(a[@"areaJoin"], &r.areaJoin);
    Int(a[@"officerMin"], &r.officerMin);
    Int(a[@"ncoMin"], &r.ncoMin);
    Real(a[@"ncoPer"], &r.ncoPer);
    if (!Strings(a[@"keepScripts"], r.keepScripts, &r.numKeepScripts, NATIVE_RANK_MAX_SCRIPTS, "keepScripts", error) ||
        !Strings(a[@"officerScripts"], r.officerScripts, &r.numOfficerScripts, 16, "officerScripts", error)) {
        return false;
    }
    r.uniformedWorkersAreSoldiers = [a[@"uniformedWorkers"] isEqual:@"soldier"] ? 1 : 0;
    if (!Copy(r.skeleton, a[@"skeleton"])) {
        std::snprintf(r.skeleton, sizeof(r.skeleton), "Soldier.skl");
    }
    if (!Strings(a[@"neverHandOut"], r.neverHandOut, &r.numNeverHandOut, 8, "neverHandOut", error)) {
        return false;
    }
    for (int b = 0; b < r.numNeverHandOut; b++) {
        Lower(r.neverHandOut[b]);
    }
    NSDictionary* borrow = root[@"borrow"];
    if (borrow != nil && ![borrow isKindOfClass:NSDictionary.class]) {
        error = "\"borrow\" isn't a {stage: [...]} block";
        return false;
    }
    for (NSString* key in [borrow.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NSArray* list = borrow[key];
        int mission, stage;
        if (std::sscanf(key.UTF8String, "%d_%d", &mission, &stage) != 2 || ![list isKindOfClass:NSArray.class]) {
            error = "\"borrow\": each is \"<m>_<s>\": [entries]";
            return false;
        }
        for (NSDictionary* e in list) {
            NativeRankBorrow& b = r.borrow[r.numBorrow];
            NSString* from = [e isKindOfClass:NSDictionary.class] ? e[@"from"] : nil;
            NSString* crc = [e isKindOfClass:NSDictionary.class] ? e[@"crc"] : nil;
            NSString* rank = [e isKindOfClass:NSDictionary.class] ? e[@"rank"] : nil;
            if (r.numBorrow == NATIVE_RANK_MAX_BORROW || ![from isKindOfClass:NSString.class] ||
                ![crc isKindOfClass:NSString.class] || ![rank isKindOfClass:NSString.class] ||
                std::sscanf(from.UTF8String, "%d_%d", &b.fromMission, &b.fromStage) != 2 ||
                (b.rank = RankOf(rank.UTF8String)) == NATIVE_RANK_NONE) {
                error = std::string("\"borrow\" ") + key.UTF8String +
                        ": each entry is {\"rank\", \"from\": \"<m>_<s>\", \"crc\"} (at most " +
                        std::to_string(NATIVE_RANK_MAX_BORROW) + ")";
                return false;
            }
            b.mission = mission;
            b.stage = stage;
            b.crc = (unsigned int)std::strtoul(crc.UTF8String, nullptr, 16);
            r.numBorrow++;
        }
    }
    return true;
}

}  // namespace

extern "C" const NativeRankRules* NativeRankRulesRead(void) {
    static NativeRankRules s_rules;
    const std::string path = frontline::overlay::ContentReadPath("ranks.json");
    if (path.empty()) {
        return nullptr;
    }
    std::string error;
    bool ok = false;
    @autoreleasepool {
        NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
        NSError* jsonError = nil;
        id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&jsonError] : nil;
        if (![root isKindOfClass:NSDictionary.class]) {
            error = jsonError != nil ? jsonError.localizedDescription.UTF8String : "can't read it as a JSON object";
        } else {
            ok = Parse(root, s_rules, error);
        }
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: ranks %s: %s; no ranks\n", path.c_str(), error.c_str());
        return nullptr;
    }
    return &s_rules;
}

extern "C" int NativeLevelRanks(int mission, int stage, const NativeRankRecord** records, int* numBranches,
                                int branches[4]) {
    static std::vector<NativeRankRecord> s_records;
    s_records.clear();
    *records = nullptr;
    *numBranches = 0;
    const std::string path = frontline::overlay::ReadPath(mission, stage);
    if (path.empty()) {
        return 0;
    }
    frontline::overlay::File file;
    std::string error;
    if (!frontline::overlay::Read(path, file, error)) {
        return 0;  // the overlay's own reader logs it
    }
    for (const std::string& b : file.rankBranches) {
        int v = BranchOf(b.c_str());
        if (v < 0 || *numBranches == 4) {
            std::fprintf(stderr, "frontline: overlay %s: \"ranks\" branch \"%s\" unknown or one too many; ignored\n",
                         path.c_str(), b.c_str());
            continue;
        }
        branches[(*numBranches)++] = v;
    }
    for (const auto& e : file.ranks) {
        NativeRankRecord c;
        std::memset(&c, 0, sizeof(c));
        c.record = e.record;
        c.clone = e.clone ? 1 : 0;
        c.classCRC = e.classCRC;
        std::memcpy(c.at, e.at, sizeof(c.at));
        c.rank = RankOf(e.rank);
        if (c.rank == NATIVE_RANK_NONE) {
            std::fprintf(stderr, "frontline: overlay %s: \"ranks\" record %d: no rank \"%s\"; ignored\n", path.c_str(),
                         e.record, e.rank.c_str());
            continue;
        }
        s_records.push_back(c);
    }
    *records = s_records.data();
    return (int)s_records.size();
}
