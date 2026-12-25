// What a frame leaves besides its picture, for the features to come (ROADMAP
// GR1 to GR4): how far each pixel moved since the last frame, which thing is at
// each, the HUD in a layer of its own, and the scene's depth as the key light
// sees it. And the picture in float color. Each is made only when something
// asks for it, and costs nothing otherwise.
//
// Until a feature does, these ask (development):
// - FRONTLINE_SCENE_FORMAT=rgba16f: the float picture.
// - FRONTLINE_SCENE_OUTPUTS=<motion,ids,ui,sun>: those outputs.
// - FRONTLINE_SCENE_VIEW=<motion|ids|depth|ui|sun|lit> shows one instead of the
//   picture. lit: what the key light reaches, by comparing the two depths. (rays and
//   raydiff: rays.h.)
// - FRONTLINE_MOTION_CHECK=1: a line each second saying how well the last
//   picture, moved by the motion, predicts the next. (A share of the motion if
//   it isn't 1, which must do worse.)
// - FRONTLINE_LAYER_CHECK=1: draws the HUD into the layer and over the picture
//   as well, and says each second how far the two frames are apart.
#pragma once

#import <Metal/Metal.h>

#include <cstdint>

namespace frontline::render {

enum class Show : uint8_t { kPicture, kMotion, kIds, kDepth, kLayer, kSun, kLit, kRays, kRayDifferences };

struct Wanted {
    bool floatColor;
    bool motion;  // (with the depth, one sample a pixel)
    bool ids;     // (with the motion)
    bool layer;
    bool sun;
    float check;  // 0: no
    bool layerCheck;
    Show show;
};
const Wanted& Wants();

// The HUD's layer: the colors times how much they cover, and that. What's on
// the screen goes there instead of over the picture.
id<MTLRenderCommandEncoder> OpenLayer();
// FRONTLINE_LAYER_CHECK: keeps the picture as it is before the HUD's first draw.
void KeepBeforeHud();
// The picture starts from the last frame's, whose HUD isn't in it: puts it there.
void PutLastLayer(id<MTLRenderCommandEncoder> encoder);

// The scene from the key light (frontline/scene.h NativeViewBegin): its depth
// alone, by what's solid. While it's being drawn (or the rays' view, rays.h, which
// goes nowhere):
bool InOtherView();
id<MTLRenderCommandEncoder> OpenOtherView();
extern const uint32_t kSunSize;

// Motion. A frame can have several views (split screen): the number of the one
// being drawn, with this camera (3 rows of 4) and g_view.
uint32_t NoteView(const float camera[3][4]);
// What the shaders are told of one (scene_shader.cpp MotionView).
struct MotionView {
    float toLast[3][4];           // from its eye space to the last frame's
    float proj[8], lastProj[8];
    float rect[4], lastRect[4];   // its viewport, in the picture's pixels
};
static_assert(sizeof(MotionView) == 144);
struct MotionPass {
    id<MTLRenderCommandEncoder> encoder;
    id<MTLBuffer> views;
    uint32_t viewsAt;
    const bool* cut;  // by view: nothing in it was in the last frame
    float shift[2];   // moves what's drawn, in pixels
    bool everything;  // not only what moved (for the ids)
};

// The picture is finished, and its pass ended: works out what's wanted.
// `cleared`: the next doesn't start from it.
void MakeOutputs(bool cleared);
// Whether the frame needs more than a copy of the picture, and that, into `target`.
bool NeedsFinish();
void FinishFrame(id<MTLTexture> target);

void ForgetOutputs();  // the picture is made anew
void ForgetLastFrame();  // the next one follows no other: nothing has moved
void ResetOutputs();   // rebooting: there's no last frame

}  // namespace frontline::render
