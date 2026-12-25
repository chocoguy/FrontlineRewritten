// HDR (ROADMAP GR3): what's brighter than white. The picture is in float color, and
// in the game's gamma space as ever: 1 is white, and what burns or shines goes past it.
// Everything else stops there, as in 8 bits. Nothing but the display knows how bright
// the screen can get: it leaves all up to 1 as it is, and fits what's over it into
// the screen's headroom, how many times as bright as white it can be now.
//
// "Times white" is always light. In the picture that's Coded(times).
//
// FRONTLINE_HDR=0|1 is over the setting. =split: only the picture's right half goes past
// white. =show: what's over white in false colors, the rest in gray. =alternate: with
// and without by turns, a second of FRONTLINE_PERF's each: with the game stopped, the
// same picture both ways.
// FRONTLINE_HDR_HEADROOM=<times>: instead of the screen's.
// FRONTLINE_HDR_CARD=1: a test card over the picture's upper half (hdr.cpp).
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>
#endif

#include <cstdint>

namespace frontline::render {

// sRGB's curve, which goes on past 1: a light as the picture has it, and back.
float Coded(float light);
float Light(float coded);

// How bright something `times` white is shown with `headroom`: all of it up to 1, and
// more and more slowly past that, never as much as the headroom.
float RollOff(float times, float headroom);

// The same in a shader, for a color; the display's own shaders use it (display.mm).
extern const char kHdrShaderSource[];
extern const char kHdrDisplaySource[];

// What the display's shader is told.
struct HdrUniforms {
    float headroom;
    uint32_t show;  // HdrShow
    uint32_t card;
    float shape;  // the picture's width over its height (the card's)
};
enum HdrShow : uint32_t { kHdrAll, kHdrSplit, kHdrOver, kHdrAlternate };
HdrShow HdrShown();
// The level editor's compare switch: as =split, any thread.
void SetHdrCompare(bool on);
bool HdrCompare();
bool HdrCard();

#ifdef __OBJC__
// A frame shown, as a screen without HDR has it, over all of `to` (display.mm).
void DrawWithoutHdr(id<MTLCommandBuffer> commands, id<MTLTexture> frame, id<MTLTexture> to);
#endif

}  // namespace frontline::render
