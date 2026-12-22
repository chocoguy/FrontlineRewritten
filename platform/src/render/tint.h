// Rewritten's level tints (day/night, from a level overlay's "worldTint" and
// "skyTint"): each color channel of the level's baked vertex colors, or of the
// sky box, times a factor, in their vertex shaders (scene_shader.cpp). Identity
// (no tint) unless an overlay sets one.
#pragma once

#include <atomic>
#include <cstdint>

namespace frontline::render {

// From the game thread as a stage loads (overlay.mm NativeLevelLightingFor),
// or the level editor's preview; null for no tint.
void SetLevelTints(const float* world, const float* sky);

// The tints as RGBA8, 128 = 1.0 (so up to 2x); 0 when there's none.
extern std::atomic<uint32_t> g_worldTint;
extern std::atomic<uint32_t> g_skyTint;

}  // namespace frontline::render
