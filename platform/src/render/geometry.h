// The game's vertex data and matrices as the scene renderer keeps them: plain
// code, with no GPU, so tests/scenetest can check it.
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

#include "scene_shader.h"

namespace frontline::render {

// The files' vertex data is big-endian.
inline uint32_t Be16(const uint8_t* p) { return (uint32_t)p[0] << 8 | p[1]; }

inline float BeFloat(const uint8_t* p) {
    uint32_t bits;
    std::memcpy(&bits, p, 4);
    bits = __builtin_bswap32(bits);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

// The triangles of `count` vertices drawn by one of the console's commands,
// numbered from `first`, added to `out`. False for what isn't triangles.
enum : uint32_t { kQuads = 0x80, kTriangles = 0x90, kStrip = 0x98, kFan = 0xA0 };
bool Triangles(uint32_t op, uint32_t count, uint32_t first, std::vector<uint32_t>* out);

// A character part's lists, one after another, as vertices and triangles
// (numbered from 0). `bones` says which bone each of a list's matrix slots
// is, and a slot it doesn't set keeps the last list's. False
// if a list isn't understood.
struct SkinList {
    const uint8_t* data;
    uint32_t size;  // bytes
    const uint8_t* bones;
    uint32_t numBones;
};
bool DecodeSkin(const SkinList* lists, uint32_t count, const uint8_t* positions, const uint8_t* normals,
                const uint8_t* texCoords, std::vector<SkinVertex>* vertices, std::vector<uint32_t>* indices);

// A sticker (frontline/stickers.h): the triangles of a body at rest that a
// picture lies on, as they are, with the picture's coordinates. They keep their
// corners to the last bit, so they're drawn at the body's own depths; past the
// picture's edge they're clear.
struct StickerFrame {
    float at[3], right[3], up[3], face[3];  // the middle of the picture, and unit axes
    float width, height;                    // of the picture without its margin, in meters
    float margin[2];                        // how much of the whole picture's width and height is margin, on each side
    float depth[2];                         // how far along `face` from `at` the middle of a triangle may be
};
// The frame of a place given in a joint's space (3 rows of 4, as `bones`), its
// `up` made square to `face`.
StickerFrame FrameAt(const float joint[3][4], const float at[3], const float face[3], const float up[3]);
// Adds to `out` and `outIndices` (numbered from 0). `bones`: each bone's place at rest.
void ProjectSticker(const StickerFrame& frame, const SkinVertex* vertices, const uint32_t* indices, uint32_t count,
                    const float (*bones)[3][4], uint32_t numBones, std::vector<SkinVertex>* out,
                    std::vector<uint32_t>* outIndices);

// The same on a prop's mesh, the frame being in its space (FrameAt's, with a joint
// that's no move at all).
void ProjectSticker(const StickerFrame& frame, const float* positions, const RigidVertex* vertices,
                    const uint32_t* indices, uint32_t count, std::vector<float>* outPositions,
                    std::vector<RigidVertex>* out, std::vector<uint32_t>* outIndices);

// A prop's mesh as one that bones move (NativeModelHang, frontline/models.h): each
// part of it, the triangles that share corners, goes with the first hold it's wholly
// inside. Triangles without an area, which only join a strip's parts, are dropped.
struct Hold {
    float low[3], high[3];
    float move[3];  // from the prop's space to the bone's
    uint8_t bone;
};
void Hang(const float* positions, const RigidVertex* vertices, uint32_t numVertices, const uint32_t* indices,
          uint32_t count, const std::vector<Hold>& holds, std::vector<SkinVertex>* out,
          std::vector<uint32_t>* outIndices);

// An object's place as this view sees it: `world` (the game's: rows are right,
// front, up, position) times `view` (3 rows of 4), and a bone
// of an object's times that. To the last bit as CMatrix::Multiply works them
// out, in the same order and with nothing fused.
void Compose(const float world[4][4], const float view[3][4], float out[3][4]);
void ComposeBone(const float bone[3][4], const float object[3][4], float out[3][4]);

// From one eye space to another's: `to` times the inverse of `from`, both from
// the world (3 rows of 4). In doubles: the world's coordinates run to some
// hundreds, and what's left between two frames is a hair.
void Between(const float from[3][4], const float to[3][4], float out[3][4]);

// Whether a camera's step from one frame to the next is a cut, not a motion: it
// jumped, or turned right round. (A quick turn of the mouse isn't.)
bool IsCut(const float last[3][4], const float now[3][4]);

}  // namespace frontline::render
