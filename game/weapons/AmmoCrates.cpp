// Ammo crates (weapons/AmmoCrates.h).

#include "weapons/AmmoCrates.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ai/AIFilter.h"
#include "ai/PathNode.h"
#include "ai/PathNodeList.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolBox.h"
#include "collision/VolFiber.h"
#include "frontline/guns.h"
#include "frontline/hooks.h"
#include "math/Line.h"
#include "player/PlayerObject.h"
#include "player/RegenHealth.h"
#include "render/StaticMesh.h"
#include "script/ObjectCreation.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptObject.h"
#include "ui/UserInterface.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/RewrittenWeapons.h"
#include "weapons/Slots.h"
#include "weapons/Weapon.h"
#include "world/ProximityTrigger.h"
#include "world/Scene.h"
#include "world/WorldObject.h"
#include "world/imports/Imports.h"

namespace crates {
namespace {

const int kModel = 0x7D82A7EA;  // Crate_Wood_Train
const float kHalfLength = 0.549f, kHalfDepth = 0.258f, kHeight = 0.418f;

const float kReach = 1.3f, kReachUp = 1.4f;  // meters from its sides, and its foot, to his feet
const float kLooking = 0.8f;                 // the cosine of how far off his view it may be

struct Crate {
    CStaticObject* object;
    CVector3 pos;
    float yaw;
    bool used;
};
Crate g_crates[NATIVE_MAX_CRATES];
int g_count;
unsigned g_version;  // of the list they were made from; 0: none yet

// Both look alike but for their stickers.
CStaticMesh* g_fresh;
CStaticMesh* g_used;
PropStickers g_paint[2];

int g_near = -1;  // the one in reach
bool g_looking, g_full;
char g_prompt[128];

// The disc's crate with a set of stickers on it.
CStaticMesh* Painted(CStaticMesh* plain, const char* set, PropStickers* paint) {
    CStaticMesh* mesh = new CStaticMesh;
    mesh->m_pData = plain->m_pData;
    unsigned pieces[16];
    int count = 0;
    for (int i = 0; i < plain->m_pData->m_numChunks && count < 16; i++) {
        pieces[count++] = plain->m_pData->m_chunks[i].m_native;
    }
    NativeSticker stickers[PropStickers::MOST];
    const int wanted = NativeStickersNamed(set, stickers, PropStickers::MOST);
    paint->count = 0;
    for (int i = 0; i < wanted; i++) {
        NativeStickerPlace place;
        const u32 made = NativeStickerPlaceOn(stickers[i], NULL, &place)
                             ? NativeStickerPropMesh(stickers[i], &place, pieces, count)
                             : 0;
        if (made != 0) {
            paint->stickers[paint->count] = stickers[i];
            paint->meshes[paint->count++] = made;
        }
    }
    mesh->m_stickers = paint;
    return mesh;
}

// The height of the floor under (x, y), from a little over `z`; `z` if there's none near.
float FloorAt(float x, float y, float z) {
    const float above = 0.6f, below = 2.0f;
    CLine3 line;
    line.SetSE(CVector3(x, y, z + above), CVector3(x, y, z - below));
    CVolFiber probe(line);
    CCollision clsn;
    const IVolume* world = g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    return world->TestCollision(probe, clsn, true) == CLSN_NONE ? z : z + above - clsn.m_fraction * (above + below);
}

// Where one at `at` stands: there, if that's about the floor's height (2_1's dirt lies
// 10 cm over the floor one walks on), else on the floor; on a slope, by its lowest corner.
CVector3 OnFloor(const CVector3& at, float yaw) {
    CVector3 pos(at.x, at.y, FloorAt(at.x, at.y, at.z));
    if (fabsf(pos.z - at.z) < 0.2f) {
        return at;
    }
    const float c = cosf(yaw), s = sinf(yaw), middle = pos.z;
    for (int i = 0; i < 4; i++) {
        const float x = i & 1 ? kHalfLength : -kHalfLength, y = i & 2 ? kHalfDepth : -kHalfDepth;
        const float z = FloorAt(at.x + x * c - y * s, at.y + x * s + y * c, middle);
        if (z < pos.z && z > middle - 0.3f) {  // (else it's a ledge, which it reaches over)
            pos.z = z;
        }
    }
    return pos;
}

// Makes the ones the list has. If the editor changed it, they're all as new: moved, since
// it may hold the game still, and with that the making away with any.
void Make() {
    NativeCrate list[NATIVE_MAX_CRATES];
    unsigned version = 0;
    int count = NativeCrates(list, &version);
    if (version == g_version) {
        return;
    }
    g_version = version;
    g_near = -1;
    for (int i = 0; i < count; i++) {
        const float yaw = list[i].yaw * 0.017453292f;
        const CVector3 pos = OnFloor(CVector3(list[i].at[0], list[i].at[1], list[i].at[2]), yaw);
        CMatrix tm;
        tm.BuildRotZ(yaw);
        tm.SetPos(pos);
        Crate& crate = g_crates[i];
        if (i < g_count) {
            NativeMoveProp(crate.object, tm);
        } else {
            crate.object = NativeAddProp(kModel, tm);
            if (crate.object == NULL) {
                fprintf(stderr, "[guns] no room for an ammo crate, or no model of it\n");
                count = i;
                break;
            }
            g_count = i + 1;
        }
        if (g_fresh == NULL) {
            g_fresh = Painted(crate.object->m_pMesh, "ammo-crate", &g_paint[0]);
            g_used = Painted(crate.object->m_pMesh, "ammo-crate-used", &g_paint[1]);
        }
        crate.object->m_pMesh = g_fresh;
        crate.pos = pos;
        crate.yaw = yaw;
        crate.used = false;
        slots::Trace("an ammo crate at %.2f %.2f %.2f (%.2f in the list)", pos.x, pos.y, pos.z, list[i].at[2]);
    }
    while (g_count > count) {
        CStaticObject* gone = g_crates[--g_count].object;
        CMatrix away;
        away.Ident();
        away.SetPos(CVector3(0.0f, 0.0f, -5000.0f));
        NativeMoveProp(gone, away);
        gone->MarkForDestruction(0);
    }
    for (BSGO_Basic* go = g_pBoxList; go != NULL; go = go->m_pNext) {
        if (NativeIsHealthPack(go->m_object)) {
            MakeRoomFor(go);
        }
    }
}

// How far his feet are from its sides, along the floor.
float Away(const Crate& crate, const CVector3& feet) {
    const float dx = feet.x - crate.pos.x, dy = feet.y - crate.pos.y;
    const float c = cosf(crate.yaw), s = sinf(crate.yaw);
    const float x = fabsf(dx * c + dy * s) - kHalfLength, y = fabsf(dy * c - dx * s) - kHalfDepth;
    return hypotf(x > 0.0f ? x : 0.0f, y > 0.0f ? y : 0.0f);
}

bool LookingAt(const CPlayerObject* player, const Crate& crate) {
    CVector3 eye;
    player->GetPosition(eye);
    eye.z += player->m_eyeHeight;
    const CVector3 to(crate.pos.x - eye.x, crate.pos.y - eye.y, crate.pos.z + 0.5f * kHeight - eye.z);
    const CVector3& view = player->m_viewDir;
    return to.x * view.x + to.y * view.y + to.z * view.z > kLooking * to.Length();
}

// Whether a crate has something for this one: a gun he carries, or a grenade.
bool Takes(const CPlayerObject* player, int type) {
    const CPlayerWeaponObject* slot = player->m_weapons[type];
    if (slot == NULL || slot->m_pWeapon == NULL || type == 0x25 || (slots::IsGun(type) && !slot->m_selectable)) {
        return false;
    }
    const CWeapon* weapon = slot->m_pWeapon;
    return weapon->m_reserveAmmo + (slots::IsGun(type) ? 0 : weapon->m_clipAmmo) < weapon->m_pProperties->m_maxAmmo;
}

// Fills it. A magazine is filled too, but not the one being changed.
void Fill(CPlayerObject* player, int type) {
    CPlayerWeaponObject* slot = player->m_weapons[type];
    CWeapon* weapon = slot->m_pWeapon;
    const int most = weapon->m_pProperties->m_maxAmmo;
    if (!slots::IsGun(type)) {
        const bool none = weapon->m_clipAmmo + weapon->m_reserveAmmo == 0;
        slot->AddAmo(most - weapon->m_clipAmmo - weapon->m_reserveAmmo);
        if (none) {
            slot->DoneReloading();
        }
        return;
    }
    const bool changing = weapon->m_bReloading && type == player->m_curWeapon;
    slot->AddAmo(most);
    if (!changing && weapon->m_clipAmmo < NativeClipSize(weapon)) {
        slot->DoneReloading();
        slot->AddAmo(most);
    }
}

// --- FRONTLINE_CRATE_SPOTS (development) ------------------------------------------------
//
// Better places near the ones in the list, which came from where the disc kept its
// health packs: on desks and bunks too. One is on level floor where soldiers walk, its
// back to a wall as long as itself, clear of props, with room before it.

struct Hit {
    bool any;
    CVector3 at, normal;
    float far;
};

// Where the level's own geometry is hit from `from`, `far` along `dir`.
Hit Ray(const CVector3& from, const CVector3& dir, float far) {
    CLine3 line;
    line.SetSE(from, CVector3(from.x + far * dir.x, from.y + far * dir.y, from.z + far * dir.z));
    CVolFiber probe(line);
    CCollision clsn;
    Hit hit = {};
    const IVolume* world = g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    hit.any = world->TestCollision(probe, clsn, true) != CLSN_NONE;
    if (hit.any) {
        hit.far = clsn.m_fraction * far;
        hit.at = CVector3(from.x + hit.far * dir.x, from.y + hit.far * dir.y, from.z + hit.far * dir.z);
        hit.normal = CVector3(clsn.m_pContacts->m_normal);
        if (hit.normal.x * dir.x + hit.normal.y * dir.y + hit.normal.z * dir.z > 0.0f) {
            hit.normal.Scale(hit.normal, -1.0f);
        }
    }
    return hit;
}

const CVector3 kDown(0.0f, 0.0f, -1.0f);

struct AnyBut : dwi::IVisitor<ISceneNode> {
    bool found = false;
    virtual bool Visit(ISceneNode& node) {
        CStaticObject* prop = node.AsStaticObject();
        for (int i = 0; prop != NULL && i < g_count; i++) {
            if (g_crates[i].object == prop) {
                return false;
            }
        }
        found = found || prop != NULL;
        return found;
    }
};

bool PropsAt(const CVector3& pos, const CVector3& out, float around) {
    CVolBox box;
    box.m_halfSize[0] = kHalfLength + around;
    box.m_halfSize[1] = kHalfDepth + around;
    box.m_halfSize[2] = 0.6f;
    box.SetBasis(CVector3(-out.y, out.x, 0.0f), CVector3(out.x, out.y, 0.0f), CVector3(0.0f, 0.0f, 1.0f));
    box.SetCenter(CVector3(pos.x, pos.y, pos.z + 0.7f));
    AnyBut visitor;
    g_scene.VisitAllNodesInVolume(visitor, box, (ISceneNode::EVolumeType)0, true);
    return visitor.found;
}

bool Walkable(const CVector3& floor, float slack) {
    const CPathNodeList* nodes = CPathNodeList::s_pnlCurrent;
    float best = 1.0e9f, z = floor.z;
    for (int i = 0; nodes != NULL && i < nodes->m_numNodes; i++) {
        const float* p = nodes->m_nodes[i].m_pos;
        const float dx = p[0] - floor.x, dy = p[1] - floor.y, dz = p[2] - floor.z;
        const float far = dx * dx + dy * dy + 4.0f * dz * dz;
        if (far < best) {
            best = far;
            z = p[2];
        }
    }
    return best > 100.0f || fabsf(z - floor.z) < slack;
}

// Whether one can stand at `pos` with its front to `out` and its back to a wall.
int g_why[8];  // what a place lacked: floor, back, front, sides, clear of props, soldiers walk there; seen, level

bool Fits(const CVector3& pos, const CVector3& out, bool wall, int rough) {
    const float room = rough == 2 ? 1.1f : 2.2f;
    const CVector3 along(-out.y, out.x, 0.0f), back(-out.x, -out.y, 0.0f);
    for (int i = 0; i < 9; i++) {
        const float a = (float)(i % 3 - 1) * kHalfLength, b = (float)(i / 3 - 1) * kHalfDepth;
        const CVector3 top(pos.x + a * along.x + b * out.x, pos.y + a * along.y + b * out.y, pos.z + 1.4f);
        const Hit floor = Ray(top, kDown, 1.6f);
        if (!floor.any || fabsf(floor.at.z - pos.z) > (rough ? 0.16f : 0.05f)) {
            g_why[0]++;
            return false;
        }
    }
    for (int i = -1; i <= 1; i++) {
        const CVector3 from(pos.x + i * 0.5f * along.x, pos.y + i * 0.5f * along.y, pos.z + 0.35f);
        const Hit behind = Ray(from, back, 0.7f);
        if (wall ? !behind.any || fabsf(behind.far - kHalfDepth - 0.04f) > (rough ? 0.15f : 0.06f) : behind.any) {
            g_why[1]++;
            return false;
        }
        if (Ray(from, out, room).any || Ray(CVector3(from.x, from.y, from.z + 0.8f), out, room).any) {
            g_why[2]++;
            return false;
        }
    }
    const CVector3 middle(pos.x, pos.y, pos.z + 0.35f);
    if (Ray(middle, along, rough == 2 ? 0.6f : 0.9f).any || Ray(middle, CVector3(-along.x, -along.y, 0.0f), rough == 2 ? 0.6f : 0.9f).any) {
        g_why[3]++;
        return false;
    }
    static const bool s_onTrains = atoi(getenv("FRONTLINE_CRATE_SPOTS")) == 2;  // (they're props themselves)
    if (!s_onTrains && PropsAt(pos, out, rough == 2 ? 0.05f : 0.3f)) {
        g_why[4]++;
        return false;
    }
    if (!Walkable(pos, rough != 0 ? 1.5f : 0.45f)) {
        g_why[5]++;
        return false;
    }
    return true;
}

// `rough`: 1 outdoors, over small bumps; 2 in a tight place, as a train. Marks the ones it finds a place for.
void SurveySome(int rough, bool* placed) {
    for (int c = 0; c < g_count; c++) {
        if (placed[c]) {
            continue;
        }
        memset(g_why, 0, sizeof(g_why));
        const CVector3 at = g_crates[c].pos;
        const CVector3 eye(at.x, at.y, at.z + 0.9f);
        float best[2] = {1.0e9f, 1.0e9f}, yaw[2] = {};
        CVector3 spot[2];
        for (int i = -20; i <= 20; i++) {
            for (int j = -20; j <= 20; j++) {
                const float dx = 0.35f * i, dy = 0.35f * j, far = hypotf(dx, dy);
                const Hit floor = Ray(CVector3(at.x + dx, at.y + dy, at.z + 0.9f), kDown, 3.0f);
                if (far > 7.0f || !floor.any || floor.normal.z < (rough ? 0.9f : 0.97f)) {
                    g_why[7]++;
                    continue;
                }
                const CVector3 here(floor.at.x, floor.at.y, floor.at.z + 0.5f);
                CVector3 seen(here.x - eye.x, here.y - eye.y, here.z - eye.z);
                const float away = seen.Length();
                seen.Normalize();
                if (away > 0.1f && Ray(eye, seen, away).any) {
                    g_why[6]++;
                    continue;
                }
                for (int d = 0; d < 16; d++) {
                    const float turn = 0.39269908f * d;
                    const CVector3 dir(cosf(turn), sinf(turn), 0.0f);
                    const Hit wall = Ray(here, dir, 1.0f);
                    if (wall.any && fabsf(wall.normal.z) < 0.1f &&
                        -(wall.normal.x * dir.x + wall.normal.y * dir.y) > 0.97f && far < best[0]) {
                        CVector3 out(wall.normal.x, wall.normal.y, 0.0f);
                        out.Normalize();
                        const float off = kHalfDepth + 0.04f;
                        const CVector3 pos(wall.at.x + off * out.x, wall.at.y + off * out.y, floor.at.z);
                        if (Fits(pos, out, true, rough)) {
                            best[0] = far;
                            spot[0] = pos;
                            yaw[0] = atan2f(out.x, -out.y);  // (its front is -y)
                        }
                    } else if (!wall.any && d % 4 == 0 && far < best[1] && Fits(floor.at, dir, false, rough)) {
                        best[1] = far;
                        spot[1] = floor.at;
                        yaw[1] = atan2f(dir.x, -dir.y);
                    }
                }
            }
        }
        for (int k = 0; k < 2; k++) {
            if (best[k] < 1.0e8f) {
                fprintf(stderr, "[crate spots] %d %s%s %.2f %.2f %.2f yaw %.0f, %.1f m off\n", c, k == 0 ? "wall" : "open", rough == 2 ? " tight" : rough ? " rough" : "",
                        spot[k].x, spot[k].y, spot[k].z, yaw[k] * 57.29578f, best[k]);
                placed[c] = true;
            }
        }
        if (rough == 2 && !placed[c]) {
            fprintf(stderr, "[crate spots] %d nowhere: floor %d, back %d, front %d, sides %d, props %d, walkable %d; %d unseen, %d not level\n", c,
                    g_why[0], g_why[1], g_why[2], g_why[3], g_why[4], g_why[5], g_why[6], g_why[7]);
        }
    }
}

void Survey() {
    bool placed[NATIVE_MAX_CRATES] = {};
    for (int rough = 0; rough < 3; rough++) {
        SurveySome(rough, placed);
    }
}

}  // namespace

void LevelStart() {
    NativeImport im = {};
    im.kind = NATIVE_IMPORT_PROP;
    im.fromMission = 4;
    im.fromStage = 2;
    im.weaponType = -1;
    im.crc = (u32)kModel;
    frontline::imports::AddImport(im);
}

// Whether a prop, but for the pack itself, is where `half` around `floor` would be.
static bool TakenAt(const CVector3& floor, float half, const ISceneNode* pack) {
    struct Others : dwi::IVisitor<ISceneNode> {
        const ISceneNode* pack;
        bool found = false;
        virtual bool Visit(ISceneNode& node) {
            found = found || (&node != pack && node.AsStaticObject() != NULL);
            return found;
        }
    } others;
    others.pack = pack;
    CVolBox box;
    box.m_halfSize[0] = box.m_halfSize[1] = 0.8f * half;
    box.m_halfSize[2] = 0.15f;
    box.SetBasis(CVector3(1.0f, 0.0f, 0.0f), CVector3(0.0f, 1.0f, 0.0f), CVector3(0.0f, 0.0f, 1.0f));
    box.SetCenter(CVector3(floor.x, floor.y, floor.z + 0.25f));
    g_scene.VisitAllNodesInVolume(others, box, (ISceneNode::EVolumeType)0, true);
    return others.found;
}

void MakeRoomFor(BSGO_Basic* pack) {
    CStaticObject* object = pack->GetSceneNode() != NULL ? pack->GetSceneNode()->AsStaticObject() : NULL;
    if (object == NULL) {
        return;
    }
    const CVolBox* box = (const CVolBox*)object->GetWorldBoundingVolume((ISceneNode::EVolumeType)3);
    CVector3 low, high;
    box->GetExtents(low, high);
    const float half = 0.5f * hypotf(high.x - low.x, high.y - low.y);  // however it's turned
    const CVector3 middle(0.5f * (low.x + high.x), 0.5f * (low.y + high.y), low.z);
    for (int i = 0; i < g_count; i++) {
        const Crate& crate = g_crates[i];
        const float up = low.z - crate.pos.z;
        if (Away(crate, middle) > half || up > 1.2f || up < -0.5f) {
            continue;
        }
        // Straight out from where it lies, to the crate's front, its ends or its back: the first
        // with a floor like its own, and nothing there or between. (Two may lie in one crate.)
        const float c = cosf(crate.yaw), s = sinf(crate.yaw), beside = half + 0.15f;
        const CVector3 off(middle.x - crate.pos.x, middle.y - crate.pos.y, 0.0f);
        const float ways[4][3] = {{s, -c, kHalfDepth}, {c, s, kHalfLength}, {-c, -s, kHalfLength}, {-s, c, kHalfDepth}};
        for (const auto& way : ways) {
            const CVector3 out(way[0], way[1], 0.0f);
            const float far = way[2] + beside;
            const float along = off.y * out.x - off.x * out.y;
            const CVector3 from(crate.pos.x - along * out.y, crate.pos.y + along * out.x, crate.pos.z);
            const CVector3 top(from.x, from.y, from.z + kHeight + 0.1f);
            const CVector3 at(from.x + far * out.x, from.y + far * out.y, from.z);
            const float floor = FloorAt(at.x, at.y, crate.pos.z);
            if (Ray(top, out, far + half + 0.3f).any || fabsf(floor - crate.pos.z) > 0.3f ||
                TakenAt(CVector3(at.x, at.y, floor), half, pack->GetSceneNode())) {
                continue;
            }
            CMatrix tm;
            object->GetTMLocalToWorld(tm);
            CVector3 pos;
            object->GetPosition(pos);
            tm.SetPos(CVector3(pos.x + at.x - middle.x, pos.y + at.y - middle.y, pos.z + floor - low.z));
            NativeMoveProp(object, tm);
            slots::Trace("a health pack at %.2f %.2f %.2f makes room for a crate: now %.2f %.2f %.2f", middle.x, middle.y,
                         low.z, at.x, at.y, floor);
            return;
        }
        slots::Trace("a health pack at %.2f %.2f %.2f is in a crate, with no room beside it", middle.x, middle.y, low.z);
        return;
    }
}

void Reset() {
    g_count = 0;
    g_version = 0;
    g_near = -1;
    g_prompt[0] = 0;
}

void Update(CPlayerObject* player) {
    Make();
    static const char* const s_survey = getenv("FRONTLINE_CRATE_SPOTS");
    static float s_time;
    s_time += player->m_dt;
    if (s_survey != NULL && s_time > 300.0f && s_time - player->m_dt <= 300.0f) {
        Survey();  // (the scripts have made their props by now)
    }
    g_near = -1;
    g_prompt[0] = 0;
    if (player->m_dead || player->m_hideWeapon || player->m_onMG || player->m_mounting || player->m_climbing ||
        slots::Throwing() || player->m_pScriptObject == NULL) {
        return;
    }
    CVector3 feet;
    player->GetPosition(feet);
    float best = kReach;
    for (int i = 0; i < g_count; i++) {
        const float up = feet.z - g_crates[i].pos.z, away = Away(g_crates[i], feet);
        if (!g_crates[i].used && away < best && up > -kReachUp && up < kReachUp) {
            best = away;
            g_near = i;
        }
    }
    if (g_near < 0) {
        return;
    }
    g_looking = LookingAt(player, g_crates[g_near]);
    if (!g_looking && NativeHasActivateMessages(player->m_pScriptObject->m_gameObject)) {
        g_near = -1;  // (a door comes first)
        return;
    }
    g_full = true;
    for (int type = 0; type < CPlayerObject::NUM_WEAPONS; type++) {
        g_full = g_full && !Takes(player, type);
    }
    const char* text = g_full ? "Ammo Is Full" : "Press ACTION to Refill Ammo";
    if (g_full || NativePromptDevice() != NATIVE_DEVICE_KEYBOARD ||
        !NativeKeyboardPrompt(text, g_prompt, sizeof(g_prompt))) {
        strcpy(g_prompt, text);
    }
}

void EditorChanged() {
    if (g_version != 0) {
        Make();
    }
}

bool Aimed(const CVector3& from, const CVector3& dir, float at[3], float* yaw) {
    const Hit hit = Ray(from, dir, 40.0f);
    if (!hit.any) {
        return false;
    }
    CVector3 pos = hit.at, out(-dir.x, -dir.y, 0.0f);
    if (fabsf(hit.normal.z) < 0.5f) {
        out = CVector3(hit.normal.x, hit.normal.y, 0.0f);
        out.Normalize();
        const float off = kHalfDepth + 0.04f;
        const Hit floor = Ray(CVector3(pos.x + off * out.x, pos.y + off * out.y, pos.z), kDown, 4.0f);
        if (!floor.any) {
            return false;
        }
        pos = floor.at;
    }
    at[0] = pos.x;
    at[1] = pos.y;
    at[2] = pos.z;
    *yaw = atan2f(out.x, -out.y) * 57.29578f;
    return true;
}

const char* Prompt(bool* looking) {
    *looking = g_near >= 0 && g_looking;
    return g_near >= 0 ? g_prompt : NULL;
}

bool Use(CPlayerObject* player) {
    if (g_near < 0 || g_full) {
        return false;
    }
    Crate& crate = g_crates[g_near];
    crate.used = true;
    crate.object->m_pMesh = g_used;
    g_near = -1;
    g_prompt[0] = 0;
    for (int type = 0; type < CPlayerObject::NUM_WEAPONS; type++) {
        if (Takes(player, type)) {
            Fill(player, type);
            const CWeapon* weapon = player->m_weapons[type]->m_pWeapon;
            slots::Trace("the crate fills %s: %d + %d", player->m_weapons[type]->m_name, weapon->m_clipAmmo,
                         weapon->m_reserveAmmo);
        }
    }
    enum { kPicksUp = 0xA2, kAmmoSound = 9 };  // (as CPlayerObject::AddAmmoOrWeapon)
    player->TriggerScriptEvent(kPicksUp, ADDR_TO_PTR(void, kAmmoSound), false);
    return true;
}

}  // namespace crates
