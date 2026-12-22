// The game's vertex data and matrices for the scene renderer (geometry.h).

#include "geometry.h"

#pragma clang fp contract(off)

namespace frontline::render {

bool Triangles(uint32_t op, uint32_t count, uint32_t first, std::vector<uint32_t>* out) {
    switch (op & 0xF8) {
    case 0x80:
    case 0x88:
        for (uint32_t i = 0; i + 3 < count; i += 4) {
            const uint32_t v = first + i;
            out->insert(out->end(), {v, v + 1, v + 2, v, v + 2, v + 3});
        }
        return true;
    case 0x90:
        for (uint32_t i = 0; i + 2 < count; i += 3) {
            out->insert(out->end(), {first + i, first + i + 1, first + i + 2});
        }
        return true;
    case 0x98:
        for (uint32_t i = 0; i + 2 < count; i++) {
            const uint32_t v = first + i, odd = i & 1;
            out->insert(out->end(), {v + odd, v + 1 - odd, v + 2});
        }
        return true;
    case 0xA0:
        for (uint32_t i = 2; i < count; i++) {
            out->insert(out->end(), {first, first + i - 1, first + i});
        }
        return true;
    default:
        return false;
    }
}

bool DecodeSkin(const SkinList* lists, uint32_t count, const uint8_t* positions, const uint8_t* normals,
                const uint8_t* texCoords, std::vector<SkinVertex>* vertices, std::vector<uint32_t>* indices,
                std::vector<uint32_t>* ends) {
    uint8_t slots[32] = {};
    for (uint32_t l = 0; l < count; l++) {
        const SkinList& list = lists[l];
        for (uint32_t i = 0; i < list.numBones && i < 32; i++) {
            slots[i] = list.bones[i];
        }
        const uint8_t* p = list.data;
        const uint8_t* const end = p + list.size;
        while (p + 3 <= end && *p != 0) {  // (padded with zeros)
            const uint32_t op = p[0], n = Be16(p + 1), first = (uint32_t)vertices->size();
            p += 3;
            if (p + n * 7 > end || !Triangles(op, n, first, indices)) {
                return false;
            }
            for (uint32_t i = 0; i < n; i++, p += 7) {
                SkinVertex v = {};
                const uint8_t* from[3] = {positions + Be16(p + 1) * 6, normals + Be16(p + 3) * 6,
                                          texCoords + Be16(p + 5) * 4};
                for (int c = 0; c < 3; c++) {
                    v.pos[c] = (int16_t)Be16(from[0] + c * 2);
                    v.nrm[c] = (int16_t)Be16(from[1] + c * 2);
                }
                for (int c = 0; c < 2; c++) {
                    v.st[c] = (int16_t)Be16(from[2] + c * 2);
                }
                v.bone = slots[(p[0] & 63) / 3];  // (a matrix takes three rows)
                vertices->push_back(v);
            }
        }
        ends->push_back((uint32_t)indices->size());
    }
    return true;
}

void Compose(const float world[4][4], const float view[3][4], float out[3][4]) {
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            out[r][i] = view[r][0] * world[i][0] + view[r][1] * world[i][1] + view[r][2] * world[i][2] +
                        view[r][3] * world[i][3];
        }
    }
}

void ComposeBone(const float bone[3][4], const float object[3][4], float out[3][4]) {
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 4; i++) {
            out[r][i] = object[r][0] * bone[0][i] + object[r][1] * bone[1][i] + object[r][2] * bone[2][i] +
                        object[r][3] * (i == 3 ? 1.0f : 0.0f);
        }
    }
}

}  // namespace frontline::render
