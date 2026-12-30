// The speech director's lines (frontline/speech.h): reads
// content/speech/lines.json (the tags) and content/speech/addresses.json (how
// each line is said, from tools/speech.py addresses) and keeps the lines that
// fit a stage. tools/speech.py check validates both files.

#import <Foundation/Foundation.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "frontline/ranks.h"
#include "frontline/speech.h"
#include "overlay.h"

namespace {

const char* const kRankNames[NATIVE_RANK_COUNT] = {"contractor", "grunt", "guard", "nco", "officer"};
const char* const kNeverReused[] = {"story", "pa", "civilian"};

bool Exists(const std::string& path) { return [NSFileManager.defaultManager fileExistsAtPath:@(path.c_str())]; }

// Where the speech files are: FRONTLINE_SPEECH_LINES's folder, the source
// tree (editor builds), then the app's Resources/speech.
std::string SpeechPath(const char* name) {
    std::vector<std::string> folders;
    if (const char* env = std::getenv("FRONTLINE_SPEECH_LINES"); env != nullptr && *env != 0) {
        std::string file(env);
        size_t slash = file.rfind('/');
        if (std::strcmp(name, "lines.json") == 0) {
            return file;
        }
        folders.push_back(slash == std::string::npos ? "." : file.substr(0, slash));
    }
#if defined(FRONTLINE_EDITOR) && defined(FRONTLINE_SOURCE_LEVELS)
    folders.push_back(std::string(FRONTLINE_SOURCE_LEVELS) + "/../speech");
#endif
    @autoreleasepool {
        if (NSString* resources = NSBundle.mainBundle.resourcePath) {
            folders.push_back(std::string(resources.UTF8String) + "/speech");
        }
    }
    for (const std::string& f : folders) {
        std::string path = f + "/" + name;
        if (Exists(path)) {
            return path;
        }
    }
    return "";
}

NSDictionary* ReadObject(const std::string& path, std::string& error) {
    NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
    NSError* jsonError = nil;
    id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&jsonError] : nil;
    if (![root isKindOfClass:NSDictionary.class]) {
        error = path + ": " + (jsonError != nil ? jsonError.localizedDescription.UTF8String : "not a JSON object");
        return nil;
    }
    return root;
}

NSString* Str(id v) { return [v isKindOfClass:NSString.class] ? (NSString*)v : nil; }
NSArray* Arr(id v) { return [v isKindOfClass:NSArray.class] ? (NSArray*)v : nil; }
NSDictionary* Obj(id v) { return [v isKindOfClass:NSDictionary.class] ? (NSDictionary*)v : nil; }

bool ParseStage(NSString* s, int* mission, int* stage) {
    return s != nil && std::sscanf(s.UTF8String, "%d_%d", mission, stage) == 2;
}

// The stage overlay's "speech" entries (none if it has no overlay or can't be read).
std::vector<NativeSpeechAssignment> Assignments(int mission, int stage) {
    std::vector<NativeSpeechAssignment> out;
    const std::string path = frontline::overlay::ReadPath(mission, stage);
    frontline::overlay::File file;
    std::string error;
    if (path.empty() || !frontline::overlay::Read(path, file, error)) {
        return out;  // the overlay's own reader logs an error
    }
    for (const auto& e : file.speech) {
        NativeSpeechAssignment a;
        std::memset(&a, 0, sizeof(a));
        a.record = e.record;
        a.clone = e.clone ? 1 : 0;
        a.classCRC = e.classCRC;
        std::memcpy(a.at, e.at, sizeof(a.at));
        a.only = e.only ? 1 : 0;
        a.voice = e.voice;
        for (const std::string& l : e.lines) {
            if (a.numLines < NATIVE_SPEECH_MAX_ASSIGNED) {
                std::snprintf(a.lines[a.numLines++], NATIVE_SPEECH_NAME, "%s", l.c_str());
            }
        }
        out.push_back(a);
    }
    return out;
}

