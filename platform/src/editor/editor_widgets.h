// Small controls the Level window's sections share. FRONTLINE_EDITOR builds only.
#pragma once

#include "imgui.h"
#include "render/frame.h"
#include "render/hdr.h"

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

#ifdef __OBJC__
// With HDR on: the picture's left half without it.
inline void HdrCompareBox() {
    if (!render::FloatPicture()) {
        return;
    }
    bool compare = render::HdrCompare();
    if (ImGui::Checkbox("Compare: the left half without HDR", &compare)) {
        render::SetHdrCompare(compare);
    }
    Tip("What's brighter than white, against how it looks without. It changes nothing in the file.");
}
#endif

}  // namespace frontline::editor
