// The game's textures as Metal's (textures.mm): decoded once from the
// console's formats, or replaced by a PNG (replace.h), with the mipmaps the
// game gave none.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>

#include "frontline/scene.h"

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

// Rebooting: the decoded textures go.
void ResetTextures();

}  // namespace frontline::render
#endif