bool Build(NSDictionary* lines, NSDictionary* addresses, int mission, int stage, NativeSpeechTable& t,
           std::string& error) {
    std::memset(&t, 0, sizeof(t));
    char here[16];
    std::snprintf(here, sizeof(here), "%d_%d", mission, stage);
    NSArray* stageTags = Arr(Obj(lines[@"stages"])[@(here)]);
    NSSet* tags = [NSSet setWithArray:stageTags != nil ? stageTags : @[]];
    NSDictionary* said = Obj(addresses[@"lines"]);
    NSArray* entries = Arr(lines[@"lines"]);
    if (said == nil || entries == nil) {
        error = "no \"lines\"";
        return false;
    }
    NSMutableSet* assigned = [NSMutableSet set];
    for (const NativeSpeechAssignment& a : Assignments(mission, stage)) {
        for (int k = 0; k < a.numLines; k++) {
            [assigned addObject:@(a.lines[k])];
        }
    }
    // Lines that answer another in any exchange, whether or not it fits here.
    NSMutableSet* answers = [NSMutableSet set];
    for (id item in Arr(lines[@"conversations"])) {
        NSArray* turns = Arr(Obj(item)[@"turns"]);
        for (NSUInteger k = 1; k < turns.count; k++) {
            NSArray* a = Arr(turns[k]);
            if (NSString* said = a.count == 2 ? Str(a[1]) : nil) {
                [answers addObject:said];
            }
        }
    }
    for (id item in entries) {
        NSDictionary* e = Obj(item);
        NSString* lid = Str(e[@"id"]);
        NSString* category = Str(e[@"category"]);
        if (lid == nil || category == nil) {
            continue;
        }
        // A line given to a soldier by the overlay is said whatever its tags.
        const bool mine = [assigned containsObject:lid];
        bool reused = [Str(e[@"speaker"]) isEqualToString:@"enemy"];
        for (const char* c : kNeverReused) {
            reused = reused && std::strcmp(category.UTF8String, c) != 0;
        }
        if (!reused && !mine) {
            continue;
        }
        bool fits = true;
        int chef = 0;
        for (id tag in Arr(e[@"fit"])) {
            NSString* f = Str(tag);
            if (f == nil || f.length == 0) {
                continue;
            }
            if ([f isEqualToString:@"chef"]) {
                chef = 1;
            } else if ([f rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location ==
                       NSNotFound) {
                fits = fits && f.intValue == mission;  // a mission's folder number
            } else {
                fits = fits && [tags containsObject:f];
            }
        }
        NSDictionary* how = Obj(said[lid]);
        if ((!fits && !mine) || how == nil) {
            continue;
        }
        NativeSpeechLine line;
        std::memset(&line, 0, sizeof(line));
        std::snprintf(line.id, sizeof(line.id), "%s", lid.UTF8String);
        std::snprintf(line.category, sizeof(line.category), "%s", category.UTF8String);
        line.chef = chef;
        line.assigned = mine ? 1 : 0;
        line.answer = [answers containsObject:lid] ? 1 : 0;
        line.seconds = [how[@"seconds"] floatValue];
        for (id r in Arr(e[@"ranks"])) {
            for (int k = 0; k < NATIVE_RANK_COUNT; k++) {
                if ([Str(r) isEqualToString:@(kRankNames[k])]) {
                    line.ranks |= 1 << k;
                }
            }
        }
        bool scriptedHere = false;
        std::vector<NativeSpeechSource> own, rest;
        for (id src in Arr(how[@"sources"])) {
            NSArray* a = Arr(src);
            NativeSpeechSource s;
            if (a.count < 6 || !ParseStage(Str(a[0]), &s.mission, &s.stage)) {
                continue;
            }
            s.bank = [a[1] intValue];
            s.event = [a[2] intValue];
            s.category = [a[3] intValue];
            s.variant = [a[4] intValue];
            bool home = s.mission == mission && s.stage == stage;
            if (home && [a[5] intValue] != 0) {
                scriptedHere = true;
            }
            (home ? own : rest).push_back(s);
        }
        // Only in voice sets: [stage, bank, category, patch].
        for (id src in Arr(how[@"pool"])) {
            NSArray* a = Arr(src);
            NativeSpeechSource s;
            if (a.count < 4 || !ParseStage(Str(a[0]), &s.mission, &s.stage)) {
                continue;
            }
            s.bank = [a[1] intValue];
            s.event = 15;
            s.category = [a[2] intValue];
            s.variant = [a[3] intValue];
            (s.mission == mission && s.stage == stage ? own : rest).push_back(s);
        }
        if ((scriptedHere || line.ranks == 0) && !mine) {
            continue;  // its own script says it here; or nobody may
        }
        for (const auto* list : {&own, &rest}) {
            for (const NativeSpeechSource& s : *list) {
                if (line.numSources < NATIVE_SPEECH_MAX_SOURCES) {
                    line.sources[line.numSources++] = s;
                }
            }
        }
        if (line.numSources == 0) {
            continue;
        }
        if (t.numLines == NATIVE_SPEECH_MAX_LINES) {
            error = "more than " + std::to_string(NATIVE_SPEECH_MAX_LINES) + " lines fit";
            return false;
        }
        t.lines[t.numLines++] = line;
    }
    // Conversations whose every line is one of the stage's.
    for (id item in Arr(lines[@"conversations"])) {
        NSDictionary* c = Obj(item);
        NSArray* turns = Arr(c[@"turns"]);
        if (c == nil || turns.count < 2 || turns.count > NATIVE_SPEECH_MAX_TURNS ||
            t.numConversations == NATIVE_SPEECH_MAX_CONVERSATIONS) {
            continue;
        }
        NativeSpeechConversation conv;
        std::memset(&conv, 0, sizeof(conv));
        std::snprintf(conv.id, sizeof(conv.id), "%s", Str(c[@"id"]) != nil ? Str(c[@"id"]).UTF8String : "?");
        bool all = true;
        for (id turn in turns) {
            NSArray* a = Arr(turn);
            NSString* slot = a.count == 2 ? Str(a[0]) : nil;
            NSString* lid = a.count == 2 ? Str(a[1]) : nil;
            bool found = false;
            for (int i = 0; i < t.numLines && lid != nil && !found; i++) {
                found = std::strcmp(t.lines[i].id, lid.UTF8String) == 0;
            }
            if (!found || slot.length != 1 || [slot characterAtIndex:0] < 'A' || [slot characterAtIndex:0] > 'C') {
                all = false;
                break;
            }
            conv.slots[conv.numTurns] = [slot characterAtIndex:0] - 'A';
            std::snprintf(conv.lines[conv.numTurns], NATIVE_SPEECH_NAME, "%s", lid.UTF8String);
            conv.numTurns++;
        }
        if (all) {
            t.conversations[t.numConversations++] = conv;
        }
    }
    for (id item in Arr(lines[@"patterns"])) {
        NSDictionary* pat = Obj(item);
        NSString* first = Str(pat[@"first"]);
        NSString* then = Str(pat[@"then"]);
        if (first != nil && then != nil && t.numPatterns < NATIVE_SPEECH_MAX_PATTERNS) {
            std::snprintf(t.patterns[t.numPatterns].first, NATIVE_SPEECH_NAME, "%s", first.UTF8String);
            std::snprintf(t.patterns[t.numPatterns].then, NATIVE_SPEECH_NAME, "%s", then.UTF8String);
            t.numPatterns++;
        }
    }
    for (id item in Arr(lines[@"sceneScripts"])) {
        if (Str(item) != nil && t.numSceneScripts < 24) {
            std::snprintf(t.sceneScripts[t.numSceneScripts++], NATIVE_SPEECH_NAME, "%s", Str(item).UTF8String);
        }
    }
    for (id b in Arr(Obj(addresses[@"voiceSets"])[@(here)])) {
        if (t.numVoiceSets < NATIVE_SPEECH_MAX_VOICE_SETS) {
            t.voiceSets[t.numVoiceSets++] = [b intValue];
        }
    }
    t.characterBank = [Obj(addresses[@"characterSets"])[@(here)] intValue];
    return true;
}

}  // namespace

