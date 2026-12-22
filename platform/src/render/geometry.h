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
