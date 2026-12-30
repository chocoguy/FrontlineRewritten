// The disc's textures by what's in them (content_key.h).
#include "content_key.h"

#include <CommonCrypto/CommonDigest.h>

#include <algorithm>

#include "texture_decode.h"

namespace frontline::render {

uint32_t ShapeFormat(uint32_t format) {
    switch (format) {
    case kTexRGB565:
    case kTexRGBA8:
    case kTexC4:
    case kTexC8:
    case kTexCMPR:
        return 0x10 + format;
    default:
        return 0;
    }
}

uint64_t ContentKey(uint32_t format, uint32_t width, uint32_t height, const uint8_t* texels, const uint8_t* palette,
                    uint32_t tlutFormat, uint32_t paletteCount) {
    const uint32_t shapeFormat = ShapeFormat(format);
    if (shapeFormat == 0 || texels == nullptr) {
        return 0;
    }
    const bool indexed = format == kTexC4 || format == kTexC8;
    if (indexed && palette == nullptr) {
        return 0;
    }
    // The bytes tools/extract_textures.py's content_hash reads from the shape
    // file: they're the same in memory (texels and palettes stay big-endian).
    const uint8_t head[5] = {(uint8_t)shapeFormat, (uint8_t)(width >> 8), (uint8_t)width, (uint8_t)(height >> 8),
                             (uint8_t)height};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"  // SHA-1 names content here; nothing is secured
    CC_SHA1_CTX sha;
    CC_SHA1_Init(&sha);
    CC_SHA1_Update(&sha, head, sizeof(head));
    CC_SHA1_Update(&sha, texels, TextureLevelSize(format, width, height));
    if (indexed) {
        const uint8_t type = (uint8_t)(0x30 + tlutFormat);
        CC_SHA1_Update(&sha, &type, 1);
        const uint32_t most = format == kTexC4 ? 16 : 256;
        const uint32_t entries = paletteCount == 0 ? most : std::min((paletteCount + 7) / 8 * 8, most);
        CC_SHA1_Update(&sha, palette, entries * 2);
    }
    uint8_t digest[CC_SHA1_DIGEST_LENGTH];
    CC_SHA1_Final(digest, &sha);
#pragma clang diagnostic pop
    uint64_t key = 0;
    for (int i = 0; i < 8; i++) {
        key = key << 8 | digest[i];
    }
    return key;
}

}  // namespace frontline::render
