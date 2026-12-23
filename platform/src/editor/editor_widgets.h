// Small controls the Level window's sections share. FRONTLINE_EDITOR builds only.
#pragma once

#include "imgui.h"

namespace frontline::editor {

inline void Tip(const char* text) {
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", text);
    }
}

inline bool Slider(const char* label, float* v, float lo, float hi, const char* tip, const char* format = "%.2f",
                   ImGuiSliderFlags flags = 0) {
    const bool changed = ImGui::SliderFloat(label, v, lo, hi, format, flags);
    Tip(tip);
    return changed;
}

}  // namespace frontline::editor
