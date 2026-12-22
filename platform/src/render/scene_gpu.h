// What the scene renderer's passes share on the GPU: the shaders, the
// pipelines made of them, and the textures a material table names by GPU id.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>

#include "scene_shader.h"

namespace frontline::render {

// Whether the scene can draw: its shaders are compiled, in the background,
// and the old path draws until they are.
bool SceneReady();

// What a pipeline is made for, besides the EFB's samples. `coverage` follows
// from the blend state.
struct PipelineKey {
    uint32_t blend = 0;  // gx::EfbBlendKey
    uint32_t fog = 0;    // GXSetFog's type
    bool blended = false, lit = false, bicubic = false, corrected = false, skinned = false;
};
id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment);

// The material for a GXTexObj with its GXTlutObj (null: no palette), or with
// a null `texObj` for the texture GX has at its first map. False (and an
// untextured material) if there's none. `*bicubic`: how it's magnified.
bool SceneTexture(const void* texObj, const void* tlutObj, SceneMaterial* material, bool* bicubic);

// Rebooting: the textures are let go.
void ResetSceneGpu();

}  // namespace frontline::render
#endif
