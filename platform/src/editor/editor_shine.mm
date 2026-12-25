// The Level window's Reflections section: see editor_shine.h.
//
// Like the effects' (editor_effects.mm), its file isn't the stage's overlay, and edits
// are kept here until Save. A change shows in the next frame, with the game frozen too.
//
// FRONTLINE_EDITOR_SHINE=<key>, or <x>,<y> in the picture (0 to 1): with that surface
// chosen from the start, for display dumps.

#ifdef FRONTLINE_EDITOR

#include "editor/editor_shine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "editor/editor_widgets.h"
#include "imgui.h"
#include "render/shine.h"
#include "shine_file.h"

// The game's headers define BOOL as int; Objective-C's is bool.
#define BOOL FRONTLINE_GAME_BOOL
#include "frontline/platform.h"
#undef BOOL

namespace frontline::editor {
namespace {

using render::Surface;
using shine::Area;
using shine::Look;
using shine::Texture;

constexpr uint32_t kJustNow = 60;  // frames: one drawn since is on the screen

shine::File g_file;
bool g_loaded, g_dirty, g_changed;  // (changed: since the game was sent it)
std::string g_error;
std::map<uint64_t, Texture> g_setAside;  // those that were turned off, in case they're turned back on
Surface g_chosen;                        // (key 0: none)
float g_at[2];                           // where in it was clicked
bool g_picked, g_picking, g_always;
bool g_drawing;  // an area is, on its picture, from
float g_from[2];
char g_filter[64];

// What each number is, for people.
struct Words {
    const char *label, *tip;
};
constexpr Words kWords[shine::kNumFields] = {
    {"Strength", "How much of the light it mirrors, seen straight on"},
    {"At the edge", "The same at a glancing angle, where everything mirrors more"},
    {"Blur", "0 is a mirror, 1 a mere sheen"},
    {"Covers", "How much of its own color goes for what it mirrors: all for glass; none for metal, whose picture has "
               "its shine painted in"},
    {"Dark parts too", "How much what's painted dark mirrors, like the gaps in a gun"},
};

void Load() {
    g_error.clear();
    if (!shine::Read(g_file, g_error)) {
        g_file = shine::File();
    }
    g_loaded = true;
    g_dirty = false;
    g_setAside.clear();
}

void Changed() { g_dirty = g_changed = true; }

float Rounded(float v) { return std::round(v * 1000.0f) / 1000.0f; }

int CountOf(const std::string& kind) {
    return (int)std::count_if(g_file.textures.begin(), g_file.textures.end(),
                              [&](const auto& t) { return t.second.kind == kind; });
}

// Has a surface shine as `kind`: again as it did, or as a new one, which goes after the
// others of its kind in the file.
void Add(uint64_t key, const std::string& kind) {
    Texture t;
    if (const auto aside = g_setAside.find(key); aside != g_setAside.end()) {
        t = aside->second;
    } else {
        for (const auto& [other, o] : g_file.textures) {
            t.order = o.kind == kind ? std::max(t.order, o.order + 1) : t.order;
        }
        t.order = CountOf(kind) != 0 ? t.order : (int)g_file.textures.size();
        for (auto& [other, o] : g_file.textures) {
            o.order += o.order >= t.order ? 1 : 0;
        }
    }
    t.kind = kind;
    Resolve(g_file, t);
    g_file.textures[key] = t;
}

void Choose(const Surface& surface, const float* at) {
    g_chosen = surface;
    g_picked = at != nullptr;
    for (int i = 0; i < 2 && at != nullptr; i++) {
        g_at[i] = at[i] - std::floor(at[i]);
    }
    g_drawing = false;
}

std::string NameOf(uint64_t key) {
    const auto at = g_file.textures.find(key);
    if (at != g_file.textures.end() && !at->second.what.empty()) {
        return at->second.what;
    }
    char text[24];
    std::snprintf(text, sizeof(text), "%016llx", key);
    return text;
}

const char* KindOf(uint64_t key) {
    const auto at = g_file.textures.find(key);
    return at != g_file.textures.end() ? at->second.kind.c_str() : "doesn't shine";
}

// Picking in the picture: what the pointer is at, named, and a click chooses it.
void Pick(const PictureRect& pic) {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        g_picking = false;
    }
    const float x = (io.MousePos.x - pic.x) / std::max(pic.w, 1.0f), y = (io.MousePos.y - pic.y) / std::max(pic.h, 1.0f);
    if (!g_picking || io.WantCaptureMouse || !pic.valid || x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f) {
        return;
    }
    render::PointAt(x, y);
    Surface at;
    float st[2];
    if (!render::PointedAt(&at, st)) {
        ImGui::SetTooltip("Nothing there (Esc stops)");
        return;
    }
    ImGui::SetTooltip("%s\n%s\nClick to choose it (Esc stops)", NameOf(at.key).c_str(), KindOf(at.key));
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        Choose(at, st);
    }
}

