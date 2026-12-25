// The Level window's Effects section: see editor_effects.h.
//
// Like the sky's (editor_sky.mm), its file isn't the stage's overlay, and edits are
// kept here until Save, over stage restarts too. A change shows in the next frame.
// Every stage has the same effects, so there's one list for them all.
//
// FRONTLINE_EDITOR_EFFECT=<name>, with FRONTLINE_EDITOR_SHOW=1 and
// FRONTLINE_EDITOR_LEVEL=1: brings the section into view with that effect chosen, and
// plays it (for display dumps).

#ifdef FRONTLINE_EDITOR

#include "editor/editor_effects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "editor/editor_internal.h"
#include "editor/editor_widgets.h"
#include "effects_file.h"
#include "imgui.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::editor {
namespace {

using effects::Entry;
using render::EffectKind;
using render::EffectLook;
using render::FlashLook;

constexpr uint32_t kJustNow = 120;  // passes: an effect drawn since is on the screen

effects::File g_file;
bool g_loaded, g_dirty, g_changed;  // (changed: since the game was sent it)
uint32_t g_set;                     // render::EffectLooksSet then
std::string g_error;
std::map<std::string, Entry> g_setAside;  // entries turned to the disc's, in case they're turned back
std::string g_chosen, g_chosenFlash;
char g_filter[64];
float g_ahead = 8.0f, g_up, g_seconds = 3.0f;
bool g_whole = true;

void Load() {
    g_error.clear();
    if (!effects::Read(g_file, g_error)) {
        g_file = effects::File();
    }
    g_loaded = true;
    g_dirty = false;
    g_setAside.clear();
}

void Changed() { g_dirty = g_changed = true; }

// What blast an effect is a part of: ExpMdFire for ExpMdFire_Smoke1, Exp_Banger for
// Exp_BangerFireB, Grenade for GrenadeShrap.
std::string BlastOf(std::string name) {
    while (name.size() > 2 && name[name.size() - 2] == '_' && std::isdigit(name.back())) {
        name.resize(name.size() - 2);  // (a stage's: uboat_burning_fire_1_3)
    }
    const size_t last = name.rfind('_');
    if (last != std::string::npos && name.substr(0, last) != "Exp") {
        return name.substr(0, last);
    }
    size_t end = last == std::string::npos ? 1 : last + 2;
    while (end < name.size() && std::islower(name[end])) {
        end++;
    }
    return name.substr(0, end);
}

void Play(const std::map<std::string, uint32_t>& names, bool stop) {
    NativeEditorEffect e = {};
    e.gun = -1;
    e.ahead = g_ahead, e.up = g_up, e.seconds = g_seconds;
    e.stop = stop ? 1 : 0;
    std::string parts = g_chosen;
    for (const auto& [name, id] : names) {
        const bool alternate = name.ends_with("ALT") != g_chosen.ends_with("ALT");  // (the cheat's)
        if (g_whole && name != g_chosen && !alternate && BlastOf(name) == BlastOf(g_chosen)) {
            parts += "+" + name;
        }
    }
    std::snprintf(e.effects, sizeof(e.effects), "%s", parts.c_str());
    PlayEffect(e);
}

void Fire(const FlashLook& look) {
    NativeEditorEffect e = {};
    e.ahead = std::min(g_ahead, 3.0f), e.seconds = std::min(g_seconds, 0.5f);
    if (!look.guns.empty()) {
        e.gun = look.guns.front();
    } else {  // every other gun's: one that no entry has
        const auto taken = [&](int gun) {
            return std::any_of(g_file.flashes.begin(), g_file.flashes.end(), [&](const auto& f) {
                return std::find(f.second.guns.begin(), f.second.guns.end(), gun) != f.second.guns.end();
            });
        };
        while (taken(e.gun)) {
            e.gun++;
        }
    }
    PlayEffect(e);
}

bool Number(const char* label, float* v, float lo, float hi, const char* tip, const char* format = "%.2f") {
    if (!Slider(label, v, lo, hi, tip, format)) {
        return false;
    }
    *v = std::round(*v * 1000.0f) / 1000.0f;
    return true;
}

bool Tint(float v[3], const char* tip) {
    const bool changed = ImGui::DragFloat3("Tint", v, 0.01f, 0.0f, 3.0f, "%.2f");
    Tip(tip);
    return changed;
}

bool LookFields(EffectLook& l) {
    using enum EffectKind;
    const bool sheet = l.kind != kFlash && l.kind != kPuff && l.kind != kChunks;
    const bool thrown = l.kind == kDirt || l.kind == kSplash;
    const bool fire = l.kind == kFlash || l.kind == kFireball || l.kind == kFlame;
    bool changed = Number("Size", &l.size, 0.0f, 4.0f, "Times the disc's; 0 isn't drawn");
    if (fire) {
        changed |= Number("Light", &l.light, 0.0f, 3.0f, "How bright its fire is");
        changed |= Number("Times white", &l.over, 0.0f, 8.0f, "With HDR, its hottest fire; 0 for as much as its kind has", "%.1f");
    }
    if (l.kind == kFlash) {
        changed |= Number("Frames", &l.frames, 1.0f, 12.0f, "How long it lasts, at 60 a second", "%.0f");
        return changed | Tint(l.tint, "Its light's color, times this");
    }
    changed |= Number("Cover", &l.cover, 0.0f, 4.0f, "How much it hides");
    changed |= Tint(l.tint, "Its color, times this: over 1 for something pale");
    if (l.kind == kSmoke || thrown || l.kind == kChunks) {
        changed |= Number("The disc's color", &l.own, 0.0f, 1.0f, "How much of its color is the disc's, not the tint's");
    }
    changed |= Number("Share", &l.share, 0.01f, 1.0f, "How many of the disc's particles are drawn");
    changed |= Number("At most", &l.most, 0.0f, 150.0f, "Not many more than this at a time, for what goes on and on; 0 for any number", "%.0f");
    if (sheet && l.kind != kFlame) {
        changed |= Number("Burst", &l.burst, 0.0f, 1.0f, "How much of its way it flies at once; 0 evenly, as the disc's");
        changed |= Number("Ground", &l.ground, 0.0f, 2.0f, "It fades out over this much above the ground, in meters. A blast set off after a change shows it");
        changed |= Number("Flash", &l.flash, 0.0f, 4.0f, "Half the width of a flash it goes off with, in meters; 0 for none");
        if (l.flash > 0.0f) {
            changed |= Number("Flash's frames", &l.frames, 1.0f, 12.0f, "How long that lasts, at 60 a second", "%.0f");
        }
    }
    if (thrown) {
        bool spray = l.spray > 0.5f;
        if (ImGui::Checkbox("Loose bits only", &spray)) {
            l.spray = spray ? 1.0f : 0.0f;
            changed = true;
        }
        Tip("A spray of clods or drops, not a column");
    }
    return changed;
}

bool FlashFields(FlashLook& l) {
    bool changed = Number("In hand", &l.size, 0.0f, 2.0f, "The player's own, times the disc's");
    changed |= Number("In the scene", &l.world, 0.02f, 1.5f, "Anyone else's, or a mounted gun's: half its width in meters");
    changed |= Number("Jet", &l.jet, 0.0f, 3.0f, "How much longer than wide that is from the side");
    changed |= Number("Frames", &l.frames, 1.0f, 5.0f, "How long it lasts, at 60 a second", "%.0f");
    changed |= Number("Vary", &l.vary, 0.0f, 1.0f, "How much weaker some shots' are");
    changed |= Number("Core", &l.core, 0.0f, 1.0f, "The white-hot middle");
    changed |= Number("Ball", &l.ball, 0.0f, 1.0f, "The burning gas around it");
    changed |= Number("Tongues", &l.tongues, 0.0f, 10.0f, "How many are thrown out of that", "%.0f");
    changed |= Number("Reach", &l.reach, 0.0f, 1.5f, "How far those go past it");
    changed |= Number("Light", &l.light, 0.0f, 2.0f, "");
    changed |= Number("Times white", &l.over, 0.0f, 8.0f, "With HDR, its core", "%.1f");
    changed |= Number("Smoke", &l.smoke, 0.0f, 1.0f, "What's left as it goes");
    changed |= Number("Ahead", &l.ahead, 0.0f, 0.5f, "How far before the muzzle, in meters: the gun hides what's behind it");
    return changed | Tint(l.tint, "Its light's color, times this");
}

// The list: those on the screen first.
void List(const std::map<std::string, uint32_t>& names) {
    const std::map<uint32_t, uint32_t> seen = render::EffectsSeen();
    std::vector<std::string> now, rest;
    for (const auto& [name, id] : names) {
        if (g_filter[0] != 0 && strcasestr(name.c_str(), g_filter) == nullptr) {
            continue;
        }
        const auto at = seen.find(id);
        (at != seen.end() && at->second < kJustNow ? now : rest).push_back(name);
    }
    ImGui::SetNextItemWidth(-60.0f);
    ImGui::InputTextWithHint("Find", "part of a name", g_filter, sizeof(g_filter));
    if (!ImGui::BeginChild("effects", ImVec2(0, 190), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY)) {
        ImGui::EndChild();
        return;
    }
    const auto rows = [&](const char* title, const std::vector<std::string>& list) {
        if (list.empty()) {
            return;
        }
        ImGui::TextDisabled("%s", title);
        ImGui::PushID(title);
        for (const std::string& name : list) {
            const auto entry = g_file.effects.find(name);
            const bool ours = entry != g_file.effects.end();
            const std::string what = !ours ? "the disc's"
                                     : entry->second.same.empty() ? effects::kKindNames[(int)entry->second.look.kind]
                                                                  : "as " + entry->second.same;
            if (ImGui::Selectable((name + "##row").c_str(), name == g_chosen, 0)) {
                g_chosen = name;
            }
            ImGui::SameLine(230.0f);
            ImGui::TextDisabled("%s", what.c_str());
        }
        ImGui::PopID();
    };
    rows("On the screen", now);
    rows("All", rest);
    ImGui::EndChild();
}

void Chosen(const std::map<std::string, uint32_t>& names) {
    ImGui::Text("%s", g_chosen.c_str());
    const bool placed = g_chosen.starts_with("picture ");
    if (placed) {
        Tip("Whatever stands in a level with this picture");
    }
    ImGui::BeginDisabled(placed);
    ImGui::SameLine();
    if (ImGui::SmallButton("Play")) {
        Play(names, false);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Stop")) {
        Play(names, true);
    }
    ImGui::SameLine();
    ImGui::Checkbox("The whole blast", &g_whole);
    Tip("Its other parts too, by their names: scripts start each on its own");
    ImGui::EndDisabled();

    auto entry = g_file.effects.find(g_chosen);
    const bool ours = entry != g_file.effects.end();
    if (ours && !entry->second.same.empty()) {
        ImGui::Text("As %s", entry->second.same.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Make it its own")) {
            const auto other = g_file.effects.find(entry->second.same);
            entry->second = Entry{.look = other != g_file.effects.end() ? other->second.look : EffectLook()};
            Changed();
        } else {
            ImGui::SameLine();
            if (ImGui::SmallButton("Go to it")) {
                g_chosen = entry->second.same;
            }
        }
        return;
    }
    const char* now = ours ? effects::kKindNames[(int)entry->second.look.kind] : "the disc's";
    if (ImGui::BeginCombo("Look", now)) {
        if (ImGui::Selectable("the disc's", !ours) && ours) {
            g_setAside[g_chosen] = entry->second;
            const std::string gone = g_chosen;
            for (auto& [name, e] : g_file.effects) {  // (those that were as it keep what they had)
                if (e.same == gone) {
                    e = entry->second;
                }
            }
            g_file.effects.erase(entry);
            Changed();
            ImGui::EndCombo();
            return;
        }
        for (int k = 0; k < render::kNumEffectKinds; k++) {
            if (ImGui::Selectable(effects::kKindNames[k], ours && (int)entry->second.look.kind == k)) {
                if (!ours) {
                    const auto aside = g_setAside.find(g_chosen);
                    entry = g_file.effects.emplace(g_chosen, aside != g_setAside.end() ? aside->second : Entry()).first;
                }
                entry->second.look.kind = (EffectKind)k;
                Changed();
            }
        }
        ImGui::EndCombo();
    }
    if (entry != g_file.effects.end() && LookFields(entry->second.look)) {
        Changed();
    }
}

void Flashes() {
    if (g_file.flashes.empty() || !ImGui::TreeNode("Muzzle flashes")) {
        return;
    }
    auto flash = g_file.flashes.find(g_chosenFlash);
    if (flash == g_file.flashes.end()) {
        flash = g_file.flashes.begin();
        g_chosenFlash = flash->first;
    }
    if (ImGui::BeginCombo("Guns", g_chosenFlash.c_str())) {
        for (const auto& [name, look] : g_file.flashes) {
            if (ImGui::Selectable(name.c_str(), name == g_chosenFlash)) {
                g_chosenFlash = name;
            }
        }
        ImGui::EndCombo();
    }
    flash = g_file.flashes.find(g_chosenFlash);
    std::string types;
    for (const int gun : flash->second.guns) {
        types += (types.empty() ? "" : ", ") + std::to_string(gun);
    }
    ImGui::TextDisabled("Weapon types: %s", types.empty() ? "every other" : types.c_str());
    if (ImGui::SmallButton("Fire")) {
        Fire(flash->second);
    }
    Tip("In the scene, from the side. The player's own shows when the player shoots");
    ImGui::SameLine();
    if (ImGui::SmallButton("Stop")) {
        PlayEffect({.gun = -1, .stop = 1});
    }
    if (FlashFields(flash->second)) {
        Changed();
    }
    ImGui::TreePop();
}

}  // namespace

