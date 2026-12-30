// The upscaling model: SPAN (Swift Parameter-free Attention Network), 20 convolutions and a
// gate after every third, which makes a picture 4 times larger. MPSGraph runs it on the GPU, in
// 16-bit floats. Its weights are in content/upscale/span.safetensors
// (tools/convert_upscale_model.py).
#pragma once

#import <Metal/Metal.h>

#include <cstdint>
#include <memory>
#include <string>

namespace frontline::upscale {

class Span {
public:
    Span();
    ~Span();
    // False (with why in `error`) if the weights can't be read or there's no GPU.
    bool Load(const std::string& path, std::string* error);

    id<MTLDevice> Device() const;
    // Runs it over `count` pictures of width x height x RGB floats, 0 to 1, one after another in
    // `in`, and waits. `out` gets them 4 times the size. The first run at a size takes a moment
    // more. False if the GPU failed.
    bool Run(uint32_t count, uint32_t width, uint32_t height, id<MTLBuffer> in, id<MTLBuffer> out);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}  // namespace frontline::upscale
