// The Level window's Sky section: see editor_sky.h.
//
// Like the color grade's, its file isn't the stage's overlay, and edits are kept
// here until Save, over stage restarts too. A change is drawn small and quickly
// while the mouse holds it, and in full once it's let go.

#ifdef FRONTLINE_EDITOR

#include "editor/editor_sky.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "grade.h"
#include "imgui.h"
#include "render/sky.h"
#include "sky_file.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::editor {
namespace {

using sky::Entry;

sky::File g_file;
bool g_loaded, g_dirty;
std::string g_error;
std::map<std::string, Entry> g_setAside;  // entries turned to "original", in case they're turned back

// What the game was last sent, or drew by itself.
struct {
    bool valid, drawn, draft;
    std::string key;
    render::Sky sky;
    uint32_t set;  // render::SkiesSet then
} g_sent;

void Load() {
    g_error.clear();
    if (!sky::Read(g_file, g_error)) {
        g_file = sky::File();
    }
    g_loaded = true;
    g_dirty = false;
    g_setAside.clear();
}

// Has the game draw the stage's sky if it isn't what it has.
void Send(const NativeEditorFrame* f, bool reloaded) {
    render::Sky sky;
    const bool drawn = sky::Resolve(g_file, f->mission, f->stage, &sky);
    const std::string key = grade::StageKey(f->mission, f->stage);
    const uint32_t set = render::SkiesSet();
    const bool held = ImGui::IsAnyItemActive();
    if (!reloaded && (!g_sent.valid || set != g_sent.set || key != g_sent.key) && !g_dirty) {
        g_sent = {true, drawn, false, key, sky, set};  // the game drew it from the file
        return;
    }
    const bool same = g_sent.valid && set == g_sent.set && key == g_sent.key && drawn == g_sent.drawn &&
                      std::memcmp(&sky, &g_sent.sky, sizeof(sky)) == 0;
    if (!reloaded && same && (!g_sent.draft || held)) {
        return;
    }
    render::PreviewSky(drawn ? &sky : nullptr, key.c_str(), held);
    g_sent = {true, drawn, held, key, sky, set};
}

unsigned Bit(const char* name) {
    for (int i = 0; i < sky::kNumFields; i++) {
        if (std::strcmp(sky::kFields[i].name, name) == 0) {
            return 1u << i;
        }
    }
    std::abort();  // (a name that isn't in sky_file.mm's table)
}

void Tip(const char* text) {
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", text);
    }
}

bool Slider(const char* label, float* v, float lo, float hi, const char* tip, const char* format = "%.2f",
            ImGuiSliderFlags flags = 0) {
    const bool changed = ImGui::SliderFloat(label, v, lo, hi, format, flags);
    Tip(tip);
    return changed;
}

// The way to the sun as a compass bearing and a height.
bool Direction(float v[3]) {
    constexpr float kDegrees = 180.0f / 3.14159265f;
    const float length = std::max(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 1e-6f);
    float bearing = std::atan2(v[0], v[1]) * kDegrees, height = std::asin(std::clamp(v[2] / length, -1.0f, 1.0f)) * kDegrees;
    bearing += bearing < 0.0f ? 360.0f : 0.0f;
    bool changed = Slider("Bearing", &bearing, 0.0f, 360.0f, "The way to the sun or moon, in the level's axes", "%.0f deg");
    changed |= Slider("Height", &height, 1.0f, 89.0f, "Above the horizon", "%.0f deg");
    if (changed) {
        const float b = bearing / kDegrees, h = std::clamp(height, 1.0f, 89.0f) / kDegrees;
        const float to[3] = {std::sin(b) * std::cos(h), std::cos(b) * std::cos(h), std::sin(h)};
        for (int c = 0; c < 3; c++) {
            v[c] = std::round(to[c] * 1000.0f) / 1000.0f;
        }
    }
    return changed;
}

// Light: a hue to pick, and how much of it there is, over a range of thousands.
bool Light(const char* label, float v[3], const char* tip) {
    ImGui::PushID(label);
    float strength = std::max({v[0], v[1], v[2], 1e-4f}), hue[3];
    for (int c = 0; c < 3; c++) {
        hue[c] = std::pow(std::max(v[c], 0.0f) / strength, 1.0f / 2.2f);
    }
    bool changed = ImGui::ColorEdit3("##hue", hue, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_Float);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x);
    changed |= ImGui::SliderFloat("##strength", &strength, 0.001f, 30.0f, "%.4f", ImGuiSliderFlags_Logarithmic);
    Tip(tip);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::TextUnformatted(label);
    if (changed) {
        const float most = std::max({hue[0], hue[1], hue[2], 0.01f});
        for (int c = 0; c < 3; c++) {
            const float to = std::pow(hue[c] / most, 2.2f) * strength;
            const float step = std::pow(10.0f, std::floor(std::log10(strength)) - 2.0f);  // three digits
            v[c] = std::round(to / step) * step;
        }
    }
    ImGui::PopID();
    return changed;
}