extern "C" const NativeSpeechTable* NativeSpeechLinesFor(int mission, int stage) {
    static NativeSpeechTable s_table;
    const std::string linesPath = SpeechPath("lines.json");
    const std::string addressesPath = SpeechPath("addresses.json");
    if (linesPath.empty() || addressesPath.empty()) {
        std::fprintf(stderr, "frontline: speech: no content/speech/%s; the speech director is off\n",
                     linesPath.empty() ? "lines.json" : "addresses.json");
        return nullptr;
    }
    std::string error;
    bool ok = false;
    @autoreleasepool {
        NSDictionary* lines = ReadObject(linesPath, error);
        NSDictionary* addresses = lines != nil ? ReadObject(addressesPath, error) : nil;
        ok = addresses != nil && Build(lines, addresses, mission, stage, s_table, error);
    }
    if (!ok) {
        std::fprintf(stderr, "frontline: speech: %s; the speech director is off\n", error.c_str());
        return nullptr;
    }
    return &s_table;
}

extern "C" int NativeLevelSpeech(int mission, int stage, const NativeSpeechAssignment** out) {
    static std::vector<NativeSpeechAssignment> s_assignments;
    s_assignments = Assignments(mission, stage);
    *out = s_assignments.empty() ? nullptr : s_assignments.data();
    return (int)s_assignments.size();
}

