// The level editor's document (editor_doc.h).

#include "editor/editor_doc.h"

#if FRONTLINE_EDITOR

#include <cstdio>
#include <cstring>

namespace frontline::editor {
namespace {

constexpr size_t kMaxUndo = 200;

std::map<std::string, Document>& Documents() {
    static std::map<std::string, Document> documents;
    return documents;
}

bool SameSets(const std::vector<overlay::Set>& a, const std::vector<overlay::Set>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i].offset != b[i].offset || a[i].width != b[i].width || a[i].value != b[i].value) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool SameEdit(const overlay::Edit& a, const overlay::Edit& b) {
    if (a.record != b.record || a.clone != b.clone || a.classCRC != b.classCRC || a.move != b.move ||
        a.erase != b.erase || a.note != b.note || std::memcmp(a.at, b.at, sizeof(a.at)) != 0 ||
        !SameSets(a.sets, b.sets) || a.light != b.light) {
        return false;
    }
    if (a.light && (std::memcmp(a.lightColor, b.lightColor, sizeof(a.lightColor)) != 0 ||
                    a.lightIntensity != b.lightIntensity)) {
        return false;
    }
    return !a.move || (std::memcmp(a.position, b.position, sizeof(a.position)) == 0 &&
                       std::memcmp(a.orientation, b.orientation, sizeof(a.orientation)) == 0);
}

bool Document::Same(const State& a, const State& b) {
    if (a.maxActiveSoldiers != b.maxActiveSoldiers || a.edits.size() != b.edits.size() ||
        a.clones.size() != b.clones.size() || !(a.lighting == b.lighting) || !(a.imports == b.imports) ||
        a.ranks.size() != b.ranks.size() || a.rankBranches != b.rankBranches || !(a.speech == b.speech) ||
        !(a.insignia == b.insignia)) {
        return false;
    }
    for (size_t i = 0; i < a.ranks.size(); i++) {
        const overlay::RankEntry& x = a.ranks[i];
        const overlay::RankEntry& y = b.ranks[i];
        if (x.record != y.record || x.clone != y.clone || x.classCRC != y.classCRC || x.rank != y.rank ||
            x.note != y.note || std::memcmp(x.at, y.at, sizeof(x.at)) != 0) {
            return false;
        }
    }
    for (auto ia = a.edits.begin(), ib = b.edits.begin(); ia != a.edits.end(); ++ia, ++ib) {
        if (ia->first != ib->first || !SameEdit(ia->second, ib->second)) {
            return false;
        }
    }
    for (size_t i = 0; i < a.clones.size(); i++) {
        if (!SameEdit(a.clones[i], b.clones[i])) {
            return false;
        }
    }
    return true;
}

void Document::Load(int m, int s) {
    mission = m;
    stage = s;
    m_state = State();
    m_undo.clear();
    m_redo.clear();
    m_lastKey = 0;
    m_variant = overlay::Variant();
    m_path = overlay::WritePath(m, s);
    m_variantPath = m_variant.empty() ? "" : overlay::VariantWritePath(m, s, m_variant);
    m_plainLighting = overlay::Lighting();
    m_stamp.clear();
    m_plainStamp.clear();
    std::string read = overlay::ReadPath(m, s);
    if (!read.empty()) {
        overlay::File file;
        std::string error;
        if (overlay::Read(read, file, error)) {
            for (auto& e : file.edits) {
                if (e.clone) {
                    m_state.clones.push_back(std::move(e));
                } else {
                    m_identity[e.record] = {e.classCRC, {e.at[0], e.at[1], e.at[2]}};
                    m_state.edits[e.record] = std::move(e);
                }
            }
            m_state.maxActiveSoldiers = file.maxActiveSoldiers;
            m_state.lighting = file.lighting;
            m_stamp = file.stamp;
            m_state.imports = file.imports;
            m_state.ranks = file.ranks;
            m_state.rankBranches = file.rankBranches;
            m_state.speech = file.speech;
            m_state.insignia = file.insignia;
            char line[512];
            std::snprintf(line, sizeof(line), "Loaded %zu edit(s), %zu clone(s) and %zu import(s) from %s",
                          m_state.edits.size(), m_state.clones.size(), m_state.imports.size(), read.c_str());
            status = line;
        } else {
            status = "Couldn't read " + read + ": " + error;
        }
    } else {
        status = "No overlay for this stage yet";
    }
    if (!m_variant.empty()) {
        // Its lighting; until it has a file, the plain one's, as the game has it.
        m_plainLighting = m_state.lighting;
        m_plainStamp = m_stamp;
        const std::string path = overlay::VariantReadPath(m, s, m_variant);
        overlay::File file;
        std::string error;
        if (!path.empty() && overlay::Read(path, file, error)) {
            m_state.lighting = file.lighting;
            m_stamp = file.stamp;
        } else if (!path.empty()) {
            status = "Couldn't read " + path + ": " + error;
        }
    }
    m_saved = m_state;
    m_applied = m_state;
}

// The variant's lighting, in its file.
bool Document::SaveVariant() {
    overlay::File file;
    file.lighting = m_state.lighting;
    file.stamp = m_stamp;
    std::string error;
    if (!overlay::Write(m_variantPath, mission, stage, file, error)) {
        status = "Couldn't save " + m_variantPath + ": " + error;
        return false;
    }
    return true;
}

bool Document::Save() {
    if (m_path.empty()) {
        status = "This build can't save overlays (set FRONTLINE_OVERLAYS)";
        return false;
    }
    if (!m_variant.empty()) {
        if (!SaveVariant()) {
            return false;
        }
        State others = m_state;
        others.lighting = m_saved.lighting;
        if (Same(others, m_saved)) {  // (the plain file is as it was)
            m_saved = m_state;
            status = "Saved the lighting to " + m_variantPath;
            return true;
        }
    }
    // Another version of the stage that's been open has the same edits: it's read again.
    std::erase_if(Documents(), [this](const auto& d) {
        return d.second.mission == mission && d.second.stage == stage && &d.second != this && !d.second.Dirty();
    });
    overlay::File file;
    for (auto& [record, e] : m_state.edits) {
        file.edits.push_back(e);
    }
    for (const auto& c : m_state.clones) {
        file.edits.push_back(c);
    }
    file.maxActiveSoldiers = m_state.maxActiveSoldiers;
    file.lighting = m_variant.empty() ? m_state.lighting : m_plainLighting;
    file.stamp = m_variant.empty() ? m_stamp : m_plainStamp;
    file.imports = m_state.imports;
    file.ranks = m_state.ranks;
    file.rankBranches = m_state.rankBranches;
    file.speech = m_state.speech;
    file.insignia = m_state.insignia;
    std::string error;
    if (file.edits.empty() && file.maxActiveSoldiers == 0 && file.lighting.game.flags == 0 && file.imports.empty() &&
        file.ranks.empty() && file.rankBranches.empty() && file.speech.empty() && file.insignia.empty()) {
        std::remove(m_path.c_str());
        m_saved = m_state;
        status = "Nothing left: removed " + m_path;
        return true;
    }
    if (!overlay::Write(m_path, mission, stage, file, error)) {
        status = "Couldn't save " + m_path + ": " + error;
        return false;
    }
    m_saved = m_state;
    char line[512];
    std::snprintf(line, sizeof(line), "Saved %zu edit(s), %zu clone(s) and %zu import(s) to %s", m_state.edits.size(),
                  m_state.clones.size(), m_state.imports.size(), m_path.c_str());
    status = line;
    return true;
}

bool Document::RankIdentity(const NativeEditorPlaced& p, overlay::RankEntry* out) const {
    if (p.clone >= 0) {
        const overlay::Edit* c = Clone(p.clone);
        if (c == nullptr) {
            return false;
        }
        out->record = p.clone;
        out->clone = true;
        out->classCRC = c->classCRC;
        std::memcpy(out->at, c->at, sizeof(out->at));
        return true;
    }
    out->record = p.index;
    out->clone = false;
    auto id = m_identity.find(p.index);
    if (id != m_identity.end()) {
        out->classCRC = id->second.classCRC;
        std::memcpy(out->at, id->second.at, sizeof(out->at));
    } else if (const overlay::Edit* e = Find(p.index)) {
        out->classCRC = e->classCRC;
        std::memcpy(out->at, e->at, sizeof(out->at));
    } else {
        out->classCRC = p.classCRC;
        std::memcpy(out->at, p.position, sizeof(out->at));
    }
    return true;
}

std::string Document::RankFor(const NativeEditorPlaced& p) const {
    for (const overlay::RankEntry& r : m_state.ranks) {
        if (r.clone == (p.clone >= 0) && r.record == (p.clone >= 0 ? p.clone : p.index)) {
            return r.rank;
        }
    }
    return "";
}

void Document::SetRank(const NativeEditorPlaced& p, const std::string& rank) {
    overlay::RankEntry id;
    if (!RankIdentity(p, &id)) {
        return;
    }
    auto& list = m_state.ranks;
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].clone == id.clone && list[i].record == id.record) {
            if (rank.empty()) {
                list.erase(list.begin() + (long)i);
            } else {
                list[i].rank = rank;
            }
            return;
        }
    }
    if (!rank.empty()) {
        id.rank = rank;
        list.push_back(id);
    }
}

