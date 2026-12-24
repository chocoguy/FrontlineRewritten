// Rewritten's text overrides: content/text/strings.json (the message table,
// chars.bum: objectives, HQ hints, prompts) and content/text/subtitles.json
// (the voice lines' subtitles, kept in the levels' sound banks). The format
// is in content/text/README.md; the hooks are in frontline/hooks.h.
//
// The files are read again each time the game loads its message table (the
// shell and every stage), so an edit shows from the next stage start. The
// game's text is Latin-1: the files' UTF-8 is converted, with typographic
// quotes, dashes and ellipses made plain, and anything else becoming '?'.

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "frontline/hooks.h"

namespace {

constexpr const char* kStrings = "strings.json";
constexpr const char* kSubtitles = "subtitles.json";
constexpr const char* kBriefings = "briefings.json";

// The game's message table keeps a string's length in a byte.
constexpr size_t kMaxString = 255;

struct BriefingPage {
    std::vector<std::string> titles;
    std::string text;
};

struct Overrides {
    std::map<int, std::string> strings;
    int stringCount = 0;  // one past the highest index set
    std::map<std::string, std::string> lines;  // every stage's
    std::map<std::string, std::map<std::string, std::string>> stages;  // "4_1" -> its own
    std::map<std::string, std::vector<BriefingPage>> briefings;               // by stage
};

Overrides s_text;

// FRONTLINE_TEXT_TRACE=1: every subtitle as it shows, and each message and
// subtitle replaced.
bool Trace() {
    static const bool on = [] {
        const char* v = std::getenv("FRONTLINE_TEXT_TRACE");
        return v != nullptr && std::atoi(v) != 0;
    }();
    return on;
}

// Where the files are looked for, first found wins: FRONTLINE_TEXT, the
// source tree's content/text (editor builds), the app's text/ resources.
std::vector<std::string> Folders() {
    std::vector<std::string> folders;
    if (const char* env = std::getenv("FRONTLINE_TEXT"); env != nullptr && *env != 0) {
        folders.push_back(env);
    }
#if defined(FRONTLINE_SOURCE_TEXT)
    folders.push_back(FRONTLINE_SOURCE_TEXT);
#endif
    @autoreleasepool {
        if (NSString* resources = NSBundle.mainBundle.resourcePath) {
            folders.push_back(std::string(resources.UTF8String) + "/text");
        }
    }
    return folders;
}

std::string ReadPath(const char* name) {
    for (const std::string& folder : Folders()) {
        std::string path = folder + "/" + name;
        if ([NSFileManager.defaultManager fileExistsAtPath:@(path.c_str())]) {
            return path;
        }
    }
    return "";
}

// UTF-8 to the game's Latin-1.
std::string ToGame(NSString* s) {
    std::string out;
    for (NSUInteger i = 0; i < s.length; i++) {
        unichar c = [s characterAtIndex:i];
        switch (c) {
        case 0x2018: case 0x2019: case 0x201A: case 0x2032: out += '\''; continue;
        case 0x201C: case 0x201D: case 0x201E: case 0x2033: out += '"'; continue;
        case 0x2013: case 0x2014: case 0x2212: out += '-'; continue;
        case 0x2026: out += "..."; continue;
        case 0x00A0: out += ' '; continue;
        }
        if (c == '\n' || c == '\t') {
            out += ' ';
        } else if (c >= 0x20 && c <= 0xFF && !(c >= 0x7F && c < 0xA0)) {
            out += (char)c;
        } else {
            if (CFStringIsSurrogateHighCharacter(c)) {
                i++;
            }
            out += '?';
        }
    }
    return out;
}

// A replacement: a string, or an object with "text" (and any notes).
bool Replacement(id value, std::string& out) {
    if ([value isKindOfClass:NSDictionary.class]) {
        value = ((NSDictionary*)value)[@"text"];
    }
    if (![value isKindOfClass:NSString.class]) {
        return false;
    }
    out = ToGame(value);
    return true;
}

// A string's number: "30", "0x2F4".
bool Index(NSString* key, int& out) {
    const char* s = key.UTF8String;
    char* end = nullptr;
    long v = std::strtol(s, &end, 0);
    if (end == s || *end != 0 || v < 0 || v > 0xFFFF) {
        return false;
    }
    out = (int)v;
    return true;
}

NSDictionary* ReadJSON(const char* name, const char* format) {
    const std::string path = ReadPath(name);
    if (path.empty()) {
        return nil;
    }
    NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
    NSError* error = nil;
    id root = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&error] : nil;
    if (![root isKindOfClass:NSDictionary.class]) {
        std::fprintf(stderr, "frontline: text: %s: %s\n", path.c_str(),
                     error != nil ? error.localizedDescription.UTF8String : "not a JSON object");
        return nil;
    }
    id f = root[@"format"];
    if (f != nil && !([f isKindOfClass:NSString.class] && [(NSString*)f isEqualToString:@(format)])) {
        std::fprintf(stderr, "frontline: text: %s: \"format\" isn't \"%s\"\n", path.c_str(), format);
        return nil;
    }
    return root;
}

void ReadLines(NSDictionary* from, std::map<std::string, std::string>& to, const char* where) {
    for (id key in from) {
        std::string text;
        if (![key isKindOfClass:NSString.class] || !Replacement(from[key], text)) {
            std::fprintf(stderr, "frontline: text: subtitles.json %s: \"%s\" skipped (not a string or {\"text\"})\n",
                         where, [key description].UTF8String);
            continue;
        }
        to[ToGame(key)] = text;
    }
}

