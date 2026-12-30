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
    bool shine = false;  // it mirrors: MirroredInShine's go in kSurfaceMirrored
    bool around = false;  // it does by what's around it: MirroredAround's in kSurfaceAround
    bool rays = false;  // the rays say which lights reach it: LightPlaces() goes in kSurfaceSeen
};
// `fragment`: nil for none (only depth).
id<MTLRenderPipelineState> ScenePipeline(const PipelineKey& key, NSString* vertex, NSString* fragment);

// A compute kernel of the scene's library.
id<MTLComputePipelineState> SceneKernel(NSString* name);
// Sets one that traces rays, with the tables its searches need (rays.h RayPipeline); and
// a triangle over all of an RGBA8 target through a fragment function that does.
void SetRayKernel(id<MTLComputeCommandEncoder> e, NSString* name);
void SetRayCover(id<MTLRenderCommandEncoder> e, NSString* fragment);

// Has what a level can need with the run's settings made in the background, so that
// the first of anything drawn doesn't hold up its frame (ahead.h). Costs next to
// nothing when it's all there. With the picture made.
void PlanScene();

// The material for a texture (null: untextured). `*bicubic`: how it's
// magnified.
SceneMaterial MaterialFor(const NativeTexture* texture, bool* bicubic);
// The same as rays see it: the disc's own texture, never a replacement. A level has
// far more of them than are ever drawn at once, and reflections are soft. `*holes`:
// some of it is clear.
SceneMaterial RayMaterialFor(const NativeTexture* texture, bool* holes);
// The same for a texture that isn't the game's.
SceneMaterial MaterialOf(id<MTLTexture> texture, id<MTLSamplerState> sampler);
// One that was in a material is let go: no frame still draws with it.
void ForgetMaterialTexture(id<MTLTexture> texture);

// Rebooting: the textures are let go.
void ResetSceneGpu();

}  // namespace frontline::render
#endif
