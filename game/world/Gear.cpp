// What the American dead leave on the beach: see Gear.h.

#include "world/Gear.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/SoldierObject.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolFiber.h"
#include "math/Line.h"
#include "math/MathFun.h"
#include "math/Matrix.h"
#include "math/Quaternion.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "render/LightVolumeManager.h"
#include "render/StaticMesh.h"
#include "weapons/Weapon.h"
#include "world/Scene.h"
#include "world/WorldObject.h"

namespace gear {
namespace {

const int kMaxItems = 384;       // oldest first out
const float kFarthest = 80.0f;   // a gun is a pixel wide there
const float kGravity = 9.8f / 3600.0f;  // meters a frame, a frame
const float kStraps = 0.05f;
const u32 kFirstDrawId = 0x40000000;    // (the scene's nodes count from 1)

// It falls from one place to another, turning on the way. The places are its middle's.
struct Item {
    CStaticMesh* mesh;
    CLightVolumeManager light;  // his, where he fell
    CVector3 from, to;
    CQuaternion turnedFrom, turned;
    float time, takes;  // frames
};

Item s_items[kMaxItems];
int s_dropped;  // so far; the next one's place is that modulo kMaxItems

float s_time;     // frames, for the development camera

int Count() { return s_dropped < kMaxItems ? s_dropped : kMaxItems; }

const MSHNode& Bounds(const CStaticMesh* mesh) { return *mesh->m_pData->m_nodes; }

// Half its height when turned by `tm`: its box's reach along `normal`.
float HalfHeight(const CStaticMesh* mesh, const CMatrix& tm, const CVector3& normal) {
    const MSHNode& bounds = Bounds(mesh);
    const CVector3 axes[3] = {bounds.m_axisX, bounds.m_axisY, bounds.m_axisZ};
    float reach = 0.0f;
    for (const CVector3& axis : axes) {
        CVector3 a;
        tm.TransformVector(a, axis);
        reach += fabsf(a.x * normal.x + a.y * normal.y + a.z * normal.z);
    }
    return reach;
}

// The ground under `at`, from a meter above it to four below.
bool Ground(const CVector3& at, float* z, CVector3* normal) {
    CLine3 line;
    line.SetSE(CVector3(at.x, at.y, at.z + 1.0f), CVector3(at.x, at.y, at.z - 4.0f));
    CVolFiber probe(line);
    CCollision clsn;
    if (g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0)->TestCollision(probe, clsn, true) == CLSN_NONE ||
        clsn.m_pContacts == NULL) {
        return false;
    }
    *z = at.z + 1.0f - 5.0f * clsn.m_fraction;
    *normal = clsn.m_pContacts->m_normal;
    if (normal->z < 0.0f) {
        normal->Scale(*normal, -1.0f);
    }
    return true;
}

// Lets `mesh` fall from `tm`, to lie `away` meters off: on its side (a gun; `tilt` NULL), or
// with its top `*tilt` radians from upright (a helmet).
void Fall(CSoldierObject* soldier, CStaticMesh* mesh, const CMatrix& tm, float away, const float* tilt) {
    CVector3 middle;
    tm.TransformPoint(middle, Bounds(mesh).m_center);
    const float way = MathFunRandomReal(0.0f, 6.2831853f);
    CVector3 to(middle.x + away * cosf(way), middle.y + away * sinf(way), middle.z);
    float ground;
    CVector3 normal;
    if (!Ground(to, &ground, &normal)) {
        return;
    }
    CMatrix lies;
    lies.BuildRotZ(0.0f);
    CVector3 front(*(const CVector3*)tm.m[1]), side, up;
    side.Cross(front, normal);
    if (side.Length() < 0.1f) {  // (it stood on end)
        side.Cross(CVector3(1.0f, 0.0f, 0.0f), normal);
    }
    side.Normalize();
    front.Cross(normal, side);
    front.Normalize();
    if (tilt == NULL) {
        up.Cross(normal, front);
        lies.SetRight(normal);
        lies.SetFront(front);
        lies.SetUp(up);
    } else {
        const float c = cosf(*tilt), s = sinf(*tilt);
        up = CVector3(c * normal.x + s * front.x, c * normal.y + s * front.y, c * normal.z + s * front.z);
        front = CVector3(c * front.x - s * normal.x, c * front.y - s * normal.y, c * front.z - s * normal.z);
        lies.SetRight(side);
        lies.SetFront(front);
        lies.SetUp(up);
    }
    // (Sand gives. A helmet is round, so tilted it reaches less far down than its box; upright,
    // its straps hang below the rim.)
    to.z = ground + HalfHeight(mesh, lies, normal) - 0.015f;
    if (tilt != NULL) {
        to.z -= 0.25f * HalfHeight(mesh, lies, normal) * fabsf(sinf(*tilt)) + (cosf(*tilt) > 0.0f ? kStraps * cosf(*tilt) : 0.0f);
    }

    Item& item = s_items[s_dropped++ % kMaxItems];
    item.mesh = mesh;
    item.light = soldier->m_lightVolumes;
    item.light.m_blendFrom = NULL;
    item.from = middle;
    item.to = to;
    item.turnedFrom.SetFromMatrix(tm);
    item.turned.SetFromMatrix(lies);
    item.time = 0.0f;
    const float height = middle.z - to.z;
    item.takes = height > 0.05f ? sqrtf(2.0f * height / kGravity) : 6.0f;
    mesh->EnableLighting(true);
}

}  // namespace