void EffectsControls(const NativeEditorFrame* f) {
    if (!g_loaded) {
        Load();
        g_set = render::EffectLooksSet();
    }
    ImGui::SeparatorText("Effects");
    static int s_asked = std::getenv("FRONTLINE_EDITOR_EFFECT") != nullptr ? 60 : 0;  // frames till it's played
    if (s_asked > 0) {
        ImGui::SetScrollHereY(0.0f);
        g_chosen = std::getenv("FRONTLINE_EDITOR_EFFECT");
        if (--s_asked == 0) {
            Play(render::EffectNames(), false);
        }
    }
    if (!g_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", g_error.c_str());
    }
    if (!RealisticEffects()) {
        ImGui::TextDisabled("The Effects setting is on Original: the disc's, whatever is set here.");
        return;
    }
    ImGui::PushID("effects");  // (other sections have some of the same names)
    if (ImGui::Button(g_dirty ? "Save effects.json *###save" : "Save effects.json###save")) {
        g_error.clear();
        if (effects::Write(g_file, g_error)) {
            g_dirty = false;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        Load();
        g_changed = true;
    }
    Tip("Forgets what isn't saved");
    ImGui::SameLine();
    bool hidden = render::EffectsHidden();
    if (ImGui::Checkbox("Compare: show the disc's", &hidden)) {
        render::SetEffectsHidden(hidden);
    }
    Tip("Shows the disc's effects and flashes till it's unticked. It changes nothing in the file.");
    HdrCompareBox();

    const std::map<std::string, uint32_t> names = render::EffectNames();
    List(names);
    if (!g_chosen.empty()) {
        Chosen(names);
    }
    if (ImGui::TreeNode("How it's played")) {
        Slider("Before the camera", &g_ahead, 1.0f, 60.0f, "In meters", "%.0f");
        Slider("Above the ground", &g_up, 0.0f, 20.0f, "In meters", "%.1f");
        Slider("Again every", &g_seconds, 0.0f, 15.0f, "In seconds; 0 for once", "%.1f");
        ImGui::TextDisabled("%s", f->frozen != 0 ? "The game is frozen: only the particles go on." : "");
        ImGui::TreePop();
    }
    Flashes();
    ImGui::PopID();

    if (const uint32_t set = render::EffectLooksSet(); set != g_set) {  // a stage has read the file
        g_set = set;
        if (g_dirty) {
            g_changed = true;
        } else {
            Load();  // (it may have been changed by hand)
        }
    }
    if (g_changed) {
        render::PreviewEffectLooks(effects::LooksOf(g_file));
        render::PreviewFlashLooks(effects::FlashesOf(g_file));
        g_changed = false;
    }
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
