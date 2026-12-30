// ASTC blocks (encode.h).
#include "encode.h"

#import <Foundation/Foundation.h>

#include <AppleTextureEncoder.h>

#include "render/texture_decode.h"

namespace frontline::upscale {
namespace {

at_encoder_t Encoder(bool opaque) {
    const at_alpha_t alpha = opaque ? at_alpha_opaque : at_alpha_not_premultiplied;
    return at_encoder_create(at_texel_format_rgba8_unorm, alpha, at_block_format_astc_4x4_ldr, alpha, nullptr);
}

// How close is close enough to stop looking for a better block (2^-10 fast to 2^-15 best).
constexpr float kGoodEnough = 1.0f / (1 << 13);

}  // namespace

uint32_t LevelBytes(uint32_t width, uint32_t height) { return (width + 3) / 4 * ((height + 3) / 4) * 16; }

uint32_t TextureBytes(uint32_t width, uint32_t height) {
    uint32_t bytes = LevelBytes(width, height);
    for (uint32_t l = render::LevelsOf(width, height); l > 1; l--) {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
        bytes += LevelBytes(width, height);
    }
    return bytes;
}

std::vector<uint8_t> Encode(std::vector<uint8_t>&& rgba, uint32_t width, uint32_t height, bool opaque, float* error) {
    static const at_encoder_t kOpaque = Encoder(true), kAlpha = Encoder(false);  // (any thread may use them)
    const at_encoder_t encoder = opaque ? kOpaque : kAlpha;
    if (encoder == nil || rgba.size() != (size_t)width * height * 4) {
        return {};
    }
    std::vector<uint8_t> blocks(TextureBytes(width, height));
    size_t at = 0;
    bool ok = true;
    auto level = [&](uint32_t number, uint32_t w, uint32_t h, const uint8_t* texels) {
        const at_texel_region_t from = {const_cast<uint8_t*>(texels), {w, h, 1}, (size_t)w * 4, 0};
        const at_block_buffer_t to = {&blocks[at], (size_t)(w + 3) / 4 * 16, 0};
        // (The textures are shared out over the threads, not a texture's blocks.)
        const float off = at_encoder_compress_texels(encoder, &from, &to, kGoodEnough, at_flags_disable_multithreading);
        ok = ok && off >= 0;
        if (number == 0) {
            *error = off;
        }
        at += LevelBytes(w, h);
    };
    level(0, width, height, rgba.data());
    rgba.resize(rgba.size() * 2);
    render::EachSmallerLevel(rgba.data(), width, height, render::LevelsOf(width, height), !opaque, level);
    return ok ? blocks : std::vector<uint8_t>{};
}

std::vector<uint8_t> Decode(const uint8_t* blocks, uint32_t width, uint32_t height) {
    std::vector<uint8_t> rgba((size_t)width * height * 4), copy(blocks, blocks + LevelBytes(width, height));
    const at_block_buffer_t from = {copy.data(), (size_t)(width + 3) / 4 * 16, 0};
    const at_texel_region_t to = {rgba.data(), {width, height, 1}, (size_t)width * 4, 0};
    const at_encoder_t encoder = Encoder(false);
    if (encoder == nil || at_encoder_decompress_texels(encoder, &from, &to, at_flags_default) != at_error_success) {
        return {};
    }
    return rgba;
}

}  // namespace frontline::upscale
