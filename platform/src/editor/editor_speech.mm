// The level editor's Speech window (editor_speech.h).
//
// Three tabs:
// - Lines: the tagged lines (filters: stage, category, untagged, usable,
//   text), each with a play button; the selected line's subtitle, sources and
//   tags (category, ranks, voice, fit, note). Keys 1-9 give the selected line
//   voice V01-V09 (the voices list's first nine), move to the next line the
//   filters show and play it: the listening pass, one key a line.
// - Voice sets: each Load bank's event-15 shouts (one speaker each), with a
//   play button per category and a voice.
// - Voices: the voices tagged so far (an id and a description).
// The document is lines.json as a JSON tree: saving writes back only the
// tags this window edits (lines' category, ranks, fit, voice, note; voice
// sets' voice; the voices list), so everything else stays as it was.

#include "editor/editor_speech.h"

#if FRONTLINE_EDITOR

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "editor/editor_internal.h"
#include "imgui.h"

namespace frontline::editor {
namespace {

const ImVec4 kWarn(1.0f, 0.7f, 0.3f, 1.0f);
const ImVec4 kGood(0.5f, 0.9f, 0.5f, 1.0f);
const ImVec4 kDim(0.6f, 0.6f, 0.6f, 1.0f);
const char* const kRanks[] = {"contractor", "grunt", "guard", "nco", "officer"};
const char kRankLetters[] = "CGUNO";
const char* const kNeverReused[] = {"story", "pa", "civilian"};
const char* const kShoutNames[] = {"pain", "death", "shout", "cover", "grenade", "suspicious", "melee", "alarm",
                                   "fall", "other"};

// --- the tags this window edits -----------------------------------------------------------

const NativeEditorFrame* g_frame;  // this frame's (for LineDetails' owners)

struct LineTags {
    std::string id, category, voice, note;
    unsigned ranks = 0;  // bit i: kRanks[i]
    std::vector<std::string> fit;
    bool operator==(const LineTags& o) const {
        return id == o.id && category == o.category && voice == o.voice && note == o.note && ranks == o.ranks &&
               fit == o.fit;
    }
};
struct Voice {
    std::string id, description;
    bool operator==(const Voice& o) const { return id == o.id && description == o.description; }
};
struct SetTag {
    std::string source, voice;
    bool operator==(const SetTag& o) const { return source == o.source && voice == o.voice; }
};
struct State {
    std::vector<LineTags> lines;
    std::vector<Voice> voices;
    std::vector<SetTag> sets;
    bool operator==(const State& o) const { return lines == o.lines && voices == o.voices && sets == o.sets; }
};

// What the catalog says of a line (read-only).
struct LineInfo {
    std::string text;
    float seconds = 0;
    int color = 0;
    bool optional = false;
    bool pool = false;
    std::vector<std::string> sources;  // "<stage>:<bank>:<patch>"
};
// A voice set's shouts: category (1-10) -> patches.
struct SetInfo {
    std::map<int, std::vector<int>> patches;
};

std::string Text(id value) { return [value isKindOfClass:NSString.class] ? [(NSString*)value UTF8String] : ""; }

std::string LinesPath() {
    if (const char* env = std::getenv("FRONTLINE_SPEECH_LINES"); env != nullptr && *env != 0) {
        return env;
    }
#if defined(FRONTLINE_SOURCE_LEVELS)
    return std::string(FRONTLINE_SOURCE_LEVELS) + "/../speech/lines.json";
#else
    return "";
#endif
}

std::string CatalogPath() {
#if defined(FRONTLINE_SOURCE_LEVELS)
    return std::string(FRONTLINE_SOURCE_LEVELS) + "/../../build/speech/catalog.json";
#else
    return "";
#endif
}

NSMutableDictionary* ReadJSON(const std::string& path, std::string& error) {
    NSData* data = [NSData dataWithContentsOfFile:@(path.c_str())];
    if (data == nil) {
        error = "can't read " + path;
        return nil;
    }
    NSError* e = nil;
    id root = [NSJSONSerialization JSONObjectWithData:data options:NSJSONReadingMutableContainers error:&e];
    if (![root isKindOfClass:NSMutableDictionary.class]) {
        error = path + ": " + (e != nil ? e.localizedDescription.UTF8String : "not a JSON object");
        return nil;
    }
    return root;
}

class SpeechDocument {
public:
    State state;
    std::vector<std::string> categories;
    std::vector<std::string> stages;  // stages with lines
    std::map<std::string, LineInfo> info;
    std::map<std::string, SetInfo> setInfo;
    std::string status;
    std::string catalogStatus;  // why there are no subtitles, if there aren't
    bool loaded = false;

