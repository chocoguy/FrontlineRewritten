// Guns lying on the ground (weapons/GroundGuns.h).

#include "weapons/GroundGuns.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "ai/SoldierObject.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/VolFiber.h"
#include "frontline/hooks.h"
#include "math/Line.h"
#include "math/Quaternion.h"
#include "player/PlayerObject.h"
#include "render/StaticMesh.h"
#include "script/ObjectCreation.h"
#include "script/ScriptEvents.h"
#include "script/ScriptGameObject.h"
#include "script/ScriptTypes.h"
#include "ui/ShellMenu.h"
#include "weapons/NewGuns.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/RewrittenWeapons.h"
#include "weapons/Slots.h"
#include "weapons/Weapon.h"
#include "world/LevelFile.h"
#include "world/ProximityTrigger.h"
#include "world/Scene.h"
#include "world/WorldObject.h"
#include "world/imports/ImportsInternal.h"

namespace groundguns {
namespace {

// The player's guns: the CRC a pickup of one has, and what it looks like from outside.
// The soldiers' models are in the gun's own space (the barrel is +y, up +z); the disc's
// pickups lie flat already. (Nobody carries a silenced pistol or a Springfield, so those
// look like the nearest gun somebody does. So does the carrot rifle.)
struct Look {
    int type;
    u32 crc;
    const char* model;
    bool flat;
};
const Look kLooks[] = {
    {6, 0xC186CA3C, "ENEMYCOLT45.MSH", false},   {7, 0xBEAA9141, "WALTHERP38.MSH", false},
    {8, 0x36ADF7F0, "ENEMYCOLT45.MSH", false},   {14, 0x8EFB8E12, "ENEMYM1GARAND.MSH", false},
    {15, 0x6E584C98, "KAR98.MSH", false},        {16, 0xADC42548, "ENEMYGEWEHR43.MSH", false},
    {20, 0x392805E6, "ENEMYTHOMPSON.MSH", false}, {21, 0xC662E91E, "MP40.MSH", false},
    {24, 0x6B16E90B, "ENEMYSTG44.MSH", false},   {25, 0x9D0E7C6C, "PlayerBAR.msh", true},
    {29, 0xF45E50D5, "ENEMYSHOTGUN.MSH", false}, {30, 0xA2401755, "Bazooka.msh", true},
    {32, 0x4F79C15B, "EPANZERSCHRECK.MSH", false}, {newguns::kCarrotRifle, 0x08687E5C, "KAR98.MSH", false},
    {newguns::kKar98k, 0x577CB7D2, "KAR98.MSH", false},
};
enum { kNumLooks = sizeof(kLooks) / sizeof(kLooks[0]) };

enum { kMaxGuns = 384, kMaxOffers = 8 };
const float kReach = 1.1f, kReachUp = 1.6f;  // meters from his feet
const float kOfferReach = 1.6f;              // to swap for one
const float kLooking = 0.8f;                 // the cosine of how far off his view it may be
const float kLost = 30.0f;                   // fallen through the world

struct Gun {
    CStaticObject* object;
    CVector3 pos;
    int type;
    int rounds;
    bool flat;
    bool dropped;  // by an enemy: the oldest of these go when there's no room
    bool falling;
    float speed, start;
};
Gun g_guns[kMaxGuns];  // oldest first
int g_count;

struct Placed {
    const BSObject* pickup;
    int id;
    int type;
    CVector3 pos;
};
Placed g_offers[kMaxOffers];
int g_numOffers;

// What Action would take: a gun's or an offer's number, or neither.
int g_nearGun = -1, g_nearOffer = -1;
char g_prompt[128];

const Look* LookOf(int type) {
    for (const Look& look : kLooks) {
        if (look.type == type) {
            return &look;
        }
    }
    return NULL;
}

// The models are shared, and read once a boot.
CStaticMesh* ModelOf(const Look& look) {
    static CStaticMesh* s_meshes[kNumLooks];
    static bool s_tried[kNumLooks];
    const int i = (int)(&look - kLooks);
    if (!s_tried[i]) {
        s_tried[i] = true;
        bool loaded = false;
        int size = 0;
        if (void* data = TLT_LoadFromRepository(look.model, &size, &loaded)) {
            s_meshes[i] = new CStaticMesh;
            s_meshes[i]->Init(data, !loaded);
        } else {
            fprintf(stderr, "[guns] no model %s to lie on the ground\n", look.model);
        }
    }
    return s_meshes[i];
}

void Remove(int i) {
    if (g_guns[i].object != NULL) {
        g_guns[i].object->MarkForDestruction(0);
    }
    g_count--;
    for (; i < g_count; i++) {
        g_guns[i] = g_guns[i + 1];
    }
}

bool MakeRoom() {
    if (g_count < kMaxGuns) {
        return true;
    }
    for (int i = 0; i < g_count; i++) {
        if (g_guns[i].dropped) {
            Remove(i);
            return true;
        }
    }
    return false;
}

Gun* Add(CStaticMesh* mesh, bool flat, const CMatrix& tm, int type, int rounds) {
    if (mesh == NULL || !MakeRoom()) {
        return NULL;
    }
    CStaticObject* object = NativeAddLyingObject(mesh, tm);
    if (object == NULL) {
        return NULL;
    }
    Gun& gun = g_guns[g_count++];
    gun = Gun();
    gun.object = object;
    gun.pos = *(const CVector3*)tm.m[3];
    gun.type = type;
    gun.rounds = rounds;
    gun.flat = flat;
    gun.falling = true;
    gun.start = gun.pos.z;
    return &gun;
}

// Upright, turned by `yaw`.
CMatrix At(const CVector3& pos, float yaw) {
    CMatrix tm;
    tm.BuildRotZ(yaw);
    tm.SetPos(pos);
    return tm;
}

// As a soldier's gun falls (CWeapon::CommitUpdate): down until there's a floor right
// under it, then on its side along the floor.
void Fall(Gun& gun, float dt) {
    CMatrix tm;
    gun.object->GetTMLocalToWorld(tm);
    const CVector3 top(gun.pos.x, gun.pos.y, gun.pos.z + 0.95f);
    const float down = gun.speed * dt + 0.05f;
    CLine3 line;
    line.SetSE(top, CVector3(gun.pos.x, gun.pos.y, gun.pos.z - down));
    CVolFiber probe(line);
    CCollision clsn;
    const IVolume* world = g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
    if (world->TestCollision(probe, clsn, true) == CLSN_NONE) {
        gun.pos.z -= gun.speed * dt;
        gun.speed += 0.005455351f * dt;
        if (gun.start - gun.pos.z > kLost) {
            gun.falling = false;
        }
    } else {
        gun.falling = false;
        gun.pos.z = top.z - clsn.m_fraction * (0.95f + down) + (gun.flat ? 0.005f : 0.035f);
        CVector3 normal(clsn.m_pContacts->m_normal);
        if (normal.z < 0.0f) {
            normal.Scale(normal, -1.0f);
        }
        CVector3 front(*(const CVector3*)tm.m[1]);
        CVector3 side;
        side.Cross(front, normal);
        if (side.Length() < 0.1f) {  // (it stood on its muzzle)
            side.Cross(CVector3(1.0f, 0.0f, 0.0f), normal);
        }
        side.Normalize();
        front.Cross(normal, side);
        front.Normalize();
        tm.SetFront(front);
        if (gun.flat) {
            tm.SetRight(side);
            tm.SetUp(normal);
        } else {
            CVector3 up;
            up.Cross(normal, front);  // right x front
            tm.SetRight(normal);
            tm.SetUp(up);
        }
    }
    tm.SetPos(gun.pos);
    gun.object->SetTMLocalToWorld(tm);
    if (!gun.falling) {
        NativeCheckTriggers(gun.object);  // (the light down there)
    }
}

bool InReach(const CVector3& feet, const CVector3& pos, float reach) {
    const float dx = pos.x - feet.x, dy = pos.y - feet.y, dz = pos.z - feet.z;
    return dx * dx + dy * dy < reach * reach && dz > -kReachUp && dz < kReachUp;
}

// How far `pos` is, less if he's looking at it. `looking`: whether he is.
float Farness(const CPlayerObject* player, const CVector3& pos, bool* looking) {
    CVector3 eye;
    player->GetPosition(eye);
    eye.z += player->m_eyeHeight;
    CVector3 to(pos.x - eye.x, pos.y - eye.y, pos.z - eye.z);
    const float far = to.Length();
    const CVector3& view = player->m_viewDir;
    const float along = far > 0.0f ? (to.x * view.x + to.y * view.y + to.z * view.z) / far : 1.0f;
    *looking = along > kLooking;
    return far * (1.5f - along);
}

const char* NameOf(const CPlayerObject* player, int type) { return NativeWeaponName(player->m_weapons[type]); }

bool Alive(const Placed& offer) {
    return offer.pickup->m_uniqueID == offer.id && offer.pickup->m_trigger != NULL;
}

void DropOffer(int i) { g_offers[i] = g_offers[--g_numOffers]; }

}  // namespace

void LevelStart() {
    for (const Look& look : kLooks) {
        frontline::imports::AllowFile(look.model, 0, 0, "a gun on the ground");
    }
}

void Reset() {
    g_count = 0;
    g_numOffers = 0;
    g_nearGun = g_nearOffer = -1;
    g_prompt[0] = 0;
}

int Count() { return g_count; }

u32 PickupCrc(int type) {
    const Look* look = LookOf(type);
    return look != NULL ? look->crc : 0;
}

bool FromSoldier(CSoldierObject* soldier) {
    BSObject* script = soldier->m_pScriptObject;
    if (!slots::On() || script == NULL || script->m_trigger == NULL || script->m_trigger->m_data == NULL ||
        script->m_trigger->m_data->m_team != 2) {
        return false;
    }
    CPlayerObject* player = g_scene.GetPlayer(0);
    // The one in his hands, or the first he can have been using.
    for (int i = -1; i < SOLDIER_NUM_WEAPONS; i++) {
        CWeapon* weapon = soldier->m_pWeapons[i < 0 ? soldier->m_curWeapon : i];
        if (weapon == NULL) {
            continue;
        }
        if (weapon->m_left) {
            return true;
        }
        int rounds = 0;
        const int type = slots::PlayersGun(weapon->m_weaponType, &rounds);
        if (type < 0 || player->m_weapons[type] == NULL) {
            continue;
        }
        CVector3 body;
        soldier->GetPosition(body);
        CMatrix tm;
        weapon->GetTMLocalToWorld(tm);
        const CVector3 hand(*(const CVector3*)tm.m[3]);
        const CVector3 off(hand.x - body.x, hand.y - body.y, hand.z - body.z);
        if (off.Length() > 3.0f) {  // (it wasn't in his hands)
            tm = At(CVector3(body.x, body.y, body.z + 0.9f), 1.7f * g_count);
        }
        const Look* look = LookOf(type);
        CStaticMesh* mesh = weapon->m_pMesh != NULL ? weapon->m_pMesh : look != NULL ? ModelOf(*look) : NULL;
        Gun* gun = Add(mesh, weapon->m_pMesh == NULL && look->flat, tm, type, rounds);
        if (gun == NULL) {
            return false;
        }
        gun->dropped = true;
        weapon->m_left = true;
        char* const hands[2] = {(char*)"lt_hand", (char*)"rt_hand"};
        for (char* name : hands) {
            const u32 point = soldier->FindAttachPoint(name);
            if (point != (u32)-1 && soldier->m_attached[point] == (void*)weapon) {
                soldier->DetachObject(name);
            }
        }
        slots::Trace("an enemy's %s falls with %d rounds at %.1f %.1f %.1f; %d lie about", NameOf(player, type), rounds,
                     gun->pos.x, gun->pos.y, gun->pos.z, g_count);
        return true;
    }
    return false;
}

void PutDown(CPlayerObject* player, int type, int rounds) {
    const Look* look = LookOf(type);
    CStaticMesh* mesh = look != NULL ? ModelOf(*look) : NULL;
    CVector3 pos;
    player->GetPosition(pos);
    pos.z += 0.7f;
    // In front of him, if there's no wall.
    CVector3 ahead;
    player->GetForward(ahead);
    CLine3 line;
    line.SetSE(pos, CVector3(pos.x + 1.0f * ahead.x, pos.y + 1.0f * ahead.y, pos.z));
    CVolFiber probe(line);
    CCollision clsn;
    if (g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0)->TestCollision(probe, clsn, false) ==
        CLSN_NONE) {
        pos.x += 0.7f * ahead.x;
        pos.y += 0.7f * ahead.y;
    }
    if (Add(mesh, mesh != NULL && look->flat, At(pos, player->m_yaw + 1.2f), type, rounds) != NULL) {
        slots::Trace("puts down %s with %d rounds", NameOf(player, type), rounds);
    }
}