const overlay::SpeechEntry* Document::SpeechFor(const NativeEditorPlaced& p) const {
    for (const overlay::SpeechEntry& e : m_state.speech) {
        if (e.clone == (p.clone >= 0) && e.record == (p.clone >= 0 ? p.clone : p.index)) {
            return &e;
        }
    }
    return nullptr;
}

overlay::SpeechEntry* Document::SpeechEdit(const NativeEditorPlaced& p) {
    for (overlay::SpeechEntry& e : m_state.speech) {
        if (e.clone == (p.clone >= 0) && e.record == (p.clone >= 0 ? p.clone : p.index)) {
            return &e;
        }
    }
    overlay::RankEntry id;  // the same identity a hand-set rank has
    if (!RankIdentity(p, &id)) {
        return nullptr;
    }
    overlay::SpeechEntry e;
    e.record = id.record;
    e.clone = id.clone;
    e.classCRC = id.classCRC;
    std::memcpy(e.at, id.at, sizeof(e.at));
    m_state.speech.push_back(e);
    return &m_state.speech.back();
}

void Document::PruneSpeech() {
    auto& list = m_state.speech;
    for (size_t i = list.size(); i-- > 0;) {
        if (list[i].lines.empty() && list[i].voice == 0) {
            list.erase(list.begin() + (long)i);
        }
    }
}

