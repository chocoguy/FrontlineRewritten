// The Level window's Ammo crates section: see editor_crates.h.
//
// The list is the platform's (guns_file.h); a change makes the game put all of them
// down again, unused. Like the water's, it's kept until Save. A stage restart reads the
// file again.

#ifdef FRONTLINE_EDITOR

#include "editor/editor_crates.h"

#include <cmath>
#include <string>
#include <vector>

#include "editor/editor_widgets.h"
#include "guns_file.h"
#include "imgui.h"

namespace frontline::editor {

void CrateControls(const NativeEditorFrame* f, void (*fly)(const float from[3], const float at[3])) {
    static std::string s_error;
    static std::vector<NativeCrate> s_edited;  // as last sent to the game, or read by it
    static bool s_dirty;
    static float s_dragged[3];
    static int s_dragging = -1;

    ImGui::SeparatorText("Ammo crates");
    if (!s_error.empty()) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", s_error.c_str());
    }
    ImGui::PushID("crates");
    std::vector<NativeCrate> crates = guns::Crates();
    const auto same = [](const std::vector<NativeCrate>& a, const std::vector<NativeCrate>& b) {
        bool equal = a.size() == b.size();
        for (size_t i = 0; equal && i < a.size(); i++) {
            equal = a[i].yaw == b[i].yaw && a[i].at[0] == b[i].at[0] && a[i].at[1] == b[i].at[1] && a[i].at[2] == b[i].at[2];
        }
        return equal;
    };
    if (!same(crates, s_edited)) {  // (the stage was read again)
        s_edited = crates;
        s_dirty = false;
        s_dragging = -1;
    }

    bool changed = false;
    ImGui::BeginDisabled(f->aimed == 0 || crates.size() >= NATIVE_MAX_CRATES);
    if (ImGui::Button("Add one where I look")) {
        crates.push_back({{f->aimAt[0], f->aimAt[1], f->aimAt[2]}, std::round(f->aimYaw)});
        changed = true;
    }
    ImGui::EndDisabled();
    Tip("At a wall, its back goes to it. On the floor, its front faces you.");
    ImGui::SameLine();
    if (ImGui::Button(s_dirty ? "Save guns.json *###save" : "Save guns.json###save")) {
        s_error.clear();
        if (guns::SaveCrates(f->mission, f->stage, crates, s_error)) {
            s_dirty = false;
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%d here", (int)crates.size());

    for (int i = 0; i < (int)crates.size(); i++) {
        NativeCrate& c = crates[(size_t)i];
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", i + 1);
        ImGui::SameLine();
        ImGui::BeginDisabled(f->aimed == 0);
        if (ImGui::Button("Here")) {
            c = {{f->aimAt[0], f->aimAt[1], f->aimAt[2]}, std::round(f->aimYaw)};
            changed = true;
        }
        ImGui::EndDisabled();
        Tip("Moves it to where you look");
        ImGui::SameLine();
        if (ImGui::Button("Go")) {
            const float yaw = c.yaw * 0.017453292f;  // (its front is -y)
            const float from[3] = {c.at[0] + 2.5f * std::sin(yaw), c.at[1] - 2.5f * std::cos(yaw), c.at[2] + 1.6f};
            fly(from, c.at);
        }
        Tip("Flies the free camera to its front");
        ImGui::SameLine();
        if (ImGui::Button("-15")) {
            c.yaw = std::fmod(c.yaw - 15.0f, 360.0f);
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("+15")) {
            c.yaw = std::fmod(c.yaw + 15.0f, 360.0f);
            changed = true;
        }
        Tip("Turns it, in degrees");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(190);
        float at[3] = {c.at[0], c.at[1], c.at[2]};
        if (ImGui::DragFloat3("##at", s_dragging == i ? s_dragged : at, 0.02f, 0.0f, 0.0f, "%.2f")) {
            if (s_dragging != i) {
                std::copy(at, at + 3, s_dragged);
            }
            s_dragging = i;
        }
        if (ImGui::IsItemDeactivated() && s_dragging == i) {  // (it moves once it's let go)
            std::copy(s_dragged, s_dragged + 3, c.at);
            s_dragging = -1;
            changed = true;
        }
        ImGui::SameLine();
        const bool gone = ImGui::Button("Delete");
        ImGui::PopID();
        if (gone) {
            crates.erase(crates.begin() + i);
            s_dragging = -1;
            changed = true;
            break;
        }
    }
    if (changed) {
        guns::SetCrates(crates);
        s_edited = crates;
        s_dirty = true;
    }
    ImGui::PopID();
}

}  // namespace frontline::editor

#endif
