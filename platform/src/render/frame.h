// The frame (frame.mm): the GPU, the picture everything is drawn into and the
// pass that's open on it, the view the game set, and handing the finished
// picture to the display. The rest of the renderer draws through this. The
// game thread only, but for what the display reads.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include <cstdint>

namespace frontline::render {

id<MTLDevice> Device();
id<MTLCommandQueue> Queue();

// What the game's things are drawn through (frontline/scene.h NativeSet*).
// Places are in the console's pixels.
struct View {
    float projection[7];  // 0 perspective or 1 orthographic, then its six terms
    float viewport[4];    // left, top, width, height
    uint32_t scissor[4];
    uint32_t fogType;  // NATIVE_FOG_*
    // By a pixel's depth z, from 0 to 2^24: the fog is
    // a * 2^24 / (b - (z >> shift)) - c, as the console's registers had it.
    float fog[4];  // a, b, c, shift
    float fogColor[4];
    float far;  // how far ahead anything is drawn, as the fog was told
};
extern View g_view;
// Its viewport and scissor in the picture's pixels; false if nothing shows.
bool ViewRect(MTLViewport* viewport, MTLScissorRect* scissor);

// The picture's pass, begun if it isn't, for drawing what `for_` says. What's
// waiting to go under it (the particles, the color grade) is drawn first. Its
// color is PictureFormat and its depth Depth32Float. Nothing bound in it is kept
// from one call to the next.
enum class For {
    kScene,
    kWeapon,  // the weapon in hand, after all of the scene
    kFlash,   // what's on the screen but under the weapon: graded with it
    kScreen,  // what's on the screen: over that, or in a layer of its own (outputs.h)
};
id<MTLRenderCommandEncoder> OpenPicture(For for_);

// What a pass draws into.
enum class Target : uint8_t {
    kPicture,
    kParticles,  // the particle buffer (effects.mm)
    kLayer,      // the HUD's (outputs.mm)
    kSun,        // the key light's depth (outputs.mm)
    kMotion,     // the motion (outputs.mm)
    kWater,      // how the water lies, for the rays (rays.h BeginWaterMirror)
    kShine,      // and what else mirrors (ShinePass)
};
// The one OpenPicture gave last.
Target OpenTarget();
// RGBA8Unorm, or RGBA16Float: then the scene's colors can go past 1 until the
// first of what's on the screen, before which they're graded or cut off there.
MTLPixelFormat PictureFormat();
bool FloatPicture();

// Copies `size` bytes into the frame's memory (with the pass open); returns
// the buffer and the offset (a multiple of 256), or nil if it doesn't fit.
// Null `data` leaves the bytes to be written by the caller.
id<MTLBuffer> Upload(const void* data, uint32_t size, uint32_t* offset);

// The picture's samples a pixel (1, or 4 with MSAA).
uint32_t Samples();
// Frames so far.
uint32_t FrameNumber();

// The depth state: whether what's behind the depth there is hidden, and
// whether this hides what comes after it.
id<MTLDepthStencilState> DepthState(bool test, bool write);

// How a draw goes over what's there.
enum class Blend : uint8_t {
    kReplace,
    kTested,    // the same, where its alpha passes a test: with MSAA, as much of
                // the pixel as passes it (alpha to coverage)
    kAlpha,     // by its alpha
    kAdd,       // its color, by its alpha, added
    kGlow,      // its color added, over as much of what's there as its alpha lets through
    kSubtract,  // its color taken away
    kDarken,    // what's there, less its alpha of it
};
// A pipeline for one, without its functions. (Into a float picture kSubtract
// isn't blended: its shader stops at 0 itself, which 8 bits did.)
MTLRenderPipelineDescriptor* PipelineFor(Blend blend, Target target);

// For the display (display.mm): the texture of the frame shown as the frame
// buffer at `address`, or nil. It may still be being drawn; work committed to
// the same queue later runs after it.
id<MTLTexture> FrameTexture(uint32_t address);
// Whether the display shows frames smaller than they're drawn (a window smaller
// than the render), so they get mipmaps for it.
void SetDisplayShrinks(bool shrinks);

}  // namespace frontline::render
#endif