const std::vector<std::string>& Document::InsigniaFor(const NativeEditorPlaced& p) const {
    static const std::vector<std::string> s_none;
    for (const overlay::InsigniaEntry& e : m_state.insignia) {
        if (e.clone == (p.clone >= 0) && e.record == (p.clone >= 0 ? p.clone : p.index)) {
            return e.wear;
        }
    }
    return s_none;
}

void Document::SetInsignia(const NativeEditorPlaced& p, const std::vector<std::string>& wear) {
    overlay::RankEntry id;  // the same identity a hand-set rank has
    if (!RankIdentity(p, &id)) {
        return;
    }
    auto& list = m_state.insignia;
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].clone == id.clone && list[i].record == id.record) {
            if (wear.empty()) {
                list.erase(list.begin() + (long)i);
            } else {
                list[i].wear = wear;
            }
            return;
        }
    }
    if (!wear.empty()) {
        overlay::InsigniaEntry e;
        e.record = id.record;
        e.clone = id.clone;
        e.classCRC = id.classCRC;
        std::memcpy(e.at, id.at, sizeof(e.at));
        e.wear = wear;
        list.push_back(e);
    }
}

const overlay::Edit* Document::Find(int record) const {
    auto it = m_state.edits.find(record);
    return it != m_state.edits.end() ? &it->second : nullptr;
}

const overlay::Edit* Document::FindFor(const NativeEditorPlaced& p) const {
    if (p.clone >= 0) {
        return Clone(p.clone);
    }
    return Find(p.index);
}

overlay::Edit& Document::EditFor(const NativeEditorPlaced& p) {
    if (p.clone >= 0) {
        if (overlay::Edit* c = Clone(p.clone)) {
            return *c;
        }
    }
    auto it = m_state.edits.find(p.index);
    if (it != m_state.edits.end()) {
        return it->second;
    }
    auto id = m_identity.find(p.index);
    if (id == m_identity.end()) {
        id = m_identity.emplace(p.index, Identity{p.classCRC, {p.position[0], p.position[1], p.position[2]}}).first;
    }
    overlay::Edit& e = m_state.edits[p.index];
    e.record = p.index;
    e.classCRC = id->second.classCRC;
    std::memcpy(e.at, id->second.at, sizeof(e.at));
    std::memcpy(e.position, id->second.at, sizeof(e.position));
    std::memcpy(e.orientation, p.orientation, sizeof(e.orientation));
    return e;
}

