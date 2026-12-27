// Dark marks where shells burst on the ground: see ScorchMarks.h.

#include "render/ScorchMarks.h"

#include <math.h>

#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolBox.h"
#include "collision/VolFiber.h"
#include "frontline/scene.h"
#include "math/Line.h"
#include "math/MathFun.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "world/Compartment.h"
#include "world/Scene.h"
#include "world/WorldObject.h"

namespace scorch {
namespace {

const int kMaxMarks = 64;
const int kMaxChunks = 48;  // pieces of the level under one mark

// How far above and below the ground a mark reaches, and how far off it's still seen.
const float kHalfHeight = 0.9f;
const float kFarthest = 110.0f;
// Shells land on the same places again and again: this many marks overlap there at most.
const float kSamePlace = 2.2f;
const int kMostAtOne = 3;
const float kStrength = 0.5f;

struct Mark {
    CVolBox box;
    NativeShadow place;
    int numChunks;
    const CPTChunk* chunks[kMaxChunks];
    unsigned age;  // the number of the blast that made it
};

Mark s_marks[kMaxMarks];
int s_numMarks;
unsigned s_blasts;

void Found(const CPTChunk& chunk, void* to) {
    Mark& mark = *(Mark*)to;
    if (mark.numChunks < kMaxChunks) {
        mark.chunks[mark.numChunks++] = &chunk;
    }
}

float FlatDistance(const CVector3& a, const CVector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return sqrtf(dx * dx + dy * dy);
}

// Where the next one goes: the oldest where there are enough already, or the oldest of all
// when there's no room.
Mark& Next(const CVector3& at) {
    int here = 0, oldestHere = -1, oldest = 0;
    for (int i = 0; i < s_numMarks; i++) {
        if (FlatDistance(s_marks[i].box.m_center, at) < kSamePlace) {
            here++;
            oldestHere = oldestHere < 0 || s_marks[i].age < s_marks[oldestHere].age ? i : oldestHere;
        }
        oldest = s_marks[i].age < s_marks[oldest].age ? i : oldest;
    }
    if (here >= kMostAtOne) {
        return s_marks[oldestHere];
    }
    return s_numMarks < kMaxMarks ? s_marks[s_numMarks++] : s_marks[oldest];
}

}  // namespace

void Reset() {
    s_numMarks = 0;
    s_blasts = 0;
}

void Add(const CVector3& center, float radius) {
    // Not right on top of the last one there.
    const float turn = MathFunRandomReal(0.0f, 6.2831853f), off = MathFunRandomReal(0.0f, 0.5f * radius);
    CVector3 at(center.x + off * cosf(turn), center.y + off * sinf(turn), center.z);
    CLine3 line;
    line.SetSE(CVector3(at.x, at.y, at.z + 1.0f), CVector3(at.x, at.y, at.z - 1.5f));
    CVolFiber probe(line);
    CCollision clsn;
    if (g_scene.m_world == NULL ||
        g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0)->TestCollision(probe, clsn, true) == CLSN_NONE) {
        return;
    }
    at.z = at.z + 1.0f - 2.5f * clsn.m_fraction;

    Mark& mark = Next(at);
    mark.age = ++s_blasts;
    const float yaw = MathFunRandomReal(0.0f, 6.2831853f);
    const float c = cosf(yaw), s = sinf(yaw);
    mark.box.SetBasis(CVector3(c, s, 0.0f), CVector3(-s, c, 0.0f), CVector3(0.0f, 0.0f, 1.0f));
    mark.box.SetCenter(at);
    mark.box.SetWidth(2.0f * radius);
    mark.box.SetDepth(2.0f * radius);
    mark.box.SetHeight(2.0f * kHalfHeight);
    NativeShadow& p = mark.place;
    const float across = 0.5f / radius, down = 0.5f / kHalfHeight;
    p.across[0][0] = c * across;
    p.across[0][1] = s * across;
    p.across[0][2] = 0.0f;
    p.across[0][3] = 0.5f - (at.x * c + at.y * s) * across;
    p.across[1][0] = -s * across;
    p.across[1][1] = c * across;
    p.across[1][2] = 0.0f;
    p.across[1][3] = 0.5f - (at.y * c - at.x * s) * across;
    p.down[0] = p.down[1] = 0.0f;
    p.down[2] = down;
    p.down[3] = 0.5f - at.z * down;
    p.fade = kStrength * MathFunRandomReal(0.85f, 1.0f);
    p.scorch = MathFunRandomReal(1.0f, 64.0f);
    mark.numChunks = 0;
    g_scene.m_world->ChunksIn(mark.box, Found, &mark);
}

void Draw(CDrawContext& ctx) {
    CVector3 eye;
    ctx.m_pCamera->GetPosition(eye);
    for (int i = 0; i < s_numMarks; i++) {
        if (s_marks[i].numChunks != 0 && FlatDistance(s_marks[i].box.m_center, eye) < kFarthest &&
            s_marks[i].box.TestVisibility(ctx)) {
            CCompartment::DrawMark(i);
        }
    }
}

void Link(int i) {
    const Mark& mark = s_marks[i];
    NativeShadowAdd(&mark.place);
    for (int k = 0; k < mark.numChunks; k++) {
        const CPTChunk& chunk = *mark.chunks[k];
        const CCPTMatBin* material = chunk.m_material;
        NativeShadowChunk(chunk.m_native, material->m_shape != NULL ? &material->m_texture : NULL,
                          !(material->m_flags & CPTMAT_TWO_SIDED));
    }
}

}  // namespace scorch