    void Load() {
        loaded = true;
        state = State();
        categories.clear();
        info.clear();
        setInfo.clear();
        m_path = LinesPath();
        std::string error;
        NSMutableDictionary* root = m_path.empty() ? nil : ReadJSON(m_path, error);
        if (root == nil) {
            status = m_path.empty() ? "This build has no content folder" : error;
            return;
        }
        NSDictionary* cats = root[@"categories"];
        for (NSString* k in [cats.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            categories.push_back(k.UTF8String);
        }
        for (NSDictionary* v in root[@"voices"]) {
            state.voices.push_back({Text(v[@"id"]), Text(v[@"description"])});
        }
        for (NSDictionary* e in root[@"lines"]) {
            LineTags t;
            t.id = Text(e[@"id"]);
            t.category = Text(e[@"category"]);
            t.voice = Text(e[@"voice"]);
            t.note = Text(e[@"note"]);
            for (NSString* r in e[@"ranks"]) {
                for (int i = 0; i < 5; i++) {
                    if (Text(r) == kRanks[i]) {
                        t.ranks |= 1u << i;
                    }
                }
            }
            for (NSString* f in e[@"fit"]) {
                t.fit.push_back(Text(f));
            }
            state.lines.push_back(t);
        }
        for (NSDictionary* v in root[@"voiceSets"]) {
            state.sets.push_back({Text(v[@"source"]), Text(v[@"voice"])});
        }
        LoadCatalog();
        for (const LineTags& t : state.lines) {
            std::string st = t.id.substr(0, t.id.find(':'));
            if (std::find(stages.begin(), stages.end(), st) == stages.end()) {
                stages.push_back(st);
            }
        }
        m_saved = state;
        m_undo.clear();
        m_redo.clear();
        status = "Loaded " + std::to_string(state.lines.size()) + " lines from " + m_path;
    }

    bool Save() {
        std::string error;
        @autoreleasepool {
            NSMutableDictionary* root = ReadJSON(m_path, error);
            if (root == nil) {
                status = "Couldn't save: " + error;
                return false;
            }
            std::map<std::string, const LineTags*> byId;
            for (const LineTags& t : state.lines) {
                byId[t.id] = &t;
            }
            for (NSMutableDictionary* e in root[@"lines"]) {
                auto it = byId.find(Text(e[@"id"]));
                if (it == byId.end()) {
                    continue;
                }
                const LineTags& t = *it->second;
                e[@"category"] = @(t.category.c_str());
                e[@"voice"] = @(t.voice.c_str());
                NSMutableArray* ranks = [NSMutableArray array];
                for (int i = 0; i < 5; i++) {
                    if (t.ranks & (1u << i)) {
                        [ranks addObject:@(kRanks[i])];
                    }
                }
                e[@"ranks"] = ranks;
                NSMutableArray* fit = [NSMutableArray array];
                for (const std::string& f : t.fit) {
                    [fit addObject:@(f.c_str())];
                }
                e[@"fit"] = fit;
                if (t.note.empty()) {
                    [e removeObjectForKey:@"note"];
                } else {
                    e[@"note"] = @(t.note.c_str());
                }
            }
            NSMutableArray* voices = [NSMutableArray array];
            for (const Voice& v : state.voices) {
                [voices addObject:@{@"id" : @(v.id.c_str()), @"description" : @(v.description.c_str())}];
            }
            root[@"voices"] = voices;
            std::map<std::string, std::string> setVoice;
            for (const SetTag& s : state.sets) {
                setVoice[s.source] = s.voice;
            }
            for (NSMutableDictionary* v in root[@"voiceSets"]) {
                auto it = setVoice.find(Text(v[@"source"]));
                if (it != setVoice.end()) {
                    v[@"voice"] = @(it->second.c_str());
                }
            }
            NSError* e = nil;
            NSData* data = [NSJSONSerialization
                dataWithJSONObject:root
                           options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys |
                                   NSJSONWritingWithoutEscapingSlashes
                             error:&e];
            if (data == nil || ![data writeToFile:@(m_path.c_str()) options:NSDataWritingAtomic error:&e]) {
                status = "Couldn't save " + m_path + ": " + (e != nil ? e.localizedDescription.UTF8String : "?");
                return false;
            }
        }
        m_saved = state;
        status = "Saved " + m_path;
        return true;
    }

    bool Dirty() const { return !(state == m_saved); }
    void Checkpoint() {
        m_undo.push_back(state);
        m_redo.clear();
    }
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }
    void Undo() {
        if (!m_undo.empty()) {
            m_redo.push_back(state);
            state = m_undo.back();
            m_undo.pop_back();
        }
    }
    void Redo() {
        if (!m_redo.empty()) {
            m_undo.push_back(state);
            state = m_redo.back();
            m_redo.pop_back();
        }
    }
    const std::string& Path() const { return m_path; }