int Document::AddClone(const NativeEditorPlaced& source, const float position[3], const float orientation[4]) {
    overlay::Edit c;
    if (const overlay::Edit* from = source.clone >= 0 ? Clone(source.clone) : nullptr) {
        c = *from;  // a clone of a clone copies the same source, with the same sets
        c.erase = false;
    } else {
        auto id = m_identity.find(source.index);
        if (id == m_identity.end()) {
            id = m_identity
                     .emplace(source.index,
                              Identity{source.classCRC, {source.position[0], source.position[1], source.position[2]}})
                     .first;
        }
        c.record = source.index;
        c.classCRC = id->second.classCRC;
        std::memcpy(c.at, id->second.at, sizeof(c.at));
        // The source's own field edits come along.
        if (const overlay::Edit* e = Find(source.index)) {
            c.sets = e->sets;
        }
    }
    c.clone = true;
    c.move = true;
    c.note.clear();
    std::memcpy(c.position, position, sizeof(c.position));
    std::memcpy(c.orientation, orientation, sizeof(c.orientation));
    m_state.clones.push_back(c);
    return (int)m_state.clones.size() - 1;
}

overlay::Edit* Document::Clone(int ordinal) {
    return ordinal >= 0 && ordinal < (int)m_state.clones.size() ? &m_state.clones[ordinal] : nullptr;
}

const overlay::Edit* Document::Clone(int ordinal) const {
    return ordinal >= 0 && ordinal < (int)m_state.clones.size() ? &m_state.clones[ordinal] : nullptr;
}

void Document::Revert(int record) { m_state.edits.erase(record); }

void Document::RevertAll() { m_state = m_saved; }

int Document::Count() const {
    int n = (int)m_state.edits.size();
    for (const auto& c : m_state.clones) {
        n += c.erase ? 0 : 1;
    }
    return n;
}

void Document::Checkpoint(uint32_t key) {
    if (key != 0 && key == m_lastKey) {
        return;
    }
    m_lastKey = key;
    m_undo.push_back(m_state);
    if (m_undo.size() > kMaxUndo) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
}

bool Document::Undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(m_state);
    m_state = m_undo.back();
    m_undo.pop_back();
    m_lastKey = 0;
    return true;
}

bool Document::Redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(m_state);
    m_state = m_redo.back();
    m_redo.pop_back();
    m_lastKey = 0;
    return true;
}

bool Document::Dirty() const { return !Same(m_state, m_saved); }

bool Document::Pending() const { return !Same(m_state, m_applied); }

void Document::MarkApplied() {
    // The game read the file as it is on disk, which is what was last saved.
    m_applied = m_saved;
}

Document& DocumentFor(int mission, int stage) {
    const std::string key = std::to_string(mission) + "_" + std::to_string(stage) + "." + overlay::Variant();
    auto& documents = Documents();
    auto it = documents.find(key);
    if (it == documents.end()) {
        it = documents.emplace(key, Document()).first;
        it->second.Load(mission, stage);
    }
    return it->second;
}

void TypesDocument::Load() {
    types.clear();
    m_path = overlay::ContentWritePath("soldier-types.json");
    const std::string read = overlay::ContentReadPath("soldier-types.json");
    if (read.empty()) {
        status = "No soldier-types.json yet";
    } else {
        std::string error;
        status = overlay::ReadSoldierTypesText(read, types, error)
                     ? "Loaded " + std::to_string(types.size()) + " type(s) from " + read
                     : "Couldn't read " + read + ": " + error;
    }
    m_saved = types;
    m_applied = types;
}

bool TypesDocument::Save() {
    if (m_path.empty()) {
        status = "This build can't save content files (set FRONTLINE_OVERLAYS)";
        return false;
    }
    std::string error;
    if (!overlay::WriteSoldierTypesText(m_path, types, error)) {
        status = "Couldn't save " + m_path + ": " + error;
        return false;
    }
    m_saved = types;
    status = "Saved " + std::to_string(types.size()) + " type(s) to " + m_path;
    return true;
}

const overlay::SoldierTypeText* TypesDocument::Saved(const std::string& name) const {
    for (const auto& t : m_saved) {
        if (t.name == name) {
            return &t;
        }
    }
    return nullptr;
}

TypesDocument& Types() {
    static TypesDocument doc;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        doc.Load();
    }
    return doc;
}

void ForEachDocument(void (*fn)(Document&)) {
    for (auto& [key, doc] : Documents()) {
        fn(doc);
    }
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
