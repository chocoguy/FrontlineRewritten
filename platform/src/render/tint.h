// Rewritten's level tints (day/night, from a level overlay's "worldTint" and
// "skyTint"): each color channel of the level's baked vertex colors, or of the
// sky box, times a factor, in their vertex shaders (scene_shader.cpp). Identity
// (no tint) unless an overlay sets one.
#pragma once

#include <atomic>
#include <cstdint>

namespace frontline::render {

// From the game thread as a stage loads (overlay.mm NativeLevelLightingFor),
// or the level editor's preview; null for no tint. `lift` (0 to 1): how far the
// world's colors are evened out first (scene_shader.cpp Tinted).
void SetLevelTints(const float* world, const float* sky, float lift);

// The tints as RGBA8, 128 = 1.0 (so up to 2x), and 255 less the lift; 0 when
// there's none. The sky's is for the disc's box: a sky the GPU drew has its own
// colors (sky.h SkyTint).
extern std::atomic<uint32_t> g_worldTint;
extern std::atomic<uint32_t> g_skyTint;

}  // namespace frontline::render