// The surfaces: the gun's, those on the screen, and the rest of the file.
void List() {
    const std::vector<Surface> drawn = render::SurfacesDrawn();
    std::map<uint64_t, const Surface*> known;
    for (const Surface& s : drawn) {
        known[s.key] = &s;
    }
    std::vector<uint64_t> hand, now, rest;
    const auto wanted = [&](uint64_t key) {
        return g_filter[0] == 0 || strcasestr((NameOf(key) + " " + KindOf(key)).c_str(), g_filter) != nullptr;
    };
    for (const Surface& s : drawn) {
        if (s.ago < kJustNow && wanted(s.key) && (s.inHand || g_file.textures.contains(s.key))) {
            (s.inHand ? hand : now).push_back(s.key);
        }
    }
    for (const auto& [key, t] : g_file.textures) {
        const auto at = known.find(key);
        if (wanted(key) && (at == known.end() || at->second->ago >= kJustNow)) {
            rest.push_back(key);
        }
    }
    const auto place = [](uint64_t key) {
        const auto at = g_file.textures.find(key);
        return std::pair{at != g_file.textures.end() ? at->second.order : INT_MAX, key};
    };
    ImGui::SetNextItemWidth(-60.0f);
    ImGui::InputTextWithHint("Find", "part of a name or kind", g_filter, sizeof(g_filter));
    if (ImGui::BeginChild("surfaces", ImVec2(0, 170), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY)) {
        const auto rows = [&](const char* title, std::vector<uint64_t>& keys) {
            if (keys.empty()) {
                return;
            }
            std::sort(keys.begin(), keys.end(), [&](uint64_t a, uint64_t b) { return place(a) < place(b); });
            ImGui::TextDisabled("%s", title);
            for (const uint64_t key : keys) {
                ImGui::PushID((int)(key ^ key >> 32));
                if (ImGui::Selectable("##row", key == g_chosen.key)) {
                    const auto at = known.find(key);
                    Choose(at != known.end() ? *at->second : Surface{.key = key}, nullptr);
                }
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::TextUnformatted(NameOf(key).c_str());
                ImGui::SameLine(250.0f);
                ImGui::TextDisabled("%s", KindOf(key));
                ImGui::PopID();
            }
        };
        rows("In hand", hand);
        rows("On the screen", now);
        rows("Not on the screen", rest);
    }
    ImGui::EndChild();
}

