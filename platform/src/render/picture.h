// What the frame (frame.mm) and the effects (effects.mm) share: the picture's
// textures, and its open pass.
#pragma once

#import <Metal/Metal.h>

#include <cstdint>

#include "frame.h"

namespace frontline::render {

// The picture is the console's 640 x 448, or wider for widescreen, times
// `scale` (the resolution). Made at the first draw and fixed for the run.
struct Picture {
    bool made;
    float scale;
    uint32_t samples;
    uint32_t width, height;  // in pixels
    id<MTLTexture> color, depth;
    id<MTLTexture> msaa;  // multisampled color, resolved into `color` as each pass ends (MSAA only)
    id<MTLCommandBuffer> commands;
    id<MTLRenderCommandEncoder> encoder;  // the open pass, or nil
};
extern Picture g_picture;

// The picture's pass, begun if it isn't (with the clears the last frame left),
// and ended, keeping its color and depth for the next.
void BeginPass();
void EndPass();
void StartCommands();    // the frame's command buffer, for another pass
void EndOutputPasses();  // the HUD layer's or the key light's (outputs.mm), if it's open
bool OutputPassOpen();

// The effects' parts in it (effects.mm).
void SetUpEffects();       // with the picture's size known
void ForgetEffects();      // the picture is made anew
void ResetEffects();       // rebooting: what waits is dropped
void PassBegan();          // lays over it what was worked out while it was stopped
void ResolveParticles(bool weaponNext);  // draws the particles that wait, if any
bool ResultsWait();        // something is to go over it when it begins again
void Drew3D();             // for the grade: it comes after
void GradePicture();       // the 3D drawn so far, once a frame
bool GradePending();       // there's some that isn't
void FrameEnded();         // the next is graded afresh
void SecondPassed();       // FRONTLINE_*=alternate: the other way for the next second
// FRONTLINE_PERF: the pass's visibility buffer, and its counts when done.
id<MTLBuffer> VisibilityBuffer();
void (^VisibilityDone())(void);

}  // namespace frontline::render
