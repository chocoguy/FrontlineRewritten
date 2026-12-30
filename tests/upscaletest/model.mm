// The model against PyTorch's own run of it, and the encoder (upscaletest.h).
#include "upscaletest.h"

#import <Foundation/Foundation.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "render/texture_decode.h"
#include "upscale/encode.h"
#include "upscale/span.h"

using namespace frontline::upscale;

void TestModel() {
    std::printf("the model\n");
    Span model;
    std::string error;
    EXPECT(!model.Load("/nonexistent", &error) && !error.empty(), "loaded from nowhere");
    if (!model.Load(FRONTLINE_SOURCE "/content/upscale/span.safetensors", &error)) {
        EXPECT(false, "%s", error.c_str());
        return;
    }
    // tools/convert_upscale_model.py --reference makes the same picture.
    constexpr uint32_t w = 24, h = 16, count = 3, size = w * h * 3, larger = size * 16;
    NSData* reference = [NSData dataWithContentsOfFile:@FRONTLINE_SOURCE "/tests/upscaletest/span_reference.bin"];
    EXPECT(reference.length == larger, "%lu bytes of reference", (unsigned long)reference.length);
    id<MTLBuffer> in = [model.Device() newBufferWithLength:size * count * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> out = [model.Device() newBufferWithLength:larger * count * 4 options:MTLResourceStorageModeShared];
    float* pictures = static_cast<float*>(in.contents);
    for (uint32_t i = 0; i < size; i++) {
        const uint32_t c = i % 3, x = i / 3 % w, y = i / 3 / w;
        pictures[i] = (float)((x * (7 + 4 * c) + y * (13 - 3 * c) + x * y * (c + 1)) % 256) / 255.0f;
        pictures[size + i] = 0.5f;           // (a gray one between two of it: they don't mix)
        pictures[size * 2 + i] = pictures[i];
    }
    EXPECT(!model.Run(count + 1, w, h, in, out), "it ran past the end of the pictures");
    EXPECT(model.Run(count, w, h, in, out), "it didn't run");
    const float* made = static_cast<const float*>(out.contents);
    for (uint32_t n : {0u, 2u}) {
        int worst = 0;
        double sum = 0;
        for (uint32_t i = 0; i < larger && reference.length == larger; i++) {
            const int off = std::abs((int)std::lround(std::clamp(made[n * larger + i], 0.0f, 1.0f) * 255) -
                                     static_cast<const uint8_t*>(reference.bytes)[i]);
            worst = std::max(worst, off);
            sum += off * off;
        }
        const double noise = 10 * std::log10(255.0 * 255.0 / std::max(sum / larger, 1e-9));
        std::printf("  picture %u: %.1f dB from PyTorch's, at most %d of 255 off\n", n, noise, worst);
        EXPECT(noise > 50 && worst <= 8, "too far off");
    }
    // Another size, then the first again.
    EXPECT(model.Run(1, h, w, in, out) && model.Run(count, w, h, in, out), "it didn't run at another size");
}

void TestEncoder() {
    std::printf("the encoder\n");
    // A cutout with a one-texel edge, and an opaque one.
    for (bool opaque : {true, false}) {
        constexpr uint32_t w = 64, h = 24;
        std::vector<uint8_t> rgba(w * h * 4);
        for (uint32_t i = 0; i < w * h; i++) {
            const uint32_t x = i % w, y = i / w;
            rgba[i * 4] = (uint8_t)(x * 4), rgba[i * 4 + 1] = (uint8_t)(y * 10), rgba[i * 4 + 2] = 60;
            rgba[i * 4 + 3] = opaque || x % 16 < 9 ? 255 : 0;
        }
        const std::vector<uint8_t> before = rgba;
        float error = 1;
        const std::vector<uint8_t> blocks = Encode(std::move(rgba), w, h, opaque, &error);
        EXPECT(blocks.size() == TextureBytes(w, h) && blocks.size() == (16 * 6 + 8 * 3 + 4 * 2 + 2 + 1 + 1 + 1) * 16,
               "%zu bytes", blocks.size());
        EXPECT(error >= 0 && error < 0.001f, "error %f", error);
        const std::vector<uint8_t> after = blocks.empty() ? blocks : Decode(blocks.data(), w, h);
        EXPECT(after.size() == before.size(), "can't be decoded");
        int worst = 0, crossed = 0;
        for (size_t i = 0; i < after.size(); i += 4) {
            for (int c = 0; c < 3 && before[i + 3] != 0; c++) {
                worst = std::max(worst, std::abs(after[i + c] - before[i + c]));
            }
            crossed += (after[i + 3] > 160) != (before[i + 3] > 160);  // (what the game's alpha test asks)
        }
        EXPECT(worst <= 16, "%d of 255 off", worst);
        EXPECT(crossed == 0, "%d texels are solid that weren't, or the other way", crossed);
    }
}
