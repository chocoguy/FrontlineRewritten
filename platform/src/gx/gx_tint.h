// Rewritten's level tints (day/night, from a level overlay's "worldTint" and
// "skyTint"): each color channel of the level's baked vertex colors, or of the
// sky box, times a factor. Both renderers apply them: the GX path as it
// lights a vertex (gx_vertex.cpp), the Modern renderer in its vertex shaders
// (mesh_shader.cpp). Identity (no tint) unless an overlay sets one.
#pragma once

#include <atomic>
#include <cstdint>

namespace frontline::gx {

// From the game thread as a stage loads (overlay.mm NativeLevelLightingFor),
// or the level editor's preview; null for no tint.
void SetLevelTints(const float* world, const float* sky);

// The tints as RGBA8, 128 = 1.0 (so up to 2x); 0 when there's none.
extern std::atomic<uint32_t> g_worldTint;
extern std::atomic<uint32_t> g_skyTint;

// Whether the sky box is drawing (NativeDrawClass, gx_metal.mm).
extern bool g_skyDrawing;

// The tint for what's drawing now (the world bin's, the sky's, or 0), packed.
uint32_t CurrentTint();

// A factor of a packed tint: channel 0-2.
inline float TintFactor(uint32_t tint, int channel) {
    return (float)((tint >> (channel * 8)) & 0xFF) / 128.0f;
}

}  // namespace frontline::gx