bool IsGunPickup(int crc) {
    if (!slots::On()) {
        return false;
    }
    switch ((u32)crc) {
    case 0x598E4105:  // health
    case 0x72441AA1:
    case 0x10EFEBA2:
    case 0xF7BADDB9:
        return false;
    }
    return slots::IsGun(CPlayerObject::GetWeaponInfoByCRC(crc, NULL, NULL));
}

bool Lay(int crc, int rounds, const CVector3& pos, const CQuaternion& orientation) {
    if (!slots::On()) {
        return false;
    }
    for (const Look& look : kLooks) {
        // (4_1's and D-Day's have CRCs of their own, for their sleeves.)
        const bool other = ((u32)crc == 0x8E32A26E && look.type == 21) || ((u32)crc == 0x87038E92 && look.type == 8) ||
                           ((u32)crc == 0x88AC7990 && look.type == 6) || ((u32)crc == 0xC320DF3B && look.type == 14) ||
                           ((u32)crc == 0xD8541A59 && look.type == 20);
        if (look.crc != (u32)crc && !other) {
            continue;
        }
        if (g_scene.GetPlayer(0)->m_weapons[look.type] == NULL) {
            return false;
        }
        CMatrix tm;
        CQuaternion q = orientation;
        q.GetMatrix(tm);
        tm.SetPos(CVector3(pos.x, pos.y, pos.z + 0.3f));
        return Add(ModelOf(look), look.flat, tm, look.type, rounds) != NULL;
    }
    return false;
}

