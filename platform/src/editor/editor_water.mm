// The Level window's Water section: see editor_water.h.
//
// Like the sky's (editor_sky.mm), its file isn't the stage's overlay, and edits
// are kept here until Save, over stage restarts too. A change shows in the next
// frame; one of where the water is, which its map is made again for, once the
// mouse lets go.

#ifdef FRONTLINE_EDITOR

#include "editor/editor_water.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "editor/editor_widgets.h"
#include "grade.h"
#include "imgui.h"
#include "render/water.h"
#include "water_file.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::editor {
namespace {

using water::Entry;

water::File g_file;
bool g_loaded, g_dirty;
std::string g_error;
std::map<std::string, Entry> g_setAside;  // entries turned to "original", in case they're turned back

// What the game was last sent, or read by itself.
struct {
    bool valid, drawn;
    std::string key;
    render::Water water;
    uint32_t set;  // render::WatersSet then
} g_sent;

void Load() {
    g_error.clear();
    if (!water::Read(g_file, g_error)) {
        g_file = water::File();
    }
    g_loaded = true;
    g_dirty = false;
    g_setAside.clear();
}

// Which of the fields differ, a bit each.
unsigned Differ(render::Water& a, render::Water& b) {
    unsigned fields = 0;
    for (int i = 0; i < water::kNumFields; i++) {
        const water::Field& f = water::kFields[i];
        fields |= std::memcmp(f.at(a), f.at(b), sizeof(float) * (size_t)f.count) != 0 ? 1u << i : 0u;
    }
    return fields;
}

// The stage's entry, or null; and its water.
Entry* Resolve(const std::string& key, render::Water* water) {
    std::string from;
    Entry* entry = water::EntryFor(g_file, key, &from);
    *water = entry != nullptr ? water::WaterOf(g_file, *entry) : render::Water();
    return entry;
}

// Has the game show the stage's water if it isn't what it has.
void Send(const std::string& key, bool reloaded) {
    const uint32_t set = render::WatersSet();
    const bool same = g_sent.valid && set == g_sent.set && key == g_sent.key;
    if (!same && !g_dirty && !reloaded) {
        Load();  // the game just read it, and it may have been changed by hand
        render::Water water;
        const bool drawn = Resolve(key, &water) != nullptr;
        g_sent = {true, drawn, key, water, set};
        return;
    }
    render::Water water;
    const bool drawn = Resolve(key, &water) != nullptr;
    const bool place = same && drawn == g_sent.drawn && SamePlace(water, g_sent.water);
    if (place && Differ(water, g_sent.water) == 0 && water.hide == g_sent.water.hide && water.calm == g_sent.water.calm) {
        return;
    }
    if (!place && drawn && ImGui::IsAnyItemActive()) {
        return;  // (till it's let go)
    }
    render::PreviewWater(drawn ? &water : nullptr, key.c_str());
    g_sent = {true, drawn, key, water, set};
}

bool Color(const char* label, float v[3], const char* tip) {
    const bool changed = ImGui::ColorEdit3(label, v, ImGuiColorEditFlags_Float);
    Tip(tip);
    for (int c = 0; c < 3 && changed; c++) {
        v[c] = std::round(v[c] * 1000.0f) / 1000.0f;
    }
    return changed;
}

void Fields(render::Water& w) {
    if (ImGui::TreeNodeEx("Waves", ImGuiTreeNodeFlags_DefaultOpen)) {
        Slider("Height", &w.sea.height, 0.0f, 3.0f, "Of the highest third of the waves, trough to crest");
        Slider("Length", &w.sea.length, 1.0f, 60.0f, "Of the biggest waves. About 14 times the height is a rough sea", "%.1f");
        Slider("Wind", &w.sea.wind, 0.0f, 360.0f, "The way it blows, and the waves go: from +x to +y", "%.0f deg");
        Slider("Chop", &w.sea.chop, 0.0f, 2.0f, "How far the crests are pinched; 0 for round ones");
        Slider("Ripples", &w.sea.ripples, 0.0f, 3.0f, "The smallest waves");
        Slider("Whitecaps", &w.whitecaps, 0.0f, 1.5f, "0 none, about 1 a storm");
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Color", ImGuiTreeNodeFlags_DefaultOpen)) {
        Color("Shallow", w.shallow, "Its own color where it's shallow");
        Color("Deep", w.deep, "Its own color where it's deep");
        Color("Crests", w.crest, "The light that comes through the waves");
        Color("Foam", w.foam, "");
        Slider("Reflection", &w.reflect, 0.0f, 2.0f, "How bright the sky is in it");
        Slider("Surroundings", &w.around, 0.0f, 2.0f, "How bright what stands around it is in it (with ray tracing)");
        bool mirrored = w.mirrored > 0.0f;
        if (ImGui::Checkbox("Lights under it show", &mirrored)) {
            w.mirrored = mirrored ? 1.0f : 0.0f;
        }
        Tip("The disc hangs lamps upside down under some canals, to look mirrored");
        Slider("Murk", &w.murk, 0.05f, 8.0f, "How fast it hides what's under it", "%.2f", ImGuiSliderFlags_Logarithmic);
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Surf", ImGuiTreeNodeFlags_DefaultOpen)) {
        Slider("Breakers", &w.surf, 0.0f, 2.0f, "Their height; 0 for no surf");
        Slider("Apart", &w.surfLength, 3.0f, 30.0f, "From one breaker to the next", "%.1f");
        Slider("Wash", &w.wash, 0.0f, 1.0f, "How high they run up the shore");
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Where it is")) {
        ImGui::DragFloat("Level", &w.level, 0.01f, 0.0f, 0.0f, "%.2f");
        Tip("Its height. The disc's water that lies flat there is replaced");
        Slider("Within", &w.tolerance, 0.01f, 1.0f, "How far from that the disc's may lie");
        Slider("Reach", &w.reach, 0.0f, 30.0f, "How far it goes on under the shore, past the disc's edge", "%.1f");
        Slider("Slope", &w.slope, 0.01f, 1.0f, "How fast it deepens from the shore, where the disc has no bed");
        std::string materials;
        for (render::WaterMaterial m : w.materials) {
            materials += (materials.empty() ? "" : ", ") + water::MaterialName(m);
        }
        ImGui::TextDisabled("Materials: %s", materials.empty() ? "none" : materials.c_str());
        Tip("The disc's that are its water. These lists are changed in the file");
        std::string also;
        for (float height : w.also) {
            char text[32];
            std::snprintf(text, sizeof(text), "%s%.2f", also.empty() ? "" : ", ", (double)height);
            also += text;
        }
        if (!also.empty()) {
            ImGui::TextDisabled("Also at: %s", also.c_str());
        }
        ImGui::TreePop();
    }
}

}  // namespace

