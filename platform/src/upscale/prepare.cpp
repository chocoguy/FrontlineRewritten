// Textures before and after the upscaling model (prepare.h).
#include "prepare.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "render/texture_decode.h"

namespace frontline::upscale {
namespace {

// Pictures of `channels` floats a texel, in rows.
struct Picture {
    uint32_t width, height, channels;
    std::vector<float> v;

    Picture(uint32_t w, uint32_t h, uint32_t c) : width(w), height(h), channels(c), v((size_t)w * h * c) {}
    float* At(uint32_t x, uint32_t y) { return &v[((size_t)y * width + x) * channels]; }
    const float* At(uint32_t x, uint32_t y) const { return &v[((size_t)y * width + x) * channels]; }
};

// The texel that stands for `i`, which may be past the edges of `n`.
uint32_t Past(int i, uint32_t n, Edges edges) {
    const int size = (int)n;
    switch (edges) {
    case Edges::kWrap:
        return (uint32_t)(((i % size) + size) % size);
    case Edges::kMirror: {  // (the edge's own texel twice)
        const int at = ((i % (2 * size)) + 2 * size) % (2 * size);
        return (uint32_t)(at < size ? at : 2 * size - 1 - at);
    }
    case Edges::kRepeat:
        break;
    }
    return (uint32_t)std::clamp(i, 0, size - 1);
}

// Which texels a texel is made of along one axis, and how much of each.
struct Taps {
    uint32_t count;            // for every one
    std::vector<uint32_t> at;  // count each
    std::vector<float> much;
};

// Both ways: across with `x`, then down with `y`.
Picture Filter(const Picture& in, const Taps& x, uint32_t width, const Taps& y, uint32_t height) {
    const uint32_t c = in.channels;
    Picture across(width, in.height, c), out(width, height, c);
    for (uint32_t row = 0; row < in.height; row++) {
        for (uint32_t i = 0; i < width; i++) {
            float* to = across.At(i, row);
            for (uint32_t k = 0; k < x.count; k++) {
                const float* from = in.At(x.at[i * x.count + k], row);
                for (uint32_t n = 0; n < c; n++) {
                    to[n] += from[n] * x.much[i * x.count + k];
                }
            }
        }
    }
    for (uint32_t row = 0; row < height; row++) {
        float* to = out.At(0, row);
        for (uint32_t k = 0; k < y.count; k++) {
            const float* from = across.At(0, y.at[row * y.count + k]);
            const float much = y.much[row * y.count + k];
            for (size_t i = 0; i < (size_t)width * c; i++) {
                to[i] += from[i] * much;
            }
        }
    }
    return out;
}

Picture Blur(const Picture& in, float sigma, Edges edges) {
    const int reach = (int)std::ceil(sigma * 4);
    std::vector<float> bell;
    float sum = 0;
    for (int i = -reach; i <= reach; i++) {
        bell.push_back(std::exp(-(float)(i * i) / (2 * sigma * sigma)));
        sum += bell.back();
    }
    auto taps = [&](uint32_t n) {
        Taps t = {(uint32_t)bell.size(), {}, {}};
        for (uint32_t i = 0; i < n; i++) {
            for (int k = -reach; k <= reach; k++) {
                t.at.push_back(Past((int)i + k, n, edges));
                t.much.push_back(bell[(size_t)(k + reach)] / sum);
            }
        }
        return t;
    };
    return Filter(in, taps(in.width), in.width, taps(in.height), in.height);
}

// `times` larger, bicubic (as OpenCV's, which the look was chosen with).
Picture Enlarge(const Picture& in, uint32_t times, Edges edges) {
    auto weight = [](float d) {
        constexpr float a = -0.75f;
        d = std::fabs(d);
        return d <= 1 ? ((a + 2) * d - (a + 3)) * d * d + 1 : d < 2 ? ((a * d - 5 * a) * d + 8 * a) * d - 4 * a : 0.0f;
    };
    auto taps = [&](uint32_t n) {
        Taps t = {4, {}, {}};
        for (uint32_t i = 0; i < n * times; i++) {
            const float at = ((float)i + 0.5f) / (float)times - 0.5f;
            const int whole = (int)std::floor(at);
            for (int k = -1; k <= 2; k++) {
                t.at.push_back(Past(whole + k, n, edges));
                t.much.push_back(weight(at - (float)(whole + k)));
            }
        }
        return t;
    };
    return Filter(in, taps(in.width), in.width * times, taps(in.height), in.height * times);
}

// `times` smaller, each texel the mean of those it stands for.
Picture Shrink(const Picture& in, uint32_t times) {
    auto taps = [&](uint32_t n) {
        Taps t = {times, {}, {}};
        for (uint32_t i = 0; i < n * times; i++) {
            t.at.push_back(i);
            t.much.push_back(1.0f / (float)times);
        }
        return t;
    };
    const uint32_t w = in.width / times, h = in.height / times;
    return Filter(in, taps(w), w, taps(h), h);
}

// The color under clear texels, spread from the visible ones a texel at a time; the mean of
// those that are seen for what's too far off.
void FillClear(Prepared* t) {
    constexpr int kSteps = 32;
    const int w = (int)t->width, h = (int)t->height;
    std::vector<uint8_t> known(t->solid.size());
    double mean[3] = {};
    size_t seen = 0;
    for (size_t i = 0; i < known.size(); i++) {
        known[i] = t->solid[i] > 0;
        for (int c = 0; c < 3 && known[i]; c++) {
            mean[c] += t->color[i * 3 + c];
        }
        seen += known[i];
    }
    if (seen == 0 || seen == known.size()) {
        return;
    }
    std::vector<size_t> reached;
    for (int step = 0; step < kSteps && seen < known.size(); step++) {
        reached.clear();
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const size_t at = (size_t)y * w + x;
                if (known[at]) {
                    continue;
                }
                float sum[3] = {};
                int count = 0;
                for (int v = std::max(y - 1, 0); v <= std::min(y + 1, h - 1); v++) {
                    for (int u = std::max(x - 1, 0); u <= std::min(x + 1, w - 1); u++) {
                        const size_t from = (size_t)v * w + u;
                        if (known[from]) {
                            sum[0] += t->color[from * 3], sum[1] += t->color[from * 3 + 1], sum[2] += t->color[from * 3 + 2];
                            count++;
                        }
                    }
                }
                if (count != 0) {
                    for (int c = 0; c < 3; c++) {
                        t->color[at * 3 + c] = sum[c] / (float)count;
                    }
                    reached.push_back(at);
                }
            }
        }
        for (size_t at : reached) {  // (only now, so a step goes one texel)
            known[at] = 1;
        }
        seen += reached.size();
    }
    size_t visible = 0;
    for (float a : t->solid) {
        visible += a > 0;
    }
    for (size_t i = 0; i < known.size(); i++) {
        for (int c = 0; c < 3 && !known[i]; c++) {
            t->color[i * 3 + c] = (float)(mean[c] / (double)visible);
        }
    }
}