void Reset() { s_dropped = 0; }

void Drop(CSoldierObject* soldier, float helmets) {
    CWeapon* weapon = soldier->m_pWeapons[soldier->m_curWeapon];
    char* const hands[2] = {(char*)"rt_hand", (char*)"lt_hand"};
    for (char* name : hands) {
        const u32 point = soldier->FindAttachPoint(name);
        if (weapon == NULL || weapon->m_pMesh == NULL || point == (u32)-1 || soldier->m_attached[point] != (void*)weapon) {
            continue;
        }
        CMatrix tm;
        soldier->GetAttachPointTM(tm, point);
        Fall(soldier, weapon->m_pMesh, tm, MathFunRandomReal(0.1f, 0.5f), NULL);
        soldier->DetachObject(name);
        // (He drops both at once, so whoever has no gun left has had his turn.)
        const u32 head = soldier->FindAttachPoint((char*)"head");
        if (head != (u32)-1 && soldier->m_attachType[head] == SOLDIER_ATTACH_MESH &&
            MathFunRandomReal(0.0f, 1.0f) < helmets) {
            // Upright, on its rim's edge, or on its back like a bowl.
            const float roll = MathFunRandomReal(0.0f, 1.0f);
            const float tilt = roll < 0.45f   ? MathFunRandomReal(0.0f, 0.3f)
                               : roll < 0.75f ? MathFunRandomReal(1.2f, 1.9f)
                                              : MathFunRandomReal(2.7f, 3.4f);
            soldier->GetAttachPointTM(tm, head);
            Fall(soldier, (CStaticMesh*)soldier->m_attached[head], tm, MathFunRandomReal(0.4f, 1.1f), &tilt);
            soldier->m_attached[head] = NULL;
            soldier->m_attachType[head] = SOLDIER_ATTACH_NONE;
        }
        return;
    }
}

void Update(float dt) {
    s_time += dt;
    for (int i = 0; i < Count(); i++) {
        Item& item = s_items[i];
        if (item.time < item.takes) {
            item.time = item.time + dt < item.takes ? item.time + dt : item.takes;
        }
    }
}

void Draw(CDrawContext& ctx) {
    CVector3 eye;
    ctx.m_pCamera->GetPosition(eye);
    CDrawContext local(ctx);
    for (int i = 0; i < Count(); i++) {
        Item& item = s_items[i];
        const float dx = item.to.x - eye.x, dy = item.to.y - eye.y;
        if (dx * dx + dy * dy > kFarthest * kFarthest) {
            continue;
        }
        const float part = item.time / item.takes;
        CQuaternion q;
        q.Slerp(item.turned, item.turnedFrom, part);
        CMatrix tm;
        q.GetMatrix(tm);
        CVector3 off;
        tm.TransformVector(off, Bounds(item.mesh).m_center);
        const CVector3 middle(item.from.x + (item.to.x - item.from.x) * part, item.from.y + (item.to.y - item.from.y) * part,
                              item.from.z + (item.to.z - item.from.z) * part * part);
        tm.SetPos(CVector3(middle.x - off.x, middle.y - off.y, middle.z - off.z));
        local.m_pWorld = &tm;
        local.m_objectId = kFirstDrawId + i;
        local.m_objectSlot = DRAW_SLOT_BODY;
        CStaticMesh::SetLightVolume(item.light.GetVolume());
        item.mesh->Draw(local, 0);
    }
}

bool Camera(float rows[3][3], float position[3]) {
    static const char* const s_look = getenv("FRONTLINE_GEAR_LOOK");
    if (s_look == NULL || s_dropped == 0) {
        return false;
    }
    float meters = 2.5f, above = 35.0f;
    sscanf(s_look, "%f,%f", &meters, &above);
    const int turn = (int)(s_time / 240.0f);
    int back = turn % Count();
    if (strstr(s_look, "helmets") != NULL) {  // (they're the rounder ones)
        for (int i = 0, left = turn; i < 4 * Count(); i++) {
            const MSHNode& bounds = Bounds(s_items[(s_dropped - 1 - i % Count()) % kMaxItems].mesh);
            const float longest = fmaxf(bounds.m_axisX.Length(), fmaxf(bounds.m_axisY.Length(), bounds.m_axisZ.Length()));
            if (longest < 0.3f && left-- == 0) {
                back = i % Count();
                break;
            }
        }
    }
    const Item& item = s_items[(s_dropped - 1 - back) % kMaxItems];
    const float a = 2.4f * turn, up = above * 3.14159265f / 180.0f;
    const CVector3 away(cosf(a) * cosf(up), sinf(a) * cosf(up), sinf(up));
    const CVector3 right(-sinf(a), cosf(a), 0.0f), top(-cosf(a) * sinf(up), -sinf(a) * sinf(up), cosf(up));
    for (int i = 0; i < 3; i++) {
        rows[0][i] = (&right.x)[i];
        rows[1][i] = -(&away.x)[i];
        rows[2][i] = (&top.x)[i];
        position[i] = (&item.to.x)[i] + meters * (&away.x)[i];
    }
    return true;
}

}  // namespace gear