// The chosen one's picture, with where it shines. A drag on it adds a place; a right click
// takes one away.
void Picture(Texture* t) {
    if (g_chosen.picture == nil) {
        ImGui::TextDisabled("Its picture shows once it has been on the screen.");
        return;
    }
    const float scale = 300.0f / (float)std::max(g_chosen.width, g_chosen.height);
    const ImVec2 size((float)g_chosen.width * scale, (float)g_chosen.height * scale), from = ImGui::GetCursorScreenPos();
    ImGui::ImageWithBg((ImTextureID)(uintptr_t)(__bridge void*)g_chosen.picture, size, ImVec2(0, 0), ImVec2(1, 1),
                       ImVec4(0, 0, 0, 1));
    ImGui::SetCursorScreenPos(from);
    ImGui::InvisibleButton("picture", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const auto box = [&](const Area& a, ImU32 color) {
        draw->AddRect(ImVec2(from.x + a.x0 * size.x, from.y + a.y0 * size.y),
                      ImVec2(from.x + a.x1 * size.x, from.y + a.y1 * size.y), color, 0.0f, 0, 2.0f);
    };
    if (g_picked) {
        const ImVec2 at(from.x + g_at[0] * size.x, from.y + g_at[1] * size.y);
        draw->AddCircle(at, 5.0f, IM_COL32(0, 0, 0, 255), 0, 3.0f);
        draw->AddCircle(at, 5.0f, IM_COL32(255, 80, 80, 255), 0, 1.5f);
    }
    if (t == nullptr) {
        return;
    }
    constexpr ImU32 kThere = IM_COL32(255, 220, 60, 255), kAlways = IM_COL32(80, 230, 255, 255);
    for (const Area& a : t->areas) {
        box(a, kThere);
    }
    for (const Area& a : t->always) {
        box(a, kAlways);
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // (To the texel, which is what there is of it.)
    const auto texel = [](float v, float start, float length, uint32_t count) {
        return std::round(std::clamp((v - start) / length, 0.0f, 1.0f) * (float)count) / (float)count;
    };
    const float x = texel(mouse.x, from.x, size.x, g_chosen.width), y = texel(mouse.y, from.y, size.y, g_chosen.height);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        g_drawing = true;
        g_from[0] = x, g_from[1] = y;
    }
    if (g_drawing) {
        const Area a = {Rounded(std::min(x, g_from[0])), Rounded(std::min(y, g_from[1])),
                        Rounded(std::max(x, g_from[0])), Rounded(std::max(y, g_from[1]))};
        box(a, g_always ? kAlways : kThere);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            g_drawing = false;
            if (a.x0 < a.x1 && a.y0 < a.y1) {
                (g_always ? t->always : t->areas).push_back(a);
                Changed();
            }
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        for (std::vector<Area>* list : {&t->always, &t->areas}) {
            const auto at = std::find_if(list->begin(), list->end(), [&](const Area& a) {
                return x >= a.x0 && x <= a.x1 && y >= a.y0 && y <= a.y1;
            });
            if (at != list->end()) {
                list->erase(at);
                Changed();
                break;
            }
        }
    }
    ImGui::TextDisabled("%s", t->areas.empty() ? "All of it shines. Drag over it to mark only a part."
                                               : "Drag to mark more. A right click takes a mark away.");
}

// One number of a look. Whether it was changed.
bool Number(Look& look, int field) {
    float& v = look.*shine::kFields[field].at;
    if (!Slider(kWords[field].label, &v, 0.0f, 1.0f, kWords[field].tip, "%.3f")) {
        return false;
    }
    v = std::clamp(Rounded(v), 0.0f, 1.0f);
    return true;
}

void KindFields(const std::string& kind) {
    const auto look = g_file.kinds.find(kind);
    if (look == g_file.kinds.end()) {
        return;
    }
    bool changed = false;
    for (int i = 0; i < shine::kNumFields; i++) {
        changed |= Number(look->second, i);
    }
    if (changed) {
        for (auto& [key, t] : g_file.textures) {
            Resolve(g_file, t);
        }
        Changed();
    }
}

void OwnFields(Texture& t) {
    for (int i = 0; i < shine::kNumFields; i++) {
        ImGui::PushID(i);
        const bool own = (t.own >> i & 1) != 0;
        if (!own) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        }
        ImGui::SetNextItemWidth(200.0f);  // (room for the button)
        if (Number(t.look, i)) {
            t.own |= 1u << i;
            Changed();
        }
        if (!own) {
            ImGui::PopStyleColor();
        } else {
            ImGui::SameLine();
            if (ImGui::SmallButton("as its kind")) {
                t.own &= ~(1u << i);
                Resolve(g_file, t);
                Changed();
            }
        }
        ImGui::PopID();
    }
}

