// The video output on screen, for the app (Objective-C++).
#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

namespace frontline {

// The device the game renders with; a view that shows the game must use it.
id<MTLDevice> MetalDevice();

// Draws the frame the video output shows now into `drawable` and presents it:
// scaled to the largest 4:3 picture that fits, with black bars, its lines
// placed on a 480-line NTSC screen. `time` is when the drawable will be on
// screen, in seconds on CACurrentMediaTime's clock (a display link's target
// presentation time). Call from one thread (the app's display thread), at
// the display's refresh rate.
void Present(id<CAMetalDrawable> drawable, double time);

// How much of the drawable the picture fits in, centered: 1 (all of it, the
// default) down to 0.5. For TVs that crop the picture's edges (overscan). It
// can change at any time.
void SetPictureSize(float share);

// How many times as bright as white the screen can get now, 1 for a screen (or a
// moment) that can't. It changes with the screen's brightness, so the app says so each
// refresh. Only for a drawable in RGBA16Float, whose colors are then extended sRGB's;
// others stop at white. FRONTLINE_HDR_HEADROOM=<times> stands in for it.
void SetHeadroom(float times);

}  // namespace frontline
