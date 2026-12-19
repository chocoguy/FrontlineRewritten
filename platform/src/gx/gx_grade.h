// Rewritten's color palette (ROADMAP GR7): a color grade on the finished 3D
// picture, warmer and more colorful than the original's gray. The values
// come from content/levels/grade.json (platform/src/grade.h) as each stage
// loads: a shared default, per-stage changes to it, and "original" for the
// stages that keep the original's picture (D-Day).
//
// gx_metal.mm applies it once a frame, in the EFB's pass, just before the
// frame's first 2D draw (the HUD, text, fades, the scope and the damage
// vignette stay as they were) or at the frame's copy if nothing 2D came. It
// reads the EFB's color (framebuffer fetch), so both renderers have it, and
// the high frame rate records it with the frame (gx_record.h).
#pragma once

#include <cstdint>

namespace frontline::gx {

// Applied in this order, in the game's (gamma) color space; the defaults
// change nothing.
struct Grade {
    float temperature = 0.0f;  // white balance: + warmer (red up, blue down), - cooler
    float tint = 0.0f;         // white balance: + greener, - more magenta
    float exposure = 1.0f;     // times every channel (after the white balance, which keeps brightness)
    float contrast = 1.0f;     // around a mid gray
    float saturation = 1.0f;   // 1 unchanged, 0 gray
    float vibrance = 0.0f;     // more saturation for the least colorful pixels: 0..1
    float shadows[3] = {0, 0, 0};     // added to the dark parts (split toning), about +-0.05
    float highlights[3] = {0, 0, 0};  // added to the bright parts

    bool Identity() const;
};

// The grade for the stage now: from the game thread as a stage loads, or the
// level editor's preview (any thread); null for none (the original picture).
void SetGrade(const Grade* grade);
// The grade now; false if there's none.
bool CurrentGrade(Grade* out);

// The level editor's compare switch: only the right half graded, as
// FRONTLINE_GRADE=split (any thread).
void SetGradeCompare(bool on);
bool GradeCompare();

// The grade's shader uniforms (gx_shader.cpp grade_fragment).
struct GradeUniforms {
    float gain[4];        // rgb: white balance and exposure; a: contrast
    float shape[4];       // saturation, vibrance, contrast's pivot, split (EFB pixels left of it stay as they are)
    float shadows[4];     // rgb
    float highlights[4];  // rgb
};
// `split`: FRONTLINE_GRADE=split's half of the EFB's width, else 0.
GradeUniforms MakeGradeUniforms(const Grade& grade, float split);

}  // namespace frontline::gx