// The chosen one's. Whether it's to be shown as a plain mirror, to find it.
bool Chosen() {
    auto at = g_file.textures.find(g_chosen.key);
    const bool shines = at != g_file.textures.end();
    if (shines) {
        char what[96];
        std::snprintf(what, sizeof(what), "%s", at->second.what.c_str());
        if (ImGui::InputTextWithHint("Name", "what it is", what, sizeof(what))) {
            at->second.what = what;
            g_dirty = true;
        }
    }
    if (ImGui::BeginCombo("Kind", KindOf(g_chosen.key))) {
        if (ImGui::Selectable("doesn't shine", !shines) && shines) {
            g_setAside[g_chosen.key] = at->second;
            g_file.textures.erase(at);
            Changed();
        }
        for (const std::string& kind : g_file.kindOrder) {
            const auto now = g_file.textures.find(g_chosen.key);
            const bool is = now != g_file.textures.end() && now->second.kind == kind;
            if (ImGui::Selectable(kind.c_str(), is) && !is) {
                if (now != g_file.textures.end()) {
                    now->second.kind = kind;
                    Resolve(g_file, now->second);
                } else {
                    Add(g_chosen.key, kind);
                }
                Changed();
            }
        }
        ImGui::EndCombo();
    }
    at = g_file.textures.find(g_chosen.key);
    Texture* t = at != g_file.textures.end() ? &at->second : nullptr;
    ImGui::BeginDisabled(t == nullptr);
    ImGui::Button("Hold to find it");
    const bool find = ImGui::IsItemActive();
    ImGui::EndDisabled();
    Tip("Makes it a plain mirror while it's held, wherever it is in the picture");
    if (g_chosen.width != 0) {
        ImGui::SameLine();
        ImGui::TextDisabled("%u x %u, %016llx", g_chosen.width, g_chosen.height, g_chosen.key);
    }
    Picture(t);
    if (t == nullptr) {
        return false;
    }
    if (ImGui::Checkbox("Only what's gray", &t->gray)) {
        Changed();
    }
    Tip("Its steel, not the wood it's set in");
    ImGui::SameLine();
    ImGui::Checkbox("Draw places for any color", &g_always);
    Tip("What's dragged on the picture then shines whatever its color is, over the rest: a lens on a gun");
    const int others = CountOf(t->kind) - 1;
    char title[128];
    std::snprintf(title, sizeof(title), "All that's %s (%d more)###kind", t->kind.c_str(), others);
    if (ImGui::TreeNodeEx(title, ImGuiTreeNodeFlags_DefaultOpen)) {
        KindFields(std::string(t->kind));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Only this one", t->own != 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
        OwnFields(*t);
        ImGui::TreePop();
    }
    return find && t != nullptr;
}

// FRONTLINE_EDITOR_SHINE, for the first frames.
void ChooseAsked() {
    static const char* const asked = std::getenv("FRONTLINE_EDITOR_SHINE");
    static int frames = asked != nullptr ? 600 : 0;
    if (frames == 0) {
        return;
    }
    frames--;
    ImGui::SetScrollHereY(0.0f);
    float at[2], st[2];
    Surface s;
    if (std::sscanf(asked, "%f,%f", &at[0], &at[1]) == 2) {
        render::PointAt(at[0], at[1]);
        if (render::PointedAt(&s, st) && s.key != g_chosen.key) {
            Choose(s, st);
            std::fprintf(stderr, "frontline: editor: the surface at %s is %016llx, at %.3f %.3f of it: %s, %s\n", asked, s.key,
                         (double)g_at[0], (double)g_at[1], NameOf(s.key).c_str(), KindOf(s.key));
        }
        return;
    }
    const uint64_t key = std::strtoull(asked, nullptr, 16);
    for (const Surface& drawn : render::SurfacesDrawn()) {
        s = drawn.key == key ? drawn : s;
    }
    if (g_chosen.picture == nil) {
        s.key = key;
        Choose(s, nullptr);
    }
}

}  // namespace

bool PickingShine() { return g_picking; }

void ShineControls(const NativeEditorFrame*, const PictureRect& picture) {
    if (!g_loaded) {
        Load();
    }
    ImGui::SeparatorText("Reflections");
    if (!g_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", g_error.c_str());
    }
    if (!RayTracing()) {
        g_picking = false;
        ImGui::TextDisabled("Ray tracing is off: glass and metal mirror nothing, whatever is set here.");
        return;
    }
    render::WatchSurfaces(true);
    ImGui::PushID("shine");  // (other sections have some of the same names)
    ChooseAsked();
    if (ImGui::Button(g_dirty ? "Save shine.json *###save" : "Save shine.json###save")) {
        g_error.clear();
        if (shine::Write(g_file, g_error)) {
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
    bool hidden = render::ShineHidden();
    if (ImGui::Checkbox("Compare: nothing shines", &hidden)) {
        render::SetShineHidden(hidden);
    }
    Tip("Shows glass and metal as they are without till it's unticked. It changes nothing in the file.");
    ImGui::Checkbox("Pick in the picture", &g_picking);
    Tip("Click a surface to choose it, whether it shines yet or not. The gun in hand is in the list instead.");
    Pick(picture);

    List();
    static bool s_finding;
    const bool find = g_chosen.key != 0 && Chosen();
    ImGui::PopID();
    if (g_changed || find != s_finding) {
        shine::File shown = g_file;
        if (const auto at = shown.textures.find(g_chosen.key); find && at != shown.textures.end()) {
            at->second.look = {.share = 1.0f, .rim = 1.0f, .blur = 0.0f, .cover = 1.0f, .dark = at->second.look.dark};
        }
        shine::Preview(shown);
        g_changed = false;
        s_finding = find;
    }
}

}  // namespace frontline::editor

#endif  // FRONTLINE_EDITOR
