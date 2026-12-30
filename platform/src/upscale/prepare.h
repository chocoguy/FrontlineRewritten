// A texture on its way through the upscaling model: decoded and made ready for it, and what
// comes out made into the texture the game draws. Plain math, no GPU.
//
// The model (PBRify's SPAN) makes a picture 4 times larger. It takes color only, drifts a
// little pink, and leaves the edges of cutouts stair-stepped, so:
// - The color under clear texels is filled from the visible ones first (no dark halos).
// - The drift is measured, blurred, against the texture itself and taken back out.
// - A cutout (alpha only 0 or 255) is enlarged from its own alpha and cut again, with the
//   same share of it solid. Soft alpha goes through the model, as gray.
#pragma once

#include <cstdint>
#include <vector>

#include "disc_textures.h"

namespace frontline::upscale {

enum class Alpha : uint8_t { kOpaque, kCutout, kSoft };

constexpr uint32_t kPad = 8;         // texels past each edge the model is shown
constexpr uint32_t kModelScale = 4;  // times larger its picture is
constexpr uint32_t kTiny = 8;        // no larger than this both ways: only resized, no model

struct Prepared {
    uint32_t width, height;
    int scale;
    Edges edges;
    Alpha alpha;
    std::vector<float> color;  // width x height x RGB, 0 to 1, filled under the clear texels
    std::vector<float> solid;  // width x height, the alpha, 0 to 1

    bool NeedsModel() const { return width > kTiny || height > kTiny; }
    bool AlphaNeedsModel() const { return NeedsModel() && alpha == Alpha::kSoft; }
    // The model's pictures for this one: these sizes, RGB.
    uint32_t InputWidth() const { return width + 2 * kPad; }
    uint32_t InputHeight() const { return height + 2 * kPad; }
};

Prepared Prepare(const DiscTexture& texture);

// What the model is given: InputWidth x InputHeight x RGB, for the color and for the alpha.
void ColorInput(const Prepared& texture, float* out);
void AlphaInput(const Prepared& texture, float* out);

// The finished texture, RGBA8, `scale` times the size. `color` and `alpha` are what the model
// made of the inputs (kModelScale times their size), null where it isn't needed.
std::vector<uint8_t> Finish(const Prepared& texture, const float* color, const float* alpha);

}  // namespace frontline::upscale
