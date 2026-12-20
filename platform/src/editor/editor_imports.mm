// The level editor's Imports window and pickers (editor_imports.h).
//
// The window has three parts:
// - This stage's imports: the overlay's "imports" block as it will be saved,
//   each entry with its options (a soldier's or prop's alias, a gun's
//   first-person version) and a remove button.
// - Browse: another stage's soldiers, enemy guns, player guns and props
//   (editor_catalog.h), each with what importing it would do.
// - Soldier types: soldier-types.json's composed types, edited part by part
//   with pickers over what each stage's soldiers use, and whether this stage
//   imports each.
// Everything is pending until Apply (save, then restart the stage), as the
// other edits are. Imports changes undo with the stage's other edits; the
// types file has Revert.

#include "editor/editor_imports.h"

#if FRONTLINE_EDITOR

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

#include "editor/editor_catalog.h"
#include "editor/editor_internal.h"
#include "imgui.h"

namespace frontline::editor {
namespace {

namespace cat = frontline::editor::catalog;
using frontline::overlay::Import;
using frontline::overlay::SoldierTypeText;

const ImVec4 kWarn(1.0f, 0.7f, 0.3f, 1.0f);
const ImVec4 kBad(1.0f, 0.4f, 0.4f, 1.0f);
const ImVec4 kGood(0.5f, 0.9f, 0.5f, 1.0f);

std::string StageText(int m, int s) { return m > 0 ? std::to_string(m) + "_" + std::to_string(s) : "-"; }

std::string Hex(uint32_t v) {
    char text[16];
    std::snprintf(text, sizeof(text), "%08X", v);
    return text;
}

std::string LastPart(const std::string& path) {
    size_t at = path.find_last_of("\\/");
    return at == std::string::npos ? path : path.substr(at + 1);
}

std::string Stem(const std::string& path) {
    std::string s = LastPart(path);
    size_t dot = s.rfind('.');
    return dot == std::string::npos ? s : s.substr(0, dot);
}

bool ContainsNoCase(const std::string& text, const char* filter) {
    if (filter == nullptr || filter[0] == 0) {
        return true;
    }
    std::string a = text, b = filter;
    for (char& c : a) {
        c = (char)std::tolower((unsigned char)c);
    }
    for (char& c : b) {
        c = (char)std::tolower((unsigned char)c);
    }
    return a.find(b) != std::string::npos;
}

// A std::string edited through ImGui's char buffer.
bool InputString(const char* label, std::string& value, float width = 0) {
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
    if (width > 0) {
        ImGui::SetNextItemWidth(width);
    }
    if (ImGui::InputText(label, buffer, sizeof(buffer))) {
        value = buffer;
        return true;
    }
    return false;
}

// A stage combo over the disc's single-player stages; with `none`, an entry
// for no stage (mission 0).
bool StageCombo(const char* label, int* m, int* s, const char* none = nullptr, float width = 70) {
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    const std::string preview = *m > 0 ? StageText(*m, *s) : (none != nullptr ? none : "-");
    if (ImGui::BeginCombo(label, preview.c_str())) {
        if (none != nullptr && ImGui::Selectable(none, *m == 0)) {
            *m = *s = 0;
            changed = true;
        }
        for (const auto& [sm, ss] : cat::Stages()) {
            if (ImGui::Selectable(StageText(sm, ss).c_str(), sm == *m && ss == *s)) {
                *m = sm;
                *s = ss;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// "<stage>:<name>" parts of soldier-types.json.
bool ParsePart(const std::string& text, int* m, int* s, std::string* name) {
    int used = 0;
    if (std::sscanf(text.c_str(), "%d_%d:%n", m, s, &used) != 2 || used == 0) {
        *m = *s = 0;
        name->clear();
        return false;
    }
    *name = text.substr((size_t)used);
    return true;
}

std::string MakePart(int m, int s, const std::string& name) { return StageText(m, s) + ":" + name; }

// ---- The stage's imports

int FindRecordImport(const Document& doc, int kind, int m, int s, uint32_t crc) {
    const auto& list = doc.Imports();
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].kind == kind && list[i].crc == crc && list[i].fromMission == m && list[i].fromStage == s) {
            return (int)i;
        }
    }
    return -1;
}

int FindWeaponImport(const Document& doc, const cat::Weapon& w) {
    const auto& list = doc.Imports();
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].kind == NATIVE_IMPORT_WEAPON &&
            (list[i].weaponType == w.type || (list[i].weaponType < 0 && list[i].crc == w.crc))) {
            return (int)i;
        }
    }
    return -1;
}