void Reload() {
    s_text = Overrides();
    @autoreleasepool {
        if (NSDictionary* root = ReadJSON(kStrings, "frontline-text-strings")) {
            id strings = root[@"strings"];
            if ([strings isKindOfClass:NSDictionary.class]) {
                for (id key in (NSDictionary*)strings) {
                    int index;
                    std::string text;
                    if (![key isKindOfClass:NSString.class] || !Index(key, index) ||
                        !Replacement(((NSDictionary*)strings)[key], text)) {
                        std::fprintf(stderr, "frontline: text: strings.json: \"%s\" skipped\n",
                                     [key description].UTF8String);
                        continue;
                    }
                    if (text.size() > kMaxString) {
                        std::fprintf(stderr, "frontline: text: strings.json: %d cut to %zu characters\n", index,
                                     kMaxString);
                        text.resize(kMaxString);
                    }
                    s_text.strings[index] = text;
                    s_text.stringCount = std::max(s_text.stringCount, index + 1);
                }
            }
        }
        if (NSDictionary* root = ReadJSON(kSubtitles, "frontline-text-subtitles")) {
            if (id lines = root[@"lines"]; [lines isKindOfClass:NSDictionary.class]) {
                ReadLines(lines, s_text.lines, "\"lines\"");
            }
            if (id stages = root[@"stages"]; [stages isKindOfClass:NSDictionary.class]) {
                for (id stage in (NSDictionary*)stages) {
                    id lines = ((NSDictionary*)stages)[stage];
                    if ([stage isKindOfClass:NSString.class] && [lines isKindOfClass:NSDictionary.class]) {
                        ReadLines(lines, s_text.stages[[stage UTF8String]],
                                  (std::string("stage ") + [stage UTF8String]).c_str());
                    }
                }
            }
        }
    }
    @autoreleasepool {
        NSDictionary* root = ReadJSON(kBriefings, "frontline-text-briefings");
        NSDictionary* stages = root[@"stages"];
        if ([stages isKindOfClass:NSDictionary.class]) {
            for (NSString* stage in stages) {
                NSArray* pages = stages[stage];
                if (![pages isKindOfClass:NSArray.class]) {
                    continue;
                }
                for (NSDictionary* page in pages) {
                    BriefingPage out;
                    if (![page isKindOfClass:NSDictionary.class] || ![page[@"text"] isKindOfClass:NSString.class]) {
                        std::fprintf(stderr, "frontline: text: %s: a page of %s has no text\n", kBriefings,
                                     stage.UTF8String);
                        continue;
                    }
                    for (NSString* paragraph in [page[@"text"] componentsSeparatedByString:@"\n"]) {
                        out.text += (out.text.empty() ? "" : "\n") + ToGame(paragraph);
                    }
                    if ([page[@"titles"] isKindOfClass:NSArray.class]) {
                        for (id title in (NSArray*)page[@"titles"]) {
                            if ([title isKindOfClass:NSString.class] && out.titles.size() < NATIVE_BRIEFING_TEXT) {
                                out.titles.push_back(ToGame(title));
                            }
                        }
                    }
                    s_text.briefings[stage.UTF8String].push_back(std::move(out));
                }
            }
        }
    }
    size_t stageLines = 0;
    for (auto& [_, lines] : s_text.stages) {
        stageLines += lines.size();
    }
    if (!s_text.strings.empty() || !s_text.lines.empty() || stageLines != 0) {
        std::fprintf(stderr, "frontline: text: %zu string(s), %zu subtitle(s), %zu stage subtitle(s) overridden\n",
                     s_text.strings.size(), s_text.lines.size(), stageLines);
    }
}

}  // namespace

extern "C" int NativeTextReload(void) {
    Reload();
    return s_text.stringCount;
}

extern "C" const char* NativeTextString(int index) {
    auto it = s_text.strings.find(index);
    return it != s_text.strings.end() ? it->second.c_str() : nullptr;
}

extern "C" void NativeTextTraceString(int index, const char* original, const char* text) {
    if (Trace()) {
        std::fprintf(stderr, "frontline: text: message %d (0x%03X): \"%s\" -> \"%s\"\n", index, index,
                     original != nullptr ? original : "(new)", text);
    }
}

extern "C" const char* NativeTextBriefing(int mission, int stage, int page, int part) {
    char key[16];
    std::snprintf(key, sizeof(key), "%d_%d", mission, stage);
    const auto at = s_text.briefings.find(key);
    if (at == s_text.briefings.end() || page < 0 || page >= (int)at->second.size()) {
        return nullptr;
    }
    const BriefingPage& of = at->second[(size_t)page];
    if (part == NATIVE_BRIEFING_TEXT) {
        return of.text.c_str();
    }
    return part >= 0 && part < (int)of.titles.size() ? of.titles[(size_t)part].c_str() : nullptr;
}

extern "C" const char* NativeTextSubtitle(int mission, int stage, const char* text) {
    if (text == nullptr) {
        return nullptr;
    }
    char key[16];
    std::snprintf(key, sizeof(key), "%d_%d", mission, stage);
    const char* out = nullptr;
    if (auto s = s_text.stages.find(key); s != s_text.stages.end()) {
        if (auto it = s->second.find(text); it != s->second.end()) {
            out = it->second.c_str();
        }
    }
    if (out == nullptr) {
        if (auto it = s_text.lines.find(text); it != s_text.lines.end()) {
            out = it->second.c_str();
        }
    }
    if (Trace()) {
        if (out != nullptr) {
            std::fprintf(stderr, "frontline: text: subtitle %s: \"%s\" -> \"%s\"\n", key, text, out);
        } else {
            std::fprintf(stderr, "frontline: text: subtitle %s: \"%s\"\n", key, text);
        }
    }
    return out;
}