    // The catalog again when its file changed since it was read (checked now
    // and then): tools/speech.py catalog may run while the window is open.
    void ReloadCatalogIfChanged() {
        if (CatalogTime() != m_catalogTime) {
            LoadCatalog();
        }
    }

private:
    static double CatalogTime() {
        NSDictionary* attributes = [NSFileManager.defaultManager attributesOfItemAtPath:@(CatalogPath().c_str())
                                                                                  error:nil];
        return attributes != nil ? attributes.fileModificationDate.timeIntervalSince1970 : 0;
    }

    void LoadCatalog() {
        info.clear();
        setInfo.clear();
        m_catalogTime = CatalogTime();
        std::string error;
        NSMutableDictionary* root = ReadJSON(CatalogPath(), error);
        if (root == nil) {
            catalogStatus = "No subtitles: run python3 tools/speech.py catalog (" + error + ")";
            return;
        }
        for (NSDictionary* l in root[@"lines"]) {
            const std::string lid = Text(l[@"id"]);
            LineInfo li;
            li.text = Text(l[@"text"]);
            li.seconds = [l[@"seconds"] floatValue];
            li.color = [l[@"color"] intValue];
            li.optional = [l[@"optional"] boolValue];
            bool allPool = true;
            for (NSDictionary* s in l[@"sources"]) {
                char key[64];
                std::snprintf(key, sizeof(key), "%s:%d:%d", Text(s[@"stage"]).c_str(), [s[@"bank"] intValue],
                              [s[@"patch"] intValue]);
                li.sources.push_back(key);
                NSArray* says = s[@"says"];
                if (says.count > 0) {
                    allPool = false;
                }
                char set[32];
                std::snprintf(set, sizeof(set), "%s:%d", Text(s[@"stage"]).c_str(), [s[@"bank"] intValue]);
                for (NSArray* p in s[@"pool"]) {
                    setInfo[set].patches[[p[1] intValue]].push_back([s[@"patch"] intValue]);
                }
            }
            li.pool = allPool;
            if (!li.text.empty()) {
                info[lid] = li;
            }
        }
        catalogStatus = info.empty() ? "No subtitles in " + CatalogPath() + ": run python3 tools/speech.py catalog" : "";
    }