// The model's picture without the padding, at the texture's scale.
Picture Crop(const Prepared& t, const float* made) {
    Picture out(t.width * kModelScale, t.height * kModelScale, 3);
    const size_t stride = (size_t)t.InputWidth() * kModelScale * 3;
    for (uint32_t y = 0; y < out.height; y++) {
        const float* from = made + (y + kPad * kModelScale) * stride + kPad * kModelScale * 3;
        std::copy(from, from + (size_t)out.width * 3, out.At(0, y));
    }
    const uint32_t smaller = kModelScale / (uint32_t)t.scale;
    return smaller == 1 ? out : Shrink(out, smaller);
}

// The model's drift in color, taken out: `out` against the texture itself, where it's seen, blurred.
void MatchColor(const Prepared& t, Picture* out) {
    constexpr float kSigma = 3.0f;
    const Picture small = Shrink(*out, (uint32_t)t.scale);
    Picture off(t.width, t.height, 4);  // how far off, and whether it's seen
    for (size_t i = 0; i < t.solid.size(); i++) {
        if (t.solid[i] > 0) {
            for (int c = 0; c < 3; c++) {
                off.v[i * 4 + c] = t.color[i * 3 + c] - small.v[i * 3 + c];
            }
            off.v[i * 4 + 3] = 1;
        }
    }
    off = Blur(off, kSigma, t.edges);
    Picture back(t.width, t.height, 3);
    for (size_t i = 0; i < t.solid.size(); i++) {
        for (int c = 0; c < 3; c++) {
            back.v[i * 3 + c] = off.v[i * 4 + c] / std::max(off.v[i * 4 + 3], 0.05f);
        }
    }
    back = Enlarge(back, (uint32_t)t.scale, t.edges);
    for (size_t i = 0; i < out->v.size(); i++) {
        out->v[i] += back.v[i];
    }
}