void WaterControls(const NativeEditorFrame* f) {
    if (!g_loaded) {
        Load();
    }
    ImGui::SeparatorText("Water");
    if (!g_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", g_error.c_str());
    }
    if (!RealisticWater()) {
        ImGui::TextDisabled("The Water setting is on Original: the disc's water, whatever is set here.");
        return;
    }
    ImGui::PushID("water");  // (the Sky section has some of the same names)
    const std::string key = grade::StageKey(f->mission, f->stage);
    std::string from;
    Entry* entry = water::EntryFor(g_file, key, &from);
    ImGui::Text("Stage %s: %s%s", key.c_str(), entry == nullptr ? "the disc's" : from == key ? "its own" : "the same as ",
                entry == nullptr || from == key ? "" : from.c_str());
    const int replaces = render::WaterReplaces();
    if (entry != nullptr && replaces > 0) {
        ImGui::SameLine();
        ImGui::TextDisabled("(for %d of the disc's triangles)", replaces);
    } else if (entry != nullptr && replaces == 0) {
        ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "None of its materials lie at %.2f: the disc's is shown.",
                           (double)water::WaterOf(g_file, *entry).level);
    }

    if (ImGui::Button(g_dirty ? "Save water.json *###save" : "Save water.json###save")) {
        g_error.clear();
        if (water::Write(g_file, g_error)) {
            g_dirty = false;
        }
    }
    ImGui::SameLine();
    bool reloaded = false;
    if (ImGui::Button("Reload")) {
        Load();
        reloaded = true;
        entry = water::EntryFor(g_file, key, &from);
    }
    Tip("Forgets what isn't saved");

    // Without an entry, there's none to go back to but what was set aside, or the day's.
    bool original = entry == nullptr, other = true;
    if (original && !g_setAside.contains(key)) {
        water::File without = g_file;
        without.stages.erase(key);
        other = water::EntryFor(without, key, &from) != nullptr;
    }
    ImGui::BeginDisabled(!other);
    if (ImGui::Checkbox("The disc's water", &original)) {
        if (original) {
            if (const auto own = g_file.stages.find(key); own != g_file.stages.end()) {
                g_setAside[key] = own->second;
            }
            g_file.stages[key] = Entry{.same = "original"};
        } else if (const auto aside = g_setAside.find(key); aside != g_setAside.end()) {
            g_file.stages[key] = aside->second;
        } else {
            g_file.stages.erase(key);  // the day's
        }
        g_dirty = true;
        entry = water::EntryFor(g_file, key, &from);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    bool hidden = render::WaterHidden();
    if (ImGui::Checkbox("Compare: show the disc's", &hidden)) {
        render::SetWaterHidden(hidden);
    }
    Tip("Shows the disc's water till it's unticked. It changes nothing in the file.");
    if (!other) {
        ImGui::TextDisabled("water.json has none for this stage: it needs its materials there first.");
    }

    if (entry != nullptr) {
        if (ImGui::BeginCombo("Start from", "another stage's look")) {
            for (const auto& [name, e] : g_file.stages) {
                if (e.same.empty() && &e != entry && ImGui::Selectable(name.c_str())) {
                    constexpr unsigned kPlace = (1u << water::kNumPlace) - 1;
                    render::Water look = e.values;
                    for (int i = water::kNumPlace; i < water::kNumFields; i++) {
                        const water::Field& field = water::kFields[i];
                        std::copy_n(field.at(look), field.count, field.at(entry->values));
                    }
                    entry->fields = (entry->fields & kPlace) | (e.fields & ~kPlace);
                    g_dirty = true;
                }
            }
            ImGui::EndCombo();
        }
        Tip("Copies its waves, colors and surf here, but not where it is");
        if (from != key) {
            ImGui::TextDisabled("Changes here change %s's too.", from.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Make it this stage's own")) {
                const Entry copy = *entry;
                g_file.stages[key] = copy;
                g_dirty = true;
                entry = water::EntryFor(g_file, key, &from);
            }
        }
        render::Water before = water::WaterOf(g_file, *entry), edited = before;
        Fields(edited);
        if (const unsigned touched = Differ(before, edited)) {
            entry->fields |= touched;
            for (int i = 0; i < water::kNumFields; i++) {
                if (touched >> i & 1) {
                    std::copy_n(water::kFields[i].at(edited), water::kFields[i].count, water::kFields[i].at(entry->values));
                }
            }
            g_dirty = true;
        }
    }
    ImGui::PopID();
    Send(key, reloaded);
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