    State m_saved;
    std::vector<State> m_undo, m_redo;
    std::string m_path;
    double m_catalogTime = 0;
};

SpeechDocument& Doc() {
    static SpeechDocument doc;
    if (!doc.loaded) {
        doc.Load();
    }
    return doc;
}

// --- helpers ------------------------------------------------------------------------------

bool ParseSource(const std::string& s, int* mission, int* stage, int* bank, int* patch) {
    return std::sscanf(s.c_str(), "%d_%d:%d:%d", mission, stage, bank, patch) == 4;
}

void Play(const std::string& source) {
    int m, s, b, p;
    if (ParseSource(source, &m, &s, &b, &p)) {
        Audition(m, s, b, p, false);
    }
}

bool NeverReused(const std::string& category) {
    for (const char* c : kNeverReused) {
        if (category == c) {
            return true;
        }
    }
    return false;
}

std::string RankLetters(unsigned ranks) {
    std::string out;
    for (int i = 0; i < 5; i++) {
        if (ranks & (1u << i)) {
            out += kRankLetters[i];
        }
    }
    return out.empty() ? "-" : out;
}

std::string Lower(std::string s) {
    for (char& c : s) {
        c = (char)std::tolower((unsigned char)c);
    }
    return s;
}

std::string NextVoiceId(const State& st) {
    for (int n = 1;; n++) {
        char id[8];
        std::snprintf(id, sizeof(id), "V%02d", n);
        bool used = false;
        for (const Voice& v : st.voices) {
            used = used || v.id == id;
        }
        if (!used) {
            return id;
        }
    }
}

// A voice combo; true when the value changes (Checkpoint already taken).
bool VoiceCombo(const char* label, SpeechDocument& doc, std::string& voice) {
    bool changed = false;
    if (ImGui::BeginCombo(label, voice.empty() ? "(untagged: any voice)" : voice.c_str())) {
        if (ImGui::Selectable("(untagged: any voice)", voice.empty()) && !voice.empty()) {
            doc.Checkpoint();
            voice.clear();
            changed = true;
        }
        for (const Voice& v : doc.state.voices) {
            std::string name = v.id + (v.description.empty() ? "" : "  " + v.description);
            if (ImGui::Selectable(name.c_str(), voice == v.id) && voice != v.id) {
                doc.Checkpoint();
                voice = v.id;
                changed = true;
            }
        }
        if (ImGui::Selectable("+ new voice")) {
            doc.Checkpoint();
            std::string id = NextVoiceId(doc.state);
            doc.state.voices.push_back({id, ""});
            voice = id;
            changed = true;
        }
        ImGui::EndCombo();
    }
    return changed;
}

// --- the tabs -----------------------------------------------------------------------------

int g_stageFilter = 0;     // 0: all, else stages[i - 1]
int g_categoryFilter = 0;  // 0: all, else categories[i - 1]
bool g_untaggedOnly = false;
bool g_usableOnly = true;
char g_textFilter[64];
int g_selected = -1;  // index into state.lines
bool g_scrollToSelected = false;

bool Shown(const SpeechDocument& doc, const LineTags& t) {
    if (g_stageFilter > 0 && t.id.compare(0, doc.stages[g_stageFilter - 1].size() + 1,
                                          doc.stages[g_stageFilter - 1] + ":") != 0) {
        return false;
    }
    if (g_categoryFilter > 0 && t.category != doc.categories[g_categoryFilter - 1]) {
        return false;
    }
    if (g_untaggedOnly && !t.voice.empty()) {
        return false;
    }
    if (g_usableOnly && NeverReused(t.category)) {
        return false;
    }
    if (g_textFilter[0] != 0) {
        auto it = doc.info.find(t.id);
        const std::string text = it != doc.info.end() ? it->second.text : "";
        if (Lower(text + " " + t.id).find(Lower(g_textFilter)) == std::string::npos) {
            return false;
        }
    }
    return true;
}

// The next shown line after `from` (wrapping), or -1.
int NextShown(const SpeechDocument& doc, int from) {
    const int n = (int)doc.state.lines.size();
    for (int k = 1; k <= n; k++) {
        int i = (from + k + n) % n;
        if (Shown(doc, doc.state.lines[i])) {
            return i;
        }
    }
    return -1;
}

void PlayLine(const SpeechDocument& doc, const LineTags& t) {
    auto it = doc.info.find(t.id);
    Play(it != doc.info.end() && !it->second.sources.empty() ? it->second.sources[0] : t.id);
}

void Filters(SpeechDocument& doc) {
    ImGui::SetNextItemWidth(90);
    std::string stageLabel = g_stageFilter == 0 ? "all stages" : doc.stages[g_stageFilter - 1];
    if (ImGui::BeginCombo("##stage", stageLabel.c_str())) {
        if (ImGui::Selectable("all stages", g_stageFilter == 0)) {
            g_stageFilter = 0;
        }
        for (int i = 0; i < (int)doc.stages.size(); i++) {
            if (ImGui::Selectable(doc.stages[i].c_str(), g_stageFilter == i + 1)) {
                g_stageFilter = i + 1;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    std::string catLabel = g_categoryFilter == 0 ? "all categories" : doc.categories[g_categoryFilter - 1];
    if (ImGui::BeginCombo("##category", catLabel.c_str())) {
        if (ImGui::Selectable("all categories", g_categoryFilter == 0)) {
            g_categoryFilter = 0;
        }
        for (int i = 0; i < (int)doc.categories.size(); i++) {
            if (ImGui::Selectable(doc.categories[i].c_str(), g_categoryFilter == i + 1)) {
                g_categoryFilter = i + 1;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox("untagged", &g_untaggedOnly);
    ImGui::SameLine();
    ImGui::Checkbox("usable", &g_usableOnly);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##text", "find text", g_textFilter, sizeof(g_textFilter));
}

void LineDetails(SpeechDocument& doc, LineTags& t) {
    auto it = doc.info.find(t.id);
    if (it != doc.info.end()) {
        const LineInfo& li = it->second;
        ImGui::TextWrapped("%s", li.text.c_str());
        ImGui::TextColored(kDim, "%s  %.1f s, subtitle color %d%s%s", t.id.c_str(), li.seconds, li.color,
                           li.optional ? ", optional" : "", li.pool ? ", voice set only" : "");
        if (li.sources.size() > 1) {
            std::string all;
            for (const std::string& s : li.sources) {
                all += (all.empty() ? "" : ", ") + s;
            }
            ImGui::TextColored(kDim, "also: %s", all.c_str());
        }
    } else {
        ImGui::TextColored(kWarn, "%s: not in the catalog", t.id.c_str());
    }
    if (ImGui::Button("Play")) {
        PlayLine(doc, t);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        Audition(0, 0, 0, 0, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Next")) {
        g_selected = NextShown(doc, g_selected);
        g_scrollToSelected = true;
        if (g_selected >= 0) {
            PlayLine(doc, doc.state.lines[g_selected]);
        }
    }
    ImGui::SameLine();
    ImGui::TextColored(kDim, "keys 1-9: voice V01-V09, then next");
    // Soldiers of the open stage given this line (the stage overlay's "speech").
    {
        const std::string owners = SpeechOwners(g_frame, t.id);
        if (!owners.empty()) {
            ImGui::TextColored(ImVec4(0.3f, 0.9f, 1, 1), "this stage's own: %s", owners.c_str());
        }
        if (ImGui::Button("Give to the selected soldier")) {
            if (!GiveSelectedSoldier(g_frame, t.id)) {
                doc.status = "Select a soldier first (in the game view or the Squad window)";
            }
        }
        ImGui::SameLine();
        ImGui::TextColored(kDim, "his own line in this stage (Inspector: Speech)");
    }

    ImGui::SetNextItemWidth(200);
    VoiceCombo("voice", doc, t.voice);
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("category", t.category.c_str())) {
        for (const std::string& c : doc.categories) {
            if (ImGui::Selectable(c.c_str(), t.category == c) && t.category != c) {
                doc.Checkpoint();
                t.category = c;
                if (NeverReused(c)) {
                    t.ranks = 0;
                }
            }
        }
        ImGui::EndCombo();
    }
    ImGui::Text("ranks");
    for (int i = 0; i < 5; i++) {
        ImGui::SameLine();
        bool on = (t.ranks & (1u << i)) != 0;
        if (ImGui::Checkbox(kRanks[i], &on)) {
            doc.Checkpoint();
            t.ranks ^= 1u << i;
        }
    }
    // Fit tags and the note, edited as text (a checkpoint when editing starts).
    static std::string s_editing;
    static LineTags s_shown;
    static char s_fit[128], s_note[256];
    if (s_editing != t.id || (!ImGui::IsAnyItemActive() && !(s_shown == t))) {
        s_editing = t.id;
        s_shown = t;
        std::string fit;
        for (const std::string& f : t.fit) {
            fit += (fit.empty() ? "" : " ") + f;
        }
        std::snprintf(s_fit, sizeof(s_fit), "%s", fit.c_str());
        std::snprintf(s_note, sizeof(s_note), "%s", t.note.c_str());
    }
    // One undo step per field edit: the checkpoint when the field is entered.
    ImGui::SetNextItemWidth(-60);
    const bool fitChanged = ImGui::InputText("fit", s_fit, sizeof(s_fit));
    if (ImGui::IsItemActivated()) {
        doc.Checkpoint();
    }
    if (fitChanged) {
        std::vector<std::string> fit;
        std::string cur;
        for (const char* c = s_fit;; c++) {
            if (*c == 0 || *c == ' ' || *c == ',') {
                if (!cur.empty()) {
                    fit.push_back(cur);
                }
                cur.clear();
                if (*c == 0) {
                    break;
                }
            } else {
                cur += *c;
            }
        }
        t.fit = fit;
    }
    ImGui::SetNextItemWidth(-60);
    const bool noteChanged = ImGui::InputText("note", s_note, sizeof(s_note));
    if (ImGui::IsItemActivated()) {
        doc.Checkpoint();
    }
    if (noteChanged) {
        t.note = s_note;
    }
    s_shown = t;
}

void LinesTab(SpeechDocument& doc) {
    Filters(doc);
    int shown = 0, tagged = 0, usable = 0;
    for (const LineTags& t : doc.state.lines) {
        shown += Shown(doc, t) ? 1 : 0;
        if (!NeverReused(t.category)) {
            usable++;
            tagged += t.voice.empty() ? 0 : 1;
        }
    }
    ImGui::TextColored(kDim, "%d shown; %d of %d usable lines voice-tagged", shown, tagged, usable);

    const float detailsHeight = 210;
    if (ImGui::BeginTable("lines", 6,
                          ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_BordersInnerV,
                          ImVec2(0, -detailsHeight))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("");
        ImGui::TableSetupColumn("line");
        ImGui::TableSetupColumn("text", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("category");
        ImGui::TableSetupColumn("ranks");
        ImGui::TableSetupColumn("voice");
        ImGui::TableHeadersRow();
        for (int i = 0; i < (int)doc.state.lines.size(); i++) {
            LineTags& t = doc.state.lines[i];
            if (!Shown(doc, t)) {
                continue;
            }
            ImGui::TableNextRow();
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            if (ImGui::SmallButton(">")) {
                g_selected = i;
                PlayLine(doc, t);
            }
            ImGui::TableNextColumn();
            if (ImGui::Selectable(t.id.c_str(), g_selected == i, ImGuiSelectableFlags_SpanAllColumns |
                                                                     ImGuiSelectableFlags_AllowOverlap)) {
                g_selected = i;
            }
            if (g_scrollToSelected && g_selected == i) {
                ImGui::SetScrollHereY(0.5f);
                g_scrollToSelected = false;
            }
            ImGui::TableNextColumn();
            auto it = doc.info.find(t.id);
            ImGui::TextUnformatted(it != doc.info.end() ? it->second.text.c_str() : "?");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(t.category.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(RankLetters(t.ranks).c_str());
            ImGui::TableNextColumn();
            if (t.voice.empty()) {
                ImGui::TextColored(kDim, "-");
            } else {
                ImGui::TextColored(kGood, "%s", t.voice.c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    if (g_selected >= 0 && g_selected < (int)doc.state.lines.size()) {
        LineDetails(doc, doc.state.lines[g_selected]);
        // Keys 1-9: tag and move on (not while typing in a field).
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput) {
            for (int k = 0; k < 9 && k < (int)doc.state.voices.size(); k++) {
                if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_1 + k), false)) {
                    doc.Checkpoint();
                    doc.state.lines[g_selected].voice = doc.state.voices[k].id;
                    g_selected = NextShown(doc, g_selected);
                    g_scrollToSelected = true;
                    if (g_selected >= 0) {
                        PlayLine(doc, doc.state.lines[g_selected]);
                    }
                    break;
                }
            }
        }
    } else {
        ImGui::TextColored(kDim, "Select a line to tag it.");
    }
}

void VoiceSetsTab(SpeechDocument& doc) {
    ImGui::TextColored(kDim, "Each Load bank's shouts are one speaker. Play a category, then tag the voice.");
    if (!ImGui::BeginTable("sets", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                          ImGuiTableFlags_ScrollY)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("bank");
    ImGui::TableSetupColumn("shouts", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("voice");
    ImGui::TableHeadersRow();
    for (int i = 0; i < (int)doc.state.sets.size(); i++) {
        SetTag& s = doc.state.sets[i];
        if (g_stageFilter > 0 && s.source.compare(0, doc.stages[g_stageFilter - 1].size() + 1,
                                                  doc.stages[g_stageFilter - 1] + ":") != 0) {
            continue;
        }
        ImGui::TableNextRow();
        ImGui::PushID(i);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(s.source.c_str());
        ImGui::TableNextColumn();
        auto it = doc.setInfo.find(s.source);
        if (it != doc.setInfo.end()) {
            for (const auto& [category, patches] : it->second.patches) {
                ImGui::SameLine();
                char label[32];
                std::snprintf(label, sizeof(label), "%s %d", kShoutNames[(category - 1) % 10], (int)patches.size());
                if (ImGui::SmallButton(label)) {
                    Play(s.source + ":" + std::to_string(patches[std::rand() % patches.size()]));
                }
            }
        }
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(150);
        VoiceCombo("##voice", doc, s.voice);
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void VoicesTab(SpeechDocument& doc) {
    ImGui::TextColored(kDim, "Voices tagged by ear. Keys 1-9 in Lines give the first nine.");
    if (ImGui::Button("+ new voice")) {
        doc.Checkpoint();
        doc.state.voices.push_back({NextVoiceId(doc.state), ""});
    }
    for (int i = 0; i < (int)doc.state.voices.size(); i++) {
        Voice& v = doc.state.voices[i];
        ImGui::PushID(i);
        int lines = 0;
        for (const LineTags& t : doc.state.lines) {
            lines += t.voice == v.id ? 1 : 0;
        }
        for (const SetTag& s : doc.state.sets) {
            lines += s.voice == v.id ? 1 : 0;
        }
        ImGui::Text("%s%s", v.id.c_str(), i < 9 ? "" : " ");
        if (i < 9) {
            ImGui::SameLine();
            ImGui::TextColored(kDim, "[%d]", i + 1);
        }
        ImGui::SameLine();
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%s", v.description.c_str());
        ImGui::SetNextItemWidth(260);
        const bool changed = ImGui::InputTextWithHint("##description", "description", buffer, sizeof(buffer));
        if (ImGui::IsItemActivated()) {
            doc.Checkpoint();
        }
        if (changed) {
            v.description = buffer;
        }
        ImGui::SameLine();
        ImGui::TextColored(kDim, "%d tagged", lines);
        if (lines == 0) {
            ImGui::SameLine();
            if (ImGui::SmallButton("remove")) {
                doc.Checkpoint();
                doc.state.voices.erase(doc.state.voices.begin() + i);
                ImGui::PopID();
                break;
            }
        }
        ImGui::PopID();
    }
}

}  // namespace

// FRONTLINE_EDITOR_SPEECH=1 opens the window from the start (for display dumps);
// FRONTLINE_EDITOR_SPEECH_SELECT=<line id> selects a line (and _PLAY=1 plays
// it, _SAVE_TEST=1 tags it and saves: tests).
void SpeechWindow(const NativeEditorFrame* f) {
    static const bool open = [] {
        const char* v = std::getenv("FRONTLINE_EDITOR_SPEECH");
        return v != nullptr && std::atoi(v) != 0;
    }();
    if (open) {
        ImGui::SetNextWindowPos(ImVec2(300, 60), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(820, 660), ImGuiCond_Once);
        static bool focused = false;  // once: focusing every frame would close its popups
        if (!focused) {
            focused = true;
            ImGui::SetNextWindowFocus();
        }
    } else {
        ImGui::SetNextWindowPos(ImVec2(620, 12), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(820, 660), ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowCollapsed(!open, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Speech")) {
        ImGui::End();
        return;
    }
    SpeechDocument& doc = Doc();
    g_frame = f;
    static bool selectedFromEnv = false;
    if (!selectedFromEnv) {
        selectedFromEnv = true;
        if (const char* sel = std::getenv("FRONTLINE_EDITOR_SPEECH_SELECT"); sel != nullptr) {
            for (int i = 0; i < (int)doc.state.lines.size(); i++) {
                if (doc.state.lines[i].id == sel) {
                    g_selected = i;
                    g_usableOnly = false;
                    g_scrollToSelected = true;
                }
            }
        }
        // FRONTLINE_EDITOR_SPEECH_SAVE_TEST=1 (with FRONTLINE_SPEECH_LINES at a copy):
        // the selected line gets a new voice and the file is saved.
        if (const char* v = std::getenv("FRONTLINE_EDITOR_SPEECH_SAVE_TEST"); v != nullptr && std::atoi(v) != 0 &&
                                                                             g_selected >= 0) {
            doc.Checkpoint();
            std::string id = NextVoiceId(doc.state);
            doc.state.voices.push_back({id, "save test"});
            doc.state.lines[g_selected].voice = id;
            doc.Save();
        }
    }
    // FRONTLINE_EDITOR_SPEECH_PLAY=1: the selected line is auditioned once the game runs.
    static bool playedFromEnv = false;
    if (!playedFromEnv && f != nullptr && FramesSinceReset() > 60 && g_selected >= 0) {
        playedFromEnv = true;
        if (const char* v = std::getenv("FRONTLINE_EDITOR_SPEECH_PLAY"); v != nullptr && std::atoi(v) != 0) {
            PlayLine(doc, doc.state.lines[g_selected]);
        }
    }
    ImGui::BeginDisabled(!doc.Dirty());
    if (ImGui::Button("Save")) {
        doc.Save();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!doc.CanUndo());
    if (ImGui::Button("Undo")) {
        doc.Undo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!doc.CanRedo());
    if (ImGui::Button("Redo")) {
        doc.Redo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        doc.Load();
        g_selected = -1;
    }
    ImGui::SameLine();
    if (doc.Dirty()) {
        ImGui::TextColored(kWarn, "unsaved");
        ImGui::SameLine();
    }
    ImGui::TextColored(kDim, "%s", doc.status.c_str());
    static double s_nextCatalogCheck = 0;  // once a second
    if (ImGui::GetTime() >= s_nextCatalogCheck) {
        s_nextCatalogCheck = ImGui::GetTime() + 1.0;
        doc.ReloadCatalogIfChanged();
    }
    if (!doc.catalogStatus.empty()) {
        ImGui::TextColored(kWarn, "%s", doc.catalogStatus.c_str());
    }
    if (f != nullptr && f->speechStatus[0] != 0) {
        ImGui::TextColored(kDim, "game: %s", f->speechStatus);
    }
    if (ImGui::BeginTabBar("speechtabs")) {
        if (ImGui::BeginTabItem("Lines")) {
            LinesTab(doc);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Voice sets")) {
            VoiceSetsTab(doc);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Voices")) {
            VoicesTab(doc);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

const std::vector<SpeechLineBrief>& SpeechLineList() {
    static std::vector<SpeechLineBrief> list;
    static int builtAt = -1;
    if (builtAt != ImGui::GetFrameCount()) {  // once a frame: the tags may change
        builtAt = ImGui::GetFrameCount();
        SpeechDocument& doc = Doc();
        if (!doc.loaded) {
            doc.Load();
        }
        list.clear();
        for (const LineTags& t : doc.state.lines) {
            SpeechLineBrief b;
            b.id = t.id;
            b.category = t.category;
            auto it = doc.info.find(t.id);
            if (it != doc.info.end()) {
                b.text = it->second.text;
                b.seconds = it->second.seconds;
            }
            list.push_back(b);
        }
    }
    return list;
}

const SpeechLineBrief* SpeechLineFind(const std::string& id) {
    for (const SpeechLineBrief& b : SpeechLineList()) {
        if (b.id == id) {
            return &b;
        }
    }
    return nullptr;
}

const std::vector<std::string>& SpeechCategoryList() {
    SpeechDocument& doc = Doc();
    if (!doc.loaded) {
        doc.Load();
    }
    return doc.categories;
}

void SpeechPlay(const std::string& id) {
    SpeechDocument& doc = Doc();
    for (const LineTags& t : doc.state.lines) {
        if (t.id == id) {
            PlayLine(doc, t);
            return;
        }
    }
    Play(id);
}

}  // namespace frontline::editor

#else

namespace frontline::editor {
void SpeechWindow(const NativeEditorFrame*) {}
const std::vector<SpeechLineBrief>& SpeechLineList() {
    static std::vector<SpeechLineBrief> none;
    return none;
}
const SpeechLineBrief* SpeechLineFind(const std::string&) { return nullptr; }
const std::vector<std::string>& SpeechCategoryList() {
    static std::vector<std::string> none;
    return none;
}
void SpeechPlay(const std::string&) {}
}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
