// Level tints: see tint.h.

#include "tint.h"


namespace frontline::render {

std::atomic<uint32_t> g_worldTint{0};
std::atomic<uint32_t> g_skyTint{0};

namespace {

uint32_t Pack(const float* f) {
    if (f == nullptr) {
        return 0;
    }
    uint32_t packed = 0xFF000000u;
    bool identity = true;
    for (int c = 0; c < 3; c++) {
        float v = f[c] * 128.0f + 0.5f;
        uint32_t b = v <= 0.0f ? 0u : v >= 255.0f ? 255u : (uint32_t)v;
        identity = identity && b == 128;
        packed |= b << (c * 8);
    }
    return identity ? 0 : packed;
}

}  // namespace

void SetLevelTints(const float* world, const float* sky) {
    g_worldTint = Pack(world);
    g_skyTint = Pack(sky);
}

}  // namespace frontline::render
