// Native build only: the render bins' side of Rewritten's Modern renderer,
// which draws the world, props and characters natively (FrontlineRewritten's
// platform/src/mesh/). The bins still set up GX as on the console; inside a
// bin's scope the renderer takes over its display lists and draws them from
// meshes kept on the GPU, with the GX state of the moment as their material.
#ifndef _NATIVE_RENDER_H_
#define _NATIVE_RENDER_H_

#ifdef __cplusplus
extern "C" {
#endif

// Which bin is linking now, from the start of its Link to its end (NONE).
// Harmless with the Modern renderer off: GX draws as before.
enum {
    NATIVE_BIN_NONE,
    NATIVE_BIN_WORLD,      // CCPTMatBin: the level's compartments
    NATIVE_BIN_PROP,       // CMSHMatBin: static meshes (props, tanks, gear)
    NATIVE_BIN_CHARACTER,  // CPartBin: skinned characters
    NATIVE_BIN_VIEWMODEL,  // CPartBin: the weapon in hand
    NATIVE_BIN_COUNT,
};
void NativeMeshBin(int bin);

// Forgets the mesh made from the display list at `list`: new data is there
// (a compartment streamed into a block another one used).
void NativeMeshForget(const void* list);

// Corrected lighting (NativeCorrectedLighting): the scene's dynamic point
// lights this frame, in eye space, which light characters and props per
// pixel instead of the strongest one being folded into a directional slot.
// Colors 0..1; up to NATIVE_MAX_POINT_LIGHTS.
enum { NATIVE_MAX_POINT_LIGHTS = 16 };
typedef struct {
    float pos[3];
    float radius;
    float color[3];
} NativePointLight;
void NativeSceneLights(const NativePointLight* lights, int count);

// The particle systems' scope: from the start of CParticleSystemManager::Link
// (1) to its end (0). Everything drawn in between is particles (smoke, fire,
// dust), which the platform counts (FRONTLINE_PERF) and may draw its own way.
void NativeParticles(int on);

// Rewritten's bicubic texture filtering is off from 1 to 0: Rewritten's blob
// shadows read their textures only for a mask, over whole chunks of floor
// once for each soldier standing on them, where nine lookups a texture
// instead of one cost about 6 ms a frame at 4K.
void NativePlainTextures(int on);

// Saves the GX state, and puts it back as it was (Rewritten's blob shadows
// draw with their own and leave the next bins what they'd have had).
void NativeGxSaveState(void);
void NativeGxRestoreState(void);

#ifdef __cplusplus
}
#endif

#endif  // _NATIVE_RENDER_H_