// Every field, in groups; which were changed.
unsigned Fields(render::Sky& s) {
    unsigned touched = 0;
    auto note = [&](const char* name, bool changed) { touched |= changed ? Bit(name) : 0; };
    if (ImGui::TreeNodeEx("Sun or moon", ImGuiTreeNodeFlags_DefaultOpen)) {
        note("sun", Direction(s.sun));
        note("sunColor", Light("Its light", s.sunColor, "On the clouds and the air. A moon's is about 0.5 to 1"));
        note("glow", Slider("Glow", &s.glow, 0.0f, 2.0f, "Of the air around it"));
        note("disk", Slider("Disk", &s.disk, 0.0f, 3.0f, "Its radius (the real ones are 0.27); 0 hides it", "%.2f deg"));
        note("moon", Slider("Moon", &s.moon, 0.0f, 20.0f, "0 a sun's disk; over 0 a moon's, this bright", "%.1f"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Clouds", ImGuiTreeNodeFlags_DefaultOpen)) {
        note("cover", Slider("Cover", &s.cover, 0.0f, 1.0f, "0 clear, 1 overcast"));
        note("density", Slider("Density", &s.density, 2.0f, 80.0f, "10 a thin sheet the light gets through, 50 solid heaps", "%.0f"));
        note("wear", Slider("Ragged", &s.wear, 0.0f, 2.0f, "How torn their edges are"));
        note("scale", Slider("Size", &s.scale, 1.0f, 12.0f, "", "%.1f"));
        note("base", Slider("Base", &s.base, 0.3f, 4.0f, "The height of their undersides", "%.1f km"));
        note("top", Slider("Top", &s.top, 0.5f, 8.0f, "", "%.1f km"));
        note("seed", Slider("Which", &s.seed, 0.0f, 1.0f, "Other clouds of the same kind", "%.3f"));
        note("highCloud", Slider("High cloud", &s.highCloud, 0.0f, 1.5f, "Thin streaks above them"));
        note("haze", Slider("Haze", &s.haze, 5.0f, 80.0f, "How far off they fade into the horizon's color", "%.0f km"));
        note("ambientTop", Light("Sky's light", s.ambientTop, "On them, from above"));
        note("ambientBottom", Light("Ground's light", s.ambientBottom, "On them, from below: how dark undersides get"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Behind them", ImGuiTreeNodeFlags_DefaultOpen)) {
        note("zenith", Light("Overhead", s.zenith, "The air's color straight up"));
        note("horizon", Light("Horizon", s.horizon, "The air's color low down"));
        note("stars", Slider("Stars", &s.stars, 0.0f, 3.0f, ""));
        note("exposure", Slider("Brightness", &s.exposure, 0.2f, 3.0f, "Of the whole sky"));
        bool blend = ImGui::DragFloatRange2("Horizon blend", &s.blend[0], &s.blend[1], 0.05f, -5.0f, 30.0f, "%.1f deg", "%.1f deg");
        Tip("Below the first height is the disc's horizon; from the second up, this sky");
        note("blend", blend);
        ImGui::TreePop();
    }
    return touched;
}

}  // namespace

void SkyControls(const NativeEditorFrame* f) {
    if (!g_loaded) {
        Load();
    }
    ImGui::SeparatorText("Sky");
    if (!g_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", g_error.c_str());
    }
    if (!RealisticSky()) {
        ImGui::TextDisabled("The Sky setting is on Original: the disc's sky, whatever is set here.");
        return;
    }
    const std::string key = grade::StageKey(f->mission, f->stage);
    std::string from;
    Entry* entry = sky::EntryFor(g_file, key, &from);
    ImGui::Text("Stage %s: %s%s", key.c_str(), entry == nullptr ? "the disc's" : from == key ? "its own" : "the same as ",
                entry == nullptr || from == key ? "" : from.c_str());

    if (ImGui::Button(g_dirty ? "Save sky.json *" : "Save sky.json")) {
        g_error.clear();
        if (sky::Write(g_file, g_error)) {
            g_dirty = false;
        }
    }
    ImGui::SameLine();
    bool reloaded = false;
    if (ImGui::Button("Reload##sky")) {
        Load();
        reloaded = true;
        entry = sky::EntryFor(g_file, key, &from);
    }
    Tip("Forgets what isn't saved");

    bool original = entry == nullptr;
    if (ImGui::Checkbox("The disc's sky", &original)) {
        const auto own = g_file.stages.find(key);
        if (original) {
            if (own != g_file.stages.end()) {
                g_setAside[key] = own->second;
            }
            g_file.stages[key] = Entry{.same = "original"};
        } else if (const auto aside = g_setAside.find(key); aside != g_setAside.end()) {
            g_file.stages[key] = aside->second;
        } else {
            g_file.stages[key] = Entry{};  // the default's, to start from
        }
        g_dirty = true;
        entry = sky::EntryFor(g_file, key, &from);
    }
    ImGui::SameLine();
    bool hidden = render::SkyHidden();
    if (ImGui::Checkbox("Compare: show the disc's", &hidden)) {
        render::SetSkyHidden(hidden);
    }
    Tip("Shows the disc's sky till it's unticked. It changes nothing in the file.");
    if (ImGui::BeginCombo("Start from", "another stage's sky")) {
        for (const auto& [name, other] : g_file.stages) {
            if (other.same.empty() && name != key && ImGui::Selectable(name.c_str())) {
                Entry copy = other;
                g_file.stages[key] = copy;
                g_dirty = true;
                entry = sky::EntryFor(g_file, key, &from);
                break;
            }
        }
        ImGui::EndCombo();
    }
    Tip("Copies it here, as this stage's own");

    if (entry != nullptr) {
        if (from != key) {
            ImGui::TextDisabled("Changes here change %s's too.", from.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Make it this stage's own")) {
                const Entry copy = *entry;
                g_file.stages[key] = copy;
                g_dirty = true;
                entry = sky::EntryFor(g_file, key, &from);
            }
        }
        render::Sky edited = sky::SkyOf(g_file, *entry);
        if (const unsigned touched = Fields(edited)) {
            entry->fields |= touched;
            for (int i = 0; i < sky::kNumFields; i++) {
                if (touched >> i & 1) {
                    std::copy_n(sky::kFields[i].at(edited), sky::kFields[i].count, sky::kFields[i].at(entry->values));
                }
            }
            g_dirty = true;
        }
    }

    Send(f, reloaded);
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