int FindTypeImport(const Document& doc, const std::string& name) {
    const auto& list = doc.Imports();
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].kind == NATIVE_IMPORT_TYPE && list[i].name == name) {
            return (int)i;
        }
    }
    return -1;
}

const cat::Weapon* WeaponOf(const Import& im) {
    return im.weaponType >= 0 ? cat::WeaponByType(im.weaponType) : cat::WeaponByCrc(im.crc);
}

// Whether a soldier carrying weapon `w` would show its model in this stage
// once the overlay applies: the stage has the model, or imports it.
bool GunHere(const Document& doc, const cat::Weapon& w) {
    if (w.model.empty()) {
        return false;
    }
    return cat::StageAt(doc.mission, doc.stage).Has(w.model) || FindWeaponImport(doc, w) >= 0;
}

void SetAlias(Import& im, const std::string& name) {
    im.aliasName = name;
    im.alias = name.empty() ? 0 : cat::Crc32(name);
}

// The CRC a soldier's kind names this import by.
uint32_t UseCrc(const Import& im) { return im.alias != 0 ? im.alias : im.crc; }

void ImportRow(Document* doc, int i, bool* remove) {
    Import& im = doc->EditImports()[(size_t)i];
    const cat::Stage& host = cat::StageAt(doc->mission, doc->stage);
    ImGui::PushID(i);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    static const char* const kKinds[] = {"?", "weapon", "soldier", "prop", "type"};
    ImGui::TextUnformatted(im.kind >= 1 && im.kind <= 4 ? kKinds[im.kind] : "?");
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(StageText(im.fromMission, im.fromStage).c_str());
    ImGui::TableNextColumn();
    switch (im.kind) {
    case NATIVE_IMPORT_WEAPON: {
        const cat::Weapon* w = WeaponOf(im);
        ImGui::Text("%s (type %d)", w != nullptr ? w->name.c_str() : "?", w != nullptr ? w->type : im.weaponType);
        ImGui::TableNextColumn();
        const cat::Stage* donor = im.fromMission > 0 ? &cat::StageAt(im.fromMission, im.fromStage) : nullptr;
        const bool canPlayer = w != nullptr && donor != nullptr && donor->FindGun(w->crc) != nullptr;
        ImGui::BeginDisabled(!canPlayer && !im.player);
        bool player = im.player;
        if (ImGui::Checkbox("first person", &player)) {
            doc->Checkpoint();
            doc->EditImports()[(size_t)i].player = player;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip(canPlayer ? "Also the player's version: its model, pack, HUD and animations from %s.\n"
                                          "The player still has to be given it (a pickup, or a loadout)."
                                        : "%s has no player version of this gun.",
                              StageText(im.fromMission, im.fromStage).c_str());
        }
        if (w != nullptr && !w->model.empty() && host.Has(w->model) && !im.player) {
            ImGui::SameLine();
            ImGui::TextDisabled("(model here; sound from %s)", StageText(im.fromMission, im.fromStage).c_str());
        }
        break;
    }
    case NATIVE_IMPORT_SOLDIER:
    case NATIVE_IMPORT_PROP: {
        const cat::Stage& donor = cat::StageAt(im.fromMission, im.fromStage);
        std::string what = Hex(im.crc);
        bool found = true;
        if (im.kind == NATIVE_IMPORT_SOLDIER) {
            const cat::Soldier* x = donor.FindSoldier(im.crc);
            found = x != nullptr;
            what = x != nullptr ? x->Describe() + " (" + Hex(im.crc) + ")" : Hex(im.crc) + " (not in that stage!)";
        } else {
            const cat::Prop* x = donor.FindProp(im.crc);
            found = x != nullptr;
            what = x != nullptr ? Stem(x->mesh) + " (" + Hex(im.crc) + ")" : Hex(im.crc) + " (not in that stage!)";
        }
        if (found) {
            ImGui::TextUnformatted(what.c_str());
        } else {
            ImGui::TextColored(kBad, "%s", what.c_str());
        }
        ImGui::TableNextColumn();
        std::string alias = im.aliasName;
        if (InputString("alias", alias, 140)) {
            doc->Checkpoint(0x02000000u | (uint32_t)i);
            SetAlias(doc->EditImports()[(size_t)i], alias);
        }
        const bool clash = im.kind == NATIVE_IMPORT_SOLDIER ? host.FindSoldier(im.crc) != nullptr
                                                            : host.FindProp(im.crc) != nullptr;
        if (clash && im.alias == 0) {
            ImGui::SameLine();
            ImGui::TextColored(kWarn, "here already");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("This stage has that CRC: it keeps its own. Give the import an alias\n"
                                  "to load the other stage's as a copy with a CRC of its own.");
            }
        } else if (im.kind == NATIVE_IMPORT_SOLDIER) {
            ImGui::SameLine();
            ImGui::TextDisabled("kind %s", Hex(UseCrc(im)).c_str());
        }
        break;
    }
    case NATIVE_IMPORT_TYPE: {
        ImGui::Text("%s (kind %s)", im.name.c_str(), Hex(im.crc).c_str());
        ImGui::TableNextColumn();
        bool known = false;
        for (const auto& t : Types().types) {
            known = known || t.name == im.name;
        }
        if (!known) {
            ImGui::TextColored(kBad, "not in soldier-types.json");
        }
        break;
    }
    default:
        ImGui::TableNextColumn();
        break;
    }
    ImGui::TableNextColumn();
    if (ImGui::SmallButton("x")) {
        *remove = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Remove this import");
    }
    ImGui::PopID();
}