extern "C" int NativeSpeechFind(const char* id, NativeSpeechSource* out, float* seconds) {
    std::memset(out, 0, sizeof(*out));
    std::string error;
    @autoreleasepool {
        static NSDictionary* s_said = Obj(ReadObject(SpeechPath("addresses.json"), error)[@"lines"]);
        NSDictionary* how = Obj(s_said[@(id)]);
        NSArray* source = Arr(Arr(how[@"sources"]).firstObject);  // [stage, bank, event, category, variant, ...]
        if (source.count < 5 || !ParseStage(Str(source[0]), &out->mission, &out->stage)) {
            return 0;
        }
        out->bank = [source[1] intValue];
        out->event = [source[2] intValue];
        out->category = [source[3] intValue];
        out->variant = [source[4] intValue];
        *seconds = [how[@"seconds"] floatValue];
    }
    return 1;
}

extern "C" const NativeDeathTaunt* NativeSpeechDeathTaunts(int* count) {
    static NativeDeathTaunt s_phrases[NATIVE_DEATH_TAUNT_PHRASES];
    static int s_count = -1;
    if (s_count >= 0) {
        *count = s_count;
        return s_phrases;
    }
    s_count = 0;
    std::string error;
    @autoreleasepool {
        NSDictionary* lines = ReadObject(SpeechPath("lines.json"), error);
        NSDictionary* said = lines != nil ? Obj(ReadObject(SpeechPath("addresses.json"), error)[@"lines"]) : nil;
        for (id item in Arr(lines[@"deathTaunts"])) {
            if (s_count == NATIVE_DEATH_TAUNT_PHRASES) {
                break;
            }
            NativeDeathTaunt& phrase = s_phrases[s_count];
            std::memset(&phrase, 0, sizeof(phrase));
            // Its recordings' ids, or {"lines": ids, "text": its own subtitle}.
            NSDictionary* written = Obj(item);
            if (NSString* text = Str(written[@"text"])) {
                std::snprintf(phrase.text, sizeof(phrase.text), "%s", text.UTF8String);
            }
            for (id name in Arr(written != nil ? written[@"lines"] : item)) {
                NSDictionary* how = Str(name) != nil ? Obj(said[name]) : nil;
                // [stage, bank, event, category, variant, ...] or, in a voice
                // set, [stage, bank, category, patch].
                NSArray* source = Arr(Arr(how[@"sources"]).firstObject);
                NSArray* pool = Arr(Arr(how[@"pool"]).firstObject);
                NativeDeathTauntLine line;
                std::memset(&line, 0, sizeof(line));
                NativeSpeechSource& s = line.source;
                if (source.count >= 5 && ParseStage(Str(source[0]), &s.mission, &s.stage)) {
                    s.bank = [source[1] intValue];
                    s.event = [source[2] intValue];
                    s.category = [source[3] intValue];
                    s.variant = [source[4] intValue];
                } else if (pool.count >= 4 && ParseStage(Str(pool[0]), &s.mission, &s.stage)) {
                    s.bank = [pool[1] intValue];
                    s.event = 15;
                    s.category = [pool[2] intValue];
                    s.variant = [pool[3] intValue];
                } else {
                    std::fprintf(stderr, "frontline: speech: death taunt %s has no address\n",
                                 Str(name) != nil ? Str(name).UTF8String : "?");
                    continue;
                }
                if (phrase.numLines == NATIVE_DEATH_TAUNT_LINES) {
                    break;
                }
                std::snprintf(line.id, sizeof(line.id), "%s", Str(name).UTF8String);
                line.seconds = [how[@"seconds"] floatValue];
                phrase.lines[phrase.numLines++] = line;
            }
            if (phrase.numLines > 0) {
                s_count++;
            }
        }
    }
    if (!error.empty()) {
        std::fprintf(stderr, "frontline: speech: %s; no death taunts\n", error.c_str());
    }
    *count = s_count;
    return s_phrases;
}