void Offer(const BSObject* pickup, int type) {
    for (int i = 0; i < g_numOffers; i++) {
        if (g_offers[i].pickup == pickup && g_offers[i].id == pickup->m_uniqueID) {
            return;
        }
    }
    if (g_numOffers == kMaxOffers) {
        DropOffer(0);
    }
    Placed& offer = g_offers[g_numOffers++];
    offer.pickup = pickup;
    offer.id = pickup->m_uniqueID;
    offer.type = type;
    const float* at = pickup->m_trigger->m_data->m_position;
    offer.pos = CVector3(at[0], at[1], at[2]);
}

void Update(CPlayerObject* player) {
    CVector3 feet;
    player->GetPosition(feet);
    const float dt = player->m_dt;
    g_nearGun = g_nearOffer = -1;
    const bool able = !player->m_dead && !player->m_hideWeapon && !player->m_onMG && !player->m_mounting &&
                      !player->m_climbing && !slots::Throwing() && player->m_pScriptObject != NULL;
    float best = 1.0e9f;
    bool bestLooked = false;
    for (int i = 0; i < g_count; i++) {
        Gun& gun = g_guns[i];
        if (gun.falling) {
            Fall(gun, dt);
            continue;
        }
        if (!able || gun.rounds <= 0 || !InReach(feet, gun.pos, kOfferReach)) {
            continue;
        }
        const CWeapon* weapon = player->m_weapons[gun.type]->m_pWeapon;
        const bool carried = player->m_weapons[gun.type]->m_selectable;
        if (carried || slots::Room(player)) {
            if (!InReach(feet, gun.pos, kReach)) {
                continue;
            }
            const int before = weapon->m_clipAmmo + weapon->m_reserveAmmo;
            if (weapon->m_reserveAmmo < weapon->m_pProperties->m_maxAmmo &&
                player->AddAmmoOrWeapon((int)LookOf(gun.type)->crc, gun.rounds, NULL)) {
                const int took = weapon->m_clipAmmo + weapon->m_reserveAmmo - before;
                gun.rounds -= took;
                slots::Trace("%d rounds for %s off the ground at %.1f %.1f, %d left there; he's at %.1f %.1f", took,
                             NameOf(player, gun.type), gun.pos.x, gun.pos.y, gun.rounds, feet.x, feet.y);
                if (!carried) {
                    Remove(i--);
                }
            }
            continue;
        }
        bool looking;
        const float far = Farness(player, gun.pos, &looking);
        if (far < best) {
            best = far;
            bestLooked = looking;
            g_nearGun = i;
        }
    }
    for (int i = 0; i < g_numOffers; i++) {
        const Placed& offer = g_offers[i];
        if (!Alive(offer) || !InReach(feet, offer.pos, kOfferReach)) {
            DropOffer(i--);
            continue;
        }
        if (!able) {
            continue;
        }
        if (player->m_weapons[offer.type]->m_selectable || slots::Room(player)) {
            // Now there's a use for it: as if he had just walked up to it.
            BSObjectTriggerEvent((BSObject*)offer.pickup, 0x71, NULL, NULL, false);
            DropOffer(i--);
            continue;
        }
        bool looking;
        const float far = Farness(player, offer.pos, &looking);
        if (slots::GivesGun(offer.pickup) && far < best) {
            best = far;
            bestLooked = looking;
            g_nearGun = -1;
            g_nearOffer = i;
        }
    }
    g_prompt[0] = 0;
    if (g_nearGun < 0 && g_nearOffer < 0) {
        return;
    }
    if (!bestLooked && NativeHasActivateMessages(player->m_pScriptObject->m_gameObject)) {
        g_nearGun = g_nearOffer = -1;
        return;
    }
    const int type = g_nearGun >= 0 ? g_guns[g_nearGun].type : g_offers[g_nearOffer].type;
    char text[96];
    snprintf(text, sizeof(text), "Press ACTION to Take %s", NameOf(player, type));
    if (NativePromptDevice() != NATIVE_DEVICE_KEYBOARD || !NativeKeyboardPrompt(text, g_prompt, sizeof(g_prompt))) {
        strcpy(g_prompt, text);
    }
}

bool Use(CPlayerObject* player) {
    if (g_nearOffer >= 0) {
        const Placed offer = g_offers[g_nearOffer];
        DropOffer(g_nearOffer);
        g_nearOffer = -1;
        // Its script gives it, and its rounds, now there's room.
        slots::MakeRoom(player, offer.type);
        BSObjectTriggerEvent((BSObject*)offer.pickup, 0x71, NULL, NULL, false);
        return true;
    }
    if (g_nearGun < 0) {
        return false;
    }
    const Gun gun = g_guns[g_nearGun];
    Remove(g_nearGun);
    g_nearGun = -1;
    g_prompt[0] = 0;
    slots::MakeRoom(player, gun.type);
    CPlayerWeaponObject* slot = player->m_weapons[gun.type];
    slot->m_pWeapon->Empty();
    slot->AddAmo(gun.rounds);
    slot->m_selectable = 1;
    slot->DoneReloading();
    return true;
}

const char* Prompt() { return g_prompt[0] != 0 ? g_prompt : NULL; }

}  // namespace groundguns
