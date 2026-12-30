// Level tints: see tint.h.

#include "tint.h"


namespace frontline::render {

std::atomic<uint32_t> g_worldTint{0};
std::atomic<uint32_t> g_skyTint{0};

namespace {

uint32_t Pack(const float* f, float lift) {
    static const float kNone[3] = {1.0f, 1.0f, 1.0f};
    f = f != nullptr ? f : kNone;
    const uint32_t even = lift <= 0.0f ? 0u : lift >= 1.0f ? 255u : (uint32_t)(lift * 255.0f + 0.5f);
    uint32_t packed = (255u - even) << 24;
    bool identity = even == 0;
    for (int c = 0; c < 3; c++) {
        float v = f[c] * 128.0f + 0.5f;
        uint32_t b = v <= 0.0f ? 0u : v >= 255.0f ? 255u : (uint32_t)v;
        identity = identity && b == 128;
        packed |= b << (c * 8);
    }
    return identity ? 0 : packed;
}

}  // namespace

void SetLevelTints(const float* world, const float* sky, float lift) {
    g_worldTint = Pack(world, lift);
    g_skyTint = Pack(sky, 0.0f);
}

}  // namespace frontline::render
