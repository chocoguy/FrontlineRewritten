// The game's textures as Metal's (textures.mm): decoded once from the
// console's formats, or replaced by a PNG (replace.h), with the mipmaps the
// game gave none.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include "frontline/scene.h"
#include "model_file.h"

namespace frontline::render {

// The decoded texture and its sampler, and whether it's filtered bicubically
// where it's magnified. False if there's none.
bool TextureFor(const NativeTexture& from, id<MTLTexture> __strong* texture, id<MTLSamplerState> __strong* sampler,
                bool* bicubic);

// A sticker's picture (stickers_file.h) by its number, `nil` if it can't be
// read; and forgetting them, as a level's file may number them anew.
id<MTLTexture> StickerPicture(int image);
id<MTLSamplerState> StickerSampler();
void ForgetStickerPictures();

// What a material of `model` (one of ours, model_file.h) looks like: its picture
// times its color, or just that; grey if the picture can't be read. And how it's
// sampled: over and over past its edges.
id<MTLTexture> ModelPicture(const models::Model& model, const models::Material& material);
id<MTLSamplerState> ModelSampler();

// Going back in time (os/rewind.cpp): memory holds what it did before, so what
// was known of it isn't any more. Each is looked at again at its next draw.
void CheckTextures();

// Rebooting: the decoded textures go.
void ResetTextures();

}  // namespace frontline::render
#endif