void StageImports(Document* doc) {
    const auto& list = doc->Imports();
    if (list.empty()) {
        ImGui::TextDisabled("This stage imports nothing: pick things below.");
        return;
    }
    int removeAt = -1;
    if (ImGui::BeginTable("imports", 5, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("kind");
        ImGui::TableSetupColumn("from");
        ImGui::TableSetupColumn("what");
        ImGui::TableSetupColumn("options");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();
        for (int i = 0; i < (int)list.size(); i++) {
            bool remove = false;
            ImportRow(doc, i, &remove);
            if (remove) {
                removeAt = i;
            }
        }
        ImGui::EndTable();
    }
    if (removeAt >= 0) {
        doc->Checkpoint();
        doc->EditImports().erase(doc->EditImports().begin() + removeAt);
    }
}

// ---- Browsing another stage

int g_browseMission = 0, g_browseStage = 0;
char g_filter[64];

// A row's last column: the state, or the button that imports it.
enum class Status { Here, Imported, Available, Missing };

bool ImportButton(Status status, const char* hereText = "here") {
    switch (status) {
    case Status::Here:
        ImGui::TextDisabled("%s", hereText);
        return false;
    case Status::Imported:
        ImGui::TextColored(kGood, "imported");
        return false;
    case Status::Missing:
        ImGui::TextColored(kBad, "missing");
        return false;
    default:
        return ImGui::SmallButton("Import");
    }
}

void BrowseSoldiers(Document* doc, const cat::Stage& donor, const cat::Stage& host) {
    if (!ImGui::BeginTable("soldiers", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                              ImGuiTableFlags_ScrollY,
                           ImVec2(0, 220))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("kind CRC");
    ImGui::TableSetupColumn("body/uniform, face, headgear");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (const cat::Soldier& x : donor.soldiers) {
        const std::string text = x.Describe();
        if (!ContainsNoCase(text + " " + Hex(x.crc), g_filter)) {
            continue;
        }
        ImGui::PushID((int)x.crc);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(Hex(x.crc).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(text.c_str());
        ImGui::TableNextColumn();
        const int at = FindRecordImport(*doc, NATIVE_IMPORT_SOLDIER, donor.mission, donor.stage, x.crc);
        const bool here = host.FindSoldier(x.crc) != nullptr;
        if (ImportButton(at >= 0 ? Status::Imported : here ? Status::Here : Status::Available)) {
            doc->Checkpoint();
            Import im;
            im.kind = NATIVE_IMPORT_SOLDIER;
            im.fromMission = donor.mission;
            im.fromStage = donor.stage;
            im.crc = x.crc;
            im.name = text;
            doc->EditImports().push_back(im);
        }
        if (here && at < 0) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy")) {
                doc->Checkpoint();
                Import im;
                im.kind = NATIVE_IMPORT_SOLDIER;
                im.fromMission = donor.mission;
                im.fromStage = donor.stage;
                im.crc = x.crc;
                im.name = text;
                SetAlias(im, "soldier_" + donor.Name() + "_" + Hex(x.crc));
                doc->EditImports().push_back(im);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("This stage has that CRC; import %s's as a copy under an alias.",
                                  donor.Name().c_str());
            }
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void BrowseEnemyGuns(Document* doc, const cat::Stage& donor, const cat::Stage& host) {
    if (!ImGui::BeginTable("enemyguns", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                               ImGuiTableFlags_ScrollY,
                           ImVec2(0, 220))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("type");
    ImGui::TableSetupColumn("weapon");
    ImGui::TableSetupColumn("enemy model");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (const cat::Weapon& w : cat::Weapons()) {
        if (w.model.empty() || !donor.Has(w.model) || !ContainsNoCase(w.name + " " + w.model, g_filter)) {
            continue;
        }
        ImGui::PushID(w.type);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%d", w.type);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(w.name.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(w.model.c_str());
        ImGui::TableNextColumn();
        const int at = FindWeaponImport(*doc, w);
        if (ImportButton(at >= 0 ? Status::Imported : host.Has(w.model) ? Status::Here : Status::Available)) {
            doc->Checkpoint();
            Import im;
            im.kind = NATIVE_IMPORT_WEAPON;
            im.weaponType = w.type;
            im.fromMission = donor.mission;
            im.fromStage = donor.stage;
            im.name = Stem(w.model);
            doc->EditImports().push_back(im);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Soldiers here can carry it (their gun fields, in the Inspector);\n"
                              "it fires with %s's gun sounds.",
                              donor.Name().c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void BrowsePlayerGuns(Document* doc, const cat::Stage& donor, const cat::Stage& host) {
    if (!ImGui::BeginTable("playerguns", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                                ImGuiTableFlags_ScrollY,
                           ImVec2(0, 220))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("type");
    ImGui::TableSetupColumn("gun");
    ImGui::TableSetupColumn("model");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (const cat::PlayerGun& g : donor.guns) {
        const cat::Weapon* w = cat::WeaponByCrc(g.crc);
        if (!ContainsNoCase(g.name + " " + g.model, g_filter)) {
            continue;
        }
        ImGui::PushID((int)g.crc);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (w != nullptr) {
            ImGui::Text("%d", w->type);
        } else {
            ImGui::TextDisabled("-");
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(g.name.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(LastPart(g.model).c_str());
        ImGui::TableNextColumn();
        const int at = w != nullptr ? FindWeaponImport(*doc, *w) : -1;
        Status status = w == nullptr                                           ? Status::Missing
                        : host.FindGun(g.crc) != nullptr                       ? Status::Here
                        : at >= 0 && doc->Imports()[(size_t)at].player         ? Status::Imported
                                                                               : Status::Available;
        if (ImportButton(status)) {
            doc->Checkpoint();
            if (at >= 0) {
                // The enemy import becomes the whole gun, from this stage.
                Import& im = doc->EditImports()[(size_t)at];
                im.player = true;
                im.fromMission = donor.mission;
                im.fromStage = donor.stage;
            } else {
                Import im;
                im.kind = NATIVE_IMPORT_WEAPON;
                im.weaponType = w->type;
                im.fromMission = donor.mission;
                im.fromStage = donor.stage;
                im.player = true;
                im.name = g.name;
                doc->EditImports().push_back(im);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("The first-person gun (and its enemy model and sounds) from %s.\n"
                              "The player still has to be given it: a pickup, or a loadout.",
                              donor.Name().c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void BrowseProps(Document* doc, const cat::Stage& donor, const cat::Stage& host) {
    if (!ImGui::BeginTable("props", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                           ImGuiTableFlags_ScrollY,
                           ImVec2(0, 220))) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("CRC");
    ImGui::TableSetupColumn("mesh");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (const cat::Prop& x : donor.props) {
        const std::string mesh = LastPart(x.mesh);
        if (!ContainsNoCase(mesh + " " + Hex(x.crc), g_filter)) {
            continue;
        }
        ImGui::PushID((int)x.crc);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(Hex(x.crc).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(mesh.c_str());
        ImGui::TableNextColumn();
        const int at = FindRecordImport(*doc, NATIVE_IMPORT_PROP, donor.mission, donor.stage, x.crc);
        if (ImportButton(at >= 0 ? Status::Imported : host.FindProp(x.crc) != nullptr ? Status::Here
                                                                                       : Status::Available)) {
            doc->Checkpoint();
            Import im;
            im.kind = NATIVE_IMPORT_PROP;
            im.fromMission = donor.mission;
            im.fromStage = donor.stage;
            im.crc = x.crc;
            im.name = Stem(x.mesh);
            doc->EditImports().push_back(im);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void Browse(Document* doc) {
    const auto& stages = cat::Stages();
    if (stages.empty()) {
        ImGui::TextColored(kBad, "No stages found on the disc.");
        return;
    }
    if (g_browseMission == 0) {
        // Start on another stage than this one.
        for (const auto& [m, s] : stages) {
            if (m != doc->mission || s != doc->stage) {
                g_browseMission = m;
                g_browseStage = s;
                break;
            }
        }
    }
    StageCombo("Stage", &g_browseMission, &g_browseStage);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180);
    ImGui::InputTextWithHint("##filter", "filter", g_filter, sizeof(g_filter));
    const cat::Stage& donor = cat::StageAt(g_browseMission, g_browseStage);
    const cat::Stage& host = cat::StageAt(doc->mission, doc->stage);
    if (!donor.ok) {
        ImGui::TextColored(kBad, "%s: %s", donor.Name().c_str(), donor.error.c_str());
        return;
    }
    if (donor.mission == doc->mission && donor.stage == doc->stage) {
        ImGui::TextDisabled("(this stage: everything here is here already)");
    }
    if (ImGui::BeginTabBar("browse")) {
        char label[48];
        std::snprintf(label, sizeof(label), "Soldiers (%zu)###soldiers", donor.soldiers.size());
        if (ImGui::BeginTabItem(label)) {
            BrowseSoldiers(doc, donor, host);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Enemy guns###enemyguns")) {
            BrowseEnemyGuns(doc, donor, host);
            ImGui::EndTabItem();
        }
        std::snprintf(label, sizeof(label), "Player guns (%zu)###playerguns", donor.guns.size());
        if (ImGui::BeginTabItem(label)) {
            BrowsePlayerGuns(doc, donor, host);
            ImGui::EndTabItem();
        }
        std::snprintf(label, sizeof(label), "Props (%zu)###props", donor.props.size());
        if (ImGui::BeginTabItem(label)) {
            BrowseProps(doc, donor, host);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

// ---- Soldier types (soldier-types.json)

int g_selectedType = -1;

enum class PartKind { Body, Uniform, Face, FaceTexture, Headgear };

// What a stage's soldiers use for a part: the names a picker offers.
std::vector<std::string> PartNames(const cat::Stage& st, PartKind kind) {
    std::vector<std::string> out;
    for (const cat::Soldier& x : st.soldiers) {
        std::string v;
        switch (kind) {
        case PartKind::Body: v = LastPart(x.body); break;
        case PartKind::Uniform: v = x.uniform; break;
        case PartKind::Face: v = LastPart(x.face); break;
        case PartKind::FaceTexture: v = x.faceTexture; break;
        case PartKind::Headgear: v = LastPart(x.headgear); break;
        }
        if (!v.empty() && std::find(out.begin(), out.end(), v) == out.end()) {
            out.push_back(v);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// A part's picker: "the base's" (empty), or a stage and one of the names its
// soldiers use (or any name typed in). Headgear also offers "none".
bool PartPicker(const char* label, std::string& value, PartKind kind) {
    bool changed = false;
    ImGui::PushID(label);
    int m = 0, s = 0;
    std::string name;
    const bool none = kind == PartKind::Headgear && value == "none";
    if (!none) {
        ParsePart(value, &m, &s, &name);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(110);
    int pm = m, ps = s;
    if (StageCombo("##stage", &pm, &ps, none ? "none" : "base's")) {
        if (pm == 0) {
            value.clear();
        } else {
            const auto names = PartNames(cat::StageAt(pm, ps), kind);
            const bool keep = std::find(names.begin(), names.end(), name) != names.end();
            value = MakePart(pm, ps, keep || names.empty() ? name : names.front());
        }
        changed = true;
    }
    if (kind == PartKind::Headgear) {
        ImGui::SameLine();
        bool bare = none;
        if (ImGui::Checkbox("none", &bare)) {
            value = bare ? "none" : "";
            changed = true;
        }
    }
    if (m > 0) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(200);
        if (ImGui::BeginCombo("##name", name.c_str())) {
            for (const std::string& n : PartNames(cat::StageAt(m, s), kind)) {
                if (ImGui::Selectable(n.c_str(), n == name)) {
                    value = MakePart(m, s, n);
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        std::string typed = name;
        if (InputString("##typed", typed, 120)) {
            value = MakePart(m, s, typed);
            changed = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Any file or pack texture of that stage, typed in");
        }
    }
    ImGui::PopID();
    return changed;
}

// Problems with a type the game would hit: the file's rules, then whether its
// parts exist where it says.
std::vector<std::string> TypeProblems(const SoldierTypeText& t, int index) {
    std::vector<std::string> out;
    std::string error;
    if (!frontline::overlay::CheckSoldierType(t, error)) {
        out.push_back(error);
        return out;
    }
    const auto& types = Types().types;
    for (int i = 0; i < (int)types.size(); i++) {
        if (i != index && types[(size_t)i].name == t.name) {
            out.push_back("another type has this name");
        }
    }
    const uint32_t crc = cat::Crc32(t.name);
    for (const auto& [m, s] : cat::Stages()) {
        if (cat::StageAt(m, s).FindSoldier(crc) != nullptr) {
            out.push_back("the name's CRC " + Hex(crc) + " is a disc soldier's in " + StageText(m, s) + ": rename it");
            break;
        }
    }
    int m = 0, s = 0;
    std::string name;
    if (ParsePart(t.base, &m, &s, &name)) {
        const uint32_t base = (uint32_t)std::strtoul(name.c_str(), nullptr, 16);
        if (cat::StageAt(m, s).FindSoldier(base) == nullptr) {
            out.push_back("base: " + StageText(m, s) + " has no soldier " + name);
        }
    }
    auto file = [&](const char* what, const std::string& part) {
        int pm = 0, ps = 0;
        std::string n;
        if (part != "none" && ParsePart(part, &pm, &ps, &n) && !cat::StageAt(pm, ps).Has(n)) {
            out.push_back(std::string(what) + ": " + StageText(pm, ps) + " has no " + n);
        }
    };
    file("body", t.body);
    file("face", t.face);
    file("headgear", t.headgear);
    return out;
}

void TypeEditor(Document* doc, int index) {
    TypesDocument& types = Types();
    SoldierTypeText& t = types.types[(size_t)index];
    ImGui::PushID(index);
    std::string name = t.name;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("name");
    ImGui::SameLine(110);
    if (InputString("##name", name, 220)) {
        // This stage's import of it follows the new name.
        const int at = FindTypeImport(*doc, t.name);
        if (at >= 0) {
            doc->Checkpoint(0x03000000u);
            doc->EditImports()[(size_t)at].name = name;
            doc->EditImports()[(size_t)at].crc = cat::Crc32(name);
        }
        t.name = name;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("kind %s", Hex(cat::Crc32(t.name)).c_str());

    // The base: a stage and one of its soldiers.
    int bm = 0, bs = 0;
    std::string baseCrc;
    ParsePart(t.base, &bm, &bs, &baseCrc);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("base");
    ImGui::SameLine(110);
    int pm = bm, ps = bs;
    if (StageCombo("##basestage", &pm, &ps)) {
        const cat::Stage& st = cat::StageAt(pm, ps);
        t.base = st.soldiers.empty() ? MakePart(pm, ps, baseCrc) : MakePart(pm, ps, Hex(st.soldiers.front().crc));
    }
    if (bm > 0) {
        const cat::Stage& st = cat::StageAt(bm, bs);
        const cat::Soldier* cur = st.FindSoldier((uint32_t)std::strtoul(baseCrc.c_str(), nullptr, 16));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(330);
        const std::string preview = cur != nullptr ? cur->Describe() + " (" + Hex(cur->crc) + ")" : baseCrc;
        if (ImGui::BeginCombo("##base", preview.c_str())) {
            for (const cat::Soldier& x : st.soldiers) {
                const std::string label = x.Describe() + " (" + Hex(x.crc) + ")";
                if (ImGui::Selectable(label.c_str(), &x == cur)) {
                    t.base = MakePart(bm, bs, Hex(x.crc));
                }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::TextDisabled("The base gives the skeleton, hit boxes and whatever no part replaces.");
    PartPicker("body", t.body, PartKind::Body);
    PartPicker("uniform", t.uniform, PartKind::Uniform);
    PartPicker("face", t.face, PartKind::Face);
    PartPicker("face texture", t.faceTexture, PartKind::FaceTexture);
    PartPicker("headgear", t.headgear, PartKind::Headgear);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("headgear at");
    ImGui::SameLine(110);
    ImGui::Checkbox("##hasoffset", &t.hasHeadgearOffset);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Off: the base's (or the headgear's own stage's) offset");
    }
    if (t.hasHeadgearOffset) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(240);
        ImGui::DragFloat3("##offset", t.headgearOffset, 0.01f, -10, 10, "%.3f");
    }
    int vm = 0, vs = 0;
    if (!t.voice.empty()) {
        std::sscanf(t.voice.c_str(), "%d_%d", &vm, &vs);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("voice");
    ImGui::SameLine(110);
    if (StageCombo("##voice", &vm, &vs, "base's")) {
        t.voice = vm > 0 ? StageText(vm, vs) : "";
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(only 2_1 and 3_3 have real voice banks)");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("note");
    ImGui::SameLine(110);
    InputString("##note", t.note, 330);
    for (const std::string& problem : TypeProblems(t, index)) {
        ImGui::TextColored(kBad, "%s", problem.c_str());
    }
    ImGui::PopID();
}

void SoldierTypes(Document* doc) {
    TypesDocument& types = Types();
    ImGui::Text("%zu type(s)%s%s", types.types.size(), types.Dirty() ? ", unsaved" : "",
                types.Pending() ? ", saved since the game read it" : "");
    ImGui::SameLine();
    ImGui::BeginDisabled(!types.Dirty());
    if (ImGui::SmallButton("Save types")) {
        types.Save();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Revert types")) {
        types.Load();
        g_selectedType = -1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton("New type")) {
        SoldierTypeText t;
        int n = (int)types.types.size() + 1;
        do {
            t.name = "new_type_" + std::to_string(n++);
        } while (std::any_of(types.types.begin(), types.types.end(),
                             [&](const SoldierTypeText& o) { return o.name == t.name; }));
        const cat::Stage& host = cat::StageAt(doc->mission, doc->stage);
        if (!host.soldiers.empty()) {
            t.base = MakePart(host.mission, host.stage, Hex(host.soldiers.front().crc));
        }
        types.types.push_back(t);
        g_selectedType = (int)types.types.size() - 1;
    }
    if (g_selectedType >= (int)types.types.size()) {
        g_selectedType = -1;
    }
    if (g_selectedType >= 0) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Duplicate")) {
            SoldierTypeText t = types.types[(size_t)g_selectedType];
            t.name += "_copy";
            types.types.push_back(t);
            g_selectedType = (int)types.types.size() - 1;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete type")) {
            types.types.erase(types.types.begin() + g_selectedType);
            g_selectedType = -1;
        }
    }
    if (!types.status.empty()) {
        ImGui::TextDisabled("%s", types.status.c_str());
    }
    if (ImGui::BeginTable("types", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("used here");
        ImGui::TableSetupColumn("type");
        ImGui::TableSetupColumn("base");
        ImGui::TableHeadersRow();
        for (int i = 0; i < (int)types.types.size(); i++) {
            const SoldierTypeText& t = types.types[(size_t)i];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const int at = FindTypeImport(*doc, t.name);
            bool used = at >= 0;
            if (ImGui::Checkbox("##used", &used)) {
                doc->Checkpoint();
                if (used) {
                    Import im;
                    im.kind = NATIVE_IMPORT_TYPE;
                    im.name = t.name;
                    im.crc = cat::Crc32(t.name);
                    doc->EditImports().push_back(im);
                } else {
                    doc->EditImports().erase(doc->EditImports().begin() + at);
                }
            }
            ImGui::TableNextColumn();
            const bool bad = !TypeProblems(t, i).empty();
            const std::string label = t.name + (bad ? "  (problems)" : "");
            if (bad) {
                ImGui::PushStyleColor(ImGuiCol_Text, kBad);
            }
            if (ImGui::Selectable(label.c_str(), i == g_selectedType, ImGuiSelectableFlags_SpanAllColumns)) {
                g_selectedType = i == g_selectedType ? -1 : i;
            }
            if (bad) {
                ImGui::PopStyleColor();
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", t.base.c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (g_selectedType >= 0) {
        ImGui::Separator();
        TypeEditor(doc, g_selectedType);
    }
}

}  // namespace

void ImportsWindow(int mission, int stage, int difficulty, Document* doc) {
    ImGui::SetNextWindowPos(ImVec2(560, 40), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(660, 640), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Imports")) {
        ImGui::End();
        return;
    }
    if (doc == nullptr) {
        ImGui::TextDisabled("No level drawn yet");
        ImGui::End();
        return;
    }
    TypesDocument& types = Types();
    ImGui::Text("Stage %d_%d: %zu import(s)%s%s", mission, stage, doc->Imports().size(),
                doc->Dirty() ? ", unsaved" : "", doc->Pending() ? ", not applied" : "");
    ImGui::SameLine();
    const bool any = doc->Dirty() || doc->Pending() || types.Dirty() || types.Pending();
    ImGui::BeginDisabled(!any);
    if (ImGui::Button("Apply (restart stage)")) {
        bool ok = !types.Dirty() || types.Save();
        ok = ok && doc->Save();
        if (ok) {
            RestartStage(mission, stage, difficulty);
            doc->status += "; restarting the stage";
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("Saves the stage's overlay (and soldier-types.json if changed),\n"
                          "then restarts the stage so the game loads what it imports.");
    }
    if (ImGui::CollapsingHeader("This stage's imports", ImGuiTreeNodeFlags_DefaultOpen)) {
        StageImports(doc);
    }
    if (ImGui::CollapsingHeader("Browse a stage", ImGuiTreeNodeFlags_DefaultOpen)) {
        Browse(doc);
    }
    if (ImGui::CollapsingHeader("Soldier types (soldier-types.json)")) {
        SoldierTypes(doc);
    }
    ImGui::End();
}

// ---- The Inspector's pickers

std::string LookName(const Document& doc, uint32_t crc) {
    const cat::Stage& host = cat::StageAt(doc.mission, doc.stage);
    if (const cat::Soldier* x = host.FindSoldier(crc)) {
        return x->Describe();
    }
    for (const Import& im : doc.Imports()) {
        if (im.kind == NATIVE_IMPORT_SOLDIER && UseCrc(im) == crc) {
            const cat::Soldier* x = cat::StageAt(im.fromMission, im.fromStage).FindSoldier(im.crc);
            return "[" + StageText(im.fromMission, im.fromStage) + "] " + (x != nullptr ? x->Describe() : Hex(im.crc));
        }
        if (im.kind == NATIVE_IMPORT_TYPE && im.crc == crc) {
            return "[type] " + im.name;
        }
    }
    return Hex(crc) + (crc != 0 ? " (not in this stage)" : "");
}

std::string GunName(uint32_t crc) {
    if (crc == 0) {
        return "(none)";
    }
    const cat::Weapon* w = cat::WeaponByCrc(crc);
    return w != nullptr ? w->name + " (type " + std::to_string(w->type) + ")" : Hex(crc);
}

bool LookCombo(const char* label, const Document& doc, uint32_t current, uint32_t* picked) {
    bool chosen = false;
    if (!ImGui::BeginCombo(label, LookName(doc, current).c_str())) {
        return false;
    }
    const cat::Stage& host = cat::StageAt(doc.mission, doc.stage);
    for (const cat::Soldier& x : host.soldiers) {
        const std::string text = x.Describe() + "##" + Hex(x.crc);
        if (ImGui::Selectable(text.c_str(), x.crc == current)) {
            *picked = x.crc;
            chosen = true;
        }
    }
    bool first = true;
    for (const Import& im : doc.Imports()) {
        if (im.kind != NATIVE_IMPORT_SOLDIER && im.kind != NATIVE_IMPORT_TYPE) {
            continue;
        }
        const uint32_t crc = UseCrc(im);
        if (im.kind == NATIVE_IMPORT_SOLDIER && im.alias == 0 && host.FindSoldier(im.crc) != nullptr) {
            continue;  // the stage keeps its own: listed above
        }
        if (first) {
            ImGui::SeparatorText("imported");
            first = false;
        }
        const std::string text = LookName(doc, crc) + "##i" + Hex(crc);
        if (ImGui::Selectable(text.c_str(), crc == current)) {
            *picked = crc;
            chosen = true;
        }
    }
    ImGui::EndCombo();
    return chosen;
}

bool GunCombo(const char* label, const Document& doc, uint32_t current, uint32_t* picked) {
    bool chosen = false;
    if (!ImGui::BeginCombo(label, GunName(current).c_str())) {
        return false;
    }
    if (ImGui::Selectable("(none)", current == 0)) {
        *picked = 0;
        chosen = true;
    }
    for (const cat::Weapon& w : cat::Weapons()) {
        if (w.model.empty()) {
            continue;
        }
        const bool here = GunHere(doc, w);
        std::string text = w.name + " (type " + std::to_string(w.type) + ")";
        bool onDisc = true;
        if (!here) {
            const auto holders = cat::StagesWith(w.model);
            onDisc = !holders.empty();
            text += onDisc ? "  - imports it from " + StageText(holders.front().first, holders.front().second)
                           : "  - no model on the disc";
        }
        ImGui::BeginDisabled(!onDisc);
        if (ImGui::Selectable((text + "##" + std::to_string(w.type)).c_str(), w.crc == current)) {
            *picked = w.crc;
            chosen = true;
        }
        ImGui::EndDisabled();
    }
    ImGui::EndCombo();
    return chosen;
}

bool ImportGunIfNeeded(Document& doc, uint32_t weaponCrc, int* fromMission, int* fromStage) {
    const cat::Weapon* w = cat::WeaponByCrc(weaponCrc);
    if (w == nullptr || w->model.empty() || GunHere(doc, *w)) {
        return false;
    }
    const auto holders = cat::StagesWith(w->model);
    if (holders.empty()) {
        return false;
    }
    Import im;
    im.kind = NATIVE_IMPORT_WEAPON;
    im.weaponType = w->type;
    im.fromMission = holders.front().first;
    im.fromStage = holders.front().second;
    im.name = Stem(w->model);
    doc.EditImports().push_back(im);
    *fromMission = im.fromMission;
    *fromStage = im.fromStage;
    return true;
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
