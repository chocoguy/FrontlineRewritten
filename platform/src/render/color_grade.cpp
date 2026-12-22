// Rewritten's color grade: see color_grade.h.

#include "color_grade.h"

#include <os/lock.h>

#include <atomic>

namespace frontline::render {

namespace {

os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
Grade g_grade;
bool g_on;
std::atomic<bool> g_compare;

constexpr float kLuma[3] = {0.2126f, 0.7152f, 0.0722f};  // Rec. 709, as the shader's
constexpr float kPivot = 0.30f;  // contrast's pivot: a dark mid gray (gamma space), as the game is dark

}  // namespace

bool Grade::Identity() const {
    for (int c = 0; c < 3; c++) {
        if (shadows[c] != 0.0f || highlights[c] != 0.0f) {
            return false;
        }
    }
    return temperature == 0.0f && tint == 0.0f && exposure == 1.0f && contrast == 1.0f && saturation == 1.0f &&
           vibrance == 0.0f;
}

void SetGrade(const Grade* grade) {
    os_unfair_lock_lock(&g_lock);
    g_on = grade != nullptr && !grade->Identity();
    g_grade = g_on ? *grade : Grade();
    os_unfair_lock_unlock(&g_lock);
}

bool CurrentGrade(Grade* out) {
    os_unfair_lock_lock(&g_lock);
    const bool on = g_on;
    *out = g_grade;
    os_unfair_lock_unlock(&g_lock);
    return on;
}

void SetGradeCompare(bool on) { g_compare.store(on, std::memory_order_relaxed); }

bool GradeCompare() { return g_compare.load(std::memory_order_relaxed); }

GradeUniforms MakeGradeUniforms(const Grade& g, float split) {
    GradeUniforms u = {};
    // White balance as channel gains, scaled so a gray keeps its brightness;
    // then the exposure.
    float wb[3] = {1.0f + g.temperature, 1.0f + g.tint, 1.0f - g.temperature};
    float luma = 0.0f;
    for (int c = 0; c < 3; c++) {
        wb[c] = wb[c] < 0.0f ? 0.0f : wb[c];
        luma += wb[c] * kLuma[c];
    }
    const float scale = luma > 0.0f ? g.exposure / luma : g.exposure;
    for (int c = 0; c < 3; c++) {
        u.gain[c] = wb[c] * scale;
        u.shadows[c] = g.shadows[c];
        u.highlights[c] = g.highlights[c];
    }
    u.gain[3] = g.contrast;
    u.shape[0] = g.saturation;
    u.shape[1] = g.vibrance;
    u.shape[2] = kPivot;
    u.shape[3] = split;
    return u;
}

}  // namespace frontline::render