// A cutout's alpha enlarged and cut again: the edges smooth, and as much of it solid as
// before (cut at half, a wire one texel wide could be lost).
Picture EnlargeCutout(const Prepared& t, const Picture& solid) {
    Picture out = Enlarge(Blur(solid, 0.7f, t.edges), (uint32_t)t.scale, t.edges);
    size_t texels = 0;
    for (float a : t.solid) {
        texels += a >= 0.5f;
    }
    const size_t want = texels * (size_t)t.scale * (size_t)t.scale;
    float cut = 0.5f;
    if (want != 0 && want < out.v.size()) {
        std::vector<float> sorted = out.v;
        std::nth_element(sorted.begin(), sorted.begin() + (ptrdiff_t)(want - 1), sorted.end(), std::greater<>());
        cut = std::clamp(sorted[want - 1], 0.25f, 0.6f);
    }
    for (float& a : out.v) {
        a = a >= cut ? 1.0f : 0.0f;
    }
    return out;
}

void Pad(const Prepared& t, const std::vector<float>& from, uint32_t channels, float* out) {
    for (uint32_t y = 0; y < t.InputHeight(); y++) {
        const uint32_t v = Past((int)y - (int)kPad, t.height, t.edges);
        for (uint32_t x = 0; x < t.InputWidth(); x++) {
            const float* at = &from[((size_t)v * t.width + Past((int)x - (int)kPad, t.width, t.edges)) * channels];
            for (uint32_t c = 0; c < 3; c++) {
                *out++ = at[channels == 3 ? c : 0];
            }
        }
    }
}

uint8_t Byte(float v) { return (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f); }

}  // namespace

Prepared Prepare(const DiscTexture& texture) {
    Prepared t = {texture.width, texture.height, texture.scale, texture.edges, Alpha::kOpaque, {}, {}};
    const size_t texels = (size_t)t.width * t.height;
    std::vector<uint8_t> rgba(texels * 4);
    render::DecodeTexture(texture.texels.data(), texture.format, t.width, t.height, texture.palette.data(),
                          texture.paletteFormat, rgba.data());
    t.color.resize(texels * 3);
    t.solid.resize(texels);
    for (size_t i = 0; i < texels; i++) {
        for (int c = 0; c < 3; c++) {
            t.color[i * 3 + c] = (float)rgba[i * 4 + c] / 255.0f;
        }
        const uint8_t a = rgba[i * 4 + 3];
        t.solid[i] = (float)a / 255.0f;
        if (a != 255) {
            t.alpha = std::max(t.alpha, a == 0 ? Alpha::kCutout : Alpha::kSoft);
        }
    }
    FillClear(&t);
    return t;
}

void ColorInput(const Prepared& texture, float* out) { Pad(texture, texture.color, 3, out); }
void AlphaInput(const Prepared& texture, float* out) { Pad(texture, texture.solid, 1, out); }

std::vector<uint8_t> Finish(const Prepared& t, const float* color, const float* alpha) {
    const uint32_t scale = (uint32_t)t.scale;
    Picture own(t.width, t.height, 3), solid(t.width, t.height, 1);
    solid.v = t.solid;
    if (color == nullptr) {
        own.v = t.color;
    }
    Picture rgb = color != nullptr ? Crop(t, color) : Enlarge(own, scale, t.edges);
    if (color != nullptr) {
        MatchColor(t, &rgb);
    }
    std::vector<uint8_t> out((size_t)rgb.width * rgb.height * 4, 255);
    for (size_t i = 0; i < out.size() / 4; i++) {
        for (int c = 0; c < 3; c++) {
            out[i * 4 + c] = Byte(rgb.v[i * 3 + c]);
        }
    }
    if (t.alpha == Alpha::kCutout) {
        const Picture cut = EnlargeCutout(t, solid);
        for (size_t i = 0; i < cut.v.size(); i++) {
            out[i * 4 + 3] = cut.v[i] > 0 ? 255 : 0;
        }
    } else if (t.alpha == Alpha::kSoft && alpha != nullptr) {
        const Picture made = Crop(t, alpha);
        for (size_t i = 0; i < out.size() / 4; i++) {
            out[i * 4 + 3] = Byte((made.v[i * 3] + made.v[i * 3 + 1] + made.v[i * 3 + 2]) / 3);
        }
    } else if (t.alpha == Alpha::kSoft) {
        const Picture larger = Enlarge(solid, scale, t.edges);
        for (size_t i = 0; i < out.size() / 4; i++) {
            out[i * 4 + 3] = Byte(larger.v[i]);
        }
    }
    return out;
}

}  // namespace frontline::upscale
