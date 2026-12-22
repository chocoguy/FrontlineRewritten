// What's done to the picture as a whole (effects.mm): the particle buffer for
// heavy smoke, ambient occlusion and the color grade.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>

namespace frontline::render {

// The particles, held until whatever's drawn next.
struct HeldParticles {
    // Draws them, `repeat` times over; into the particle buffer, whose pixels
    // are `divisor` of the picture's a side, unless it's 0.
    void (^draw)(id<MTLRenderCommandEncoder> encoder, uint32_t divisor, uint32_t repeat);
    double pixels;  // of the picture's that they cover, added up
    MTLScissorRect scissor;
    bool subtracts;  // some take color away
    uint32_t systems, particles;
};
void HoldParticles(const HeldParticles& particles);
// Whether they may go into the buffer, so `pixels` is needed.
bool FastSmokeOn();

// The solid scene is drawn: works out its occlusion.
void OccludeScene();

}  // namespace frontline::render
#endif
