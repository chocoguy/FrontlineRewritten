// Finished textures to the blocks the GPU reads (ASTC, 4 x 4 texels in 16 bytes: a quarter of
// RGBA8), with Apple's own encoder.
#pragma once

#include <cstdint>
#include <vector>

namespace frontline::upscale {

// PackedTexture::format: every level's blocks in rows, the largest level first.
constexpr uint8_t kAstc4x4 = 1;

// Bytes of one level, and of a texture with all its levels.
uint32_t LevelBytes(uint32_t width, uint32_t height);
uint32_t TextureBytes(uint32_t width, uint32_t height);

// `rgba` (straight alpha) with every smaller level, as the game makes them for a texture that has
// none; it's written over. `opaque`: its alpha is all 255. Empty if it couldn't. `error` gets the
// mean squared error of the first level, of 1. Any thread.
std::vector<uint8_t> Encode(std::vector<uint8_t>&& rgba, uint32_t width, uint32_t height, bool opaque, float* error);

// The first level of an encoded texture back to RGBA8, to look at; empty if it couldn't.
std::vector<uint8_t> Decode(const uint8_t* blocks, uint32_t width, uint32_t height);

}  // namespace frontline::upscale
