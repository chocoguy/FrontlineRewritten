// What the flat things (flat.mm) and the movies (movie.mm) share.
#pragma once

#include <cstdint>

#include "scene_shader.h"

namespace frontline::render {

// The view's projection and fog (`*fog`: its type), and `view`.
FlatUniforms FlatUniformsFor(const float view[3][4], uint32_t* fog);

// NativeFlatMaterial with a texture that isn't the game's (scene_gpu.h
// MaterialOf). `bright`: NATIVE_BRIGHT_*.
void FlatMaterialIs(SceneMaterial material, int bright);

}  // namespace frontline::render
