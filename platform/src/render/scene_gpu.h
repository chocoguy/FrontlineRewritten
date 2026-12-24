// What the scene renderer's passes share on the GPU: the shaders, the
// pipelines made of them, and the textures a material table names by GPU id.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>

#include "frame.h"
#include "frontline/scene.h"
#include "scene_shader.h"

namespace frontline::render {

// Starts compiling the shaders, in the background, as the device is made.
void CompileScene(id<MTLDevice> device, id<MTLCommandQueue> queue);


// What a pipeline is made for, besides the picture's samples.
struct PipelineKey {
    Blend blend = Blend::kAlpha;
    uint32_t fog = 0;  // NATIVE_FOG_*
    Target target = Target::kPicture;  // (then what OpenPicture gave: OpenTarget)
    bool lit = false, bicubic = false, corrected = false, skinned = false;
};
// `fragment`: nil for none (only depth).
id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment);

// The material for a texture (null: untextured). `*bicubic`: how it's
// magnified.
SceneMaterial MaterialFor(const NativeTexture* texture, bool* bicubic);
// The same for a texture that isn't the game's.
SceneMaterial MaterialOf(id<MTLTexture> texture, id<MTLSamplerState> sampler);

// Rebooting: the textures are let go.
void ResetSceneGpu();

}  // namespace frontline::render
#endif
