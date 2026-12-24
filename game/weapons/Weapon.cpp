// CWeapon: held guns and throwables.
#include "weapons/Weapon.h"
#include <stdlib.h>
#include <string.h>
#include "audio/Placement.h"
#include "world/imports/Imports.h"
#include "ai/enhanced/EnhancedAI.h"
#include "frontline/hooks.h"
#include "render/Lighting.h"
#include "weapons/RewrittenWeapons.h"
#include "weapons/BulletFactory.h"
#include "weapons/Bullet.h"
#include "weapons/ThrownBullet.h"
#include "weapons/WeaponFactory.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "collision/Volume.h"
#include "math/Line.h"
#include "collision/VolFiber.h"
#include "math/Matrix.h"
#include "world/Scene.h"
#include "render/DrawContext.h"
#include "world/WorldObject.h"
#include "player/PlayerObject.h"
#include "world/HierObject.h"
#include "world/ProximityTrigger.h"
#include "script/BuiltIns.h"
#include "audio/Sound.h"
#include "audio/SoundTable.h"
#include "math/MathFun.h"
#include "core/Main.h"
#include "ui/ShellMenu.h"
#include "frontline/scene.h"

// The basis axis perpendicular to `v` (rotation axis for the spread).
static inline void Perpendicular(const CVector3& v, CVector3& out) {
    if ((float)fabs(v.z) < (float)fabs(v.x)) {
        CVector3 z(0.0f, 0.0f, 1.0f);
        out.x = v.y * z.z - v.z * z.y;
        out.y = v.z * z.x - v.x * z.z;
        out.z = v.x * z.y - v.y * z.x;
    } else {
        CVector3 x(1.0f, 0.0f, 0.0f);
        out.x = x.y * v.z - x.z * v.y;
        out.y = x.z * v.x - x.x * v.z;
        out.z = x.x * v.y - x.y * v.x;
    }
}

static inline void Cross(CVector3& out, const CVector3& a, const CVector3& b) {
    out.x = a.y * b.z - a.z * b.y;
    out.y = a.z * b.x - a.x * b.z;
    out.z = a.x * b.y - a.y * b.x;
}

CWeapon* CWeapon::AsWeaponObject() {
    return this;
}

void CWeapon::GetPosition(CVector3& v) const {
    v = m_aimOrigin;
}

int CWeapon::Init() {
    return CStaticObject::Init();
}

// The flash shows for m_flashDuration, then turns off.
int CWeapon::GetMuzzleFlashStatus() const {
    return m_muzzleFlash;
}

bool CWeapon::DrawShot(const CDrawContext& ctx, const CMatrix& muzzle) const {
    if (!NativeFlashOurs(m_weaponType)) {
        return false;
    }
    if (IsShotFresh() && !ctx.m_keyLight) {
        const f32(*m)[4] = muzzle.m;
        const NativeShot shot = {m_weaponType, {m[3][0], m[3][1], m[3][2]}, {m[1][0], m[1][1], m[1][2]}, m_shotAge, m_shot};
        NativeShotAdd(&shot);
    }
    return true;
}

void CWeapon::SetInfiniteAmo(bool infinite) {
    m_infiniteAmmo = infinite;
}

bool CWeapon::CanCook() const {
    return g_pBulletFactory->CanBulletTypeCook(m_pProperties->m_isProjectile != 0, m_pProperties->m_bulletType);
}

int CWeapon::GetWeaponSoundType() const {
    return m_pProperties->m_soundType;
}

float CWeapon::GetBulletSpeed() const {
    return m_pProperties->m_speed *
           g_pBulletFactory->GetBulletWeight(m_pProperties->m_isProjectile != 0, m_pProperties->m_bulletType);
}

// Clamped distance for the shot sound (8.8 fixed point).
static inline int SoundDistance(const CVector3& d) {
    int dist = (int)d.Length() << 8;
    if (dist > 0x7FFD) {
        dist = 0x7FFD;
    }
    return dist;
}

// Rewritten: the game placed only thrown weapons' and tank guns' shots, so every
// other enemy gun was heard in the middle at full volume, however far off. Now
// they're where they are, in single player. FRONTLINE_ENEMY_GUNS=middle: as it was.
static bool PlaceGuns() {
    static const char* s_env = getenv("FRONTLINE_ENEMY_GUNS");
    static const bool s_on = s_env == NULL || strcmp(s_env, "middle") != 0;
    return s_on && !g_bInMultiplayerMode;
}

// Such a gun's distance for its sound (1/256 m).
static int GunDistance(const CVector3& d) {
    const int units = (int)(frontline::placement::GunDistance(d.Length()) * 256.0f);
    return units < 0x7FFD ? units : 0x7FFD;
}

// One shot: m_numPellets bullets along m_aimDir from m_aimOrigin, each
// turned by a random spread. The player's grenades and rockets go 20
// degrees up instead; the AI lobs them at 30 degrees. Then the shot sound
// (tank guns use the scripted tank sound) and AI noise.
void CWeapon::FireBullet() {
    CBullet* bullet = NULL;
    CPlayerObject* player = NULL;
    for (int i = 0; i < m_pProperties->m_numPellets; i++) {
        CVector3 dir(m_aimDir);
        CVector3 origin(m_aimOrigin);
        CVector3 axis;
        Perpendicular(dir, axis);
        CMatrix m;
        // Rewritten's Unfair AI: enemy shots go where they are aimed.
        float spread = NativeAIOn() && NativeAIPerfectShot(m_pHolder) ? 0.0f : m_pProperties->m_spread;
        // Rewritten's weapons: a tighter shotgun (weapons/RewrittenWeapons.h).
        spread = NativeWeaponSpread(this, spread);
        m.BuildRot(axis, MathFunRandomReal(spread, -spread));
        m.Rotate(m_aimDir, MathFunRandomReal(0.0f, 3.1415927f));
        player = m_pHolder->AsPlayerObject();
        if (player != NULL) {
            m_pHolder->TriggerScriptEvent(0x18, NULL, false);
            if (m_pProperties->m_isProjectile == 0 &&
                (m_pProperties->m_bulletType == 4 || m_pProperties->m_bulletType == 3)) {
                CVector3 z(0.0f, 0.0f, 1.0f);
                CVector3 side;
                CVector3 up;
                CVector3 pitch;
                Cross(side, dir, z);
                Cross(up, side, dir);
                Cross(pitch, dir, up);
                m.BuildRot(pitch, 0.3490656f);
            }
        }
        m.TransformVector(dir, m_aimDir);
        if (m_pHolder != player && m_pProperties->m_isProjectile == 0 &&
            (m_pProperties->m_bulletType == 4 || m_pProperties->m_bulletType == 3)) {
            dir.z = 0.0f;
            // Rewritten's AI may lob at 45 or throw flat at 20 degrees.
            dir.z = (NativeAIOn() ? NativeAIGrenadeLaunchTan(m_pHolder) : 0.577f) * dir.Length();
        }
        bullet = g_pBulletFactory->CreateBullet(m_pProperties->m_bulletType, m_pProperties->m_isProjectile != 0,
                                                origin, dir, m_pProperties->m_speed * m_speedScale,
                                                (EClsnId)m_clsnId, m_power, m_pHolder);
        if (bullet == NULL) {
            m_refireTime += (float)NativeRefireRate(this);
            return;
        }
        if (m_pProperties->m_isProjectile == 0) {
            CThrownBullet* thrown = bullet->AsThrown();
            if (m_fuse >= 0.0) {
                thrown->SetDetonationTime(m_fuse);
            }
            if ((m_weaponType >= 0x1E && m_weaponType <= 0x20) || m_weaponType == 0x2C) {
                StartShot();  // a launcher's or a tank's (its holder sets m_muzzleFlash)
            }
        } else {
            StartFlash();
        }
    }
    if (!g_cheats.field_0x1) {
        m_clipAmmo--;
    }
    if (NativeFlashLights() && m_muzzleFlash && m_pMuzzleFlash != NULL) {
        NativeMuzzleFlashLight(m_aimOrigin, m_aimDir, player != NULL);
    }
    m_fired = true;

    int sound[8];
    sound[3] = 0;
    sound[4] = 0;
    sound[5] = 0;
    sound[6] = 0;
    int soundType = m_pProperties->m_soundType;
    CVector3 shooter, round;
    bool placed = false;
    bool tankGun = m_weaponType == 0x2C || (u32)(m_weaponType - 0x1F) <= 1 || m_weaponType == 0x1E;
    if (m_pHolder != NULL && m_pHolder->AsHierObject() != NULL &&
        ((CStaticObject*)m_pHolder->AsHierObject())->AsHierTankObject() != NULL && tankGun) {
        CSoundTable::SSoundParms parms;
        if (g_soundMapSingleton.GetSoundEvent(0x207, -1, 0x3B, &parms)) {
            CVector3 pos;
            m_pHolder->GetPosition(pos);
            PlayScriptedSound(m_pHolder, pos, parms, -1, NULL, true);
        }
    } else {
        if (m_pHolder->AsPlayerObject() != NULL) {
            sound[3] = 0;
            sound[4] = 0;
            sound[5] = 0;
            sound[6] = 0;
        } else if (m_pProperties->m_isProjectile == 0 || tankGun || PlaceGuns()) {
            // Heard from the shooter and from the round.
            CPlayerObject* listener = g_scene.GetPlayer(0);
            CVector3 pos;
            const bool gun = m_pProperties->m_isProjectile != 0 && !tankGun;
            if (gun) {
                pos = m_aimOrigin;  // the muzzle
            } else {
                m_pHolder->GetPosition(pos);
            }
            sound[3] = GetAzimuth(pos, listener);
            shooter = pos;
            CVector3 ear;
            listener->GetPosition(ear);
            pos.x -= ear.x;
            pos.y -= ear.y;
            pos.z -= ear.z;
            sound[5] = gun ? GunDistance(pos) : SoundDistance(pos);
            bullet->GetPosition(pos);
            sound[4] = GetAzimuth(pos, listener);
            round = pos;
            placed = true;
            pos.x -= ear.x;
            pos.y -= ear.y;
            pos.z -= ear.z;
            sound[6] = gun ? GunDistance(pos) : SoundDistance(pos);
        }
        sound[0] = 1;
        sound[1] = soundType;
        sound[2] = 1;
        sound[7] = m_clipAmmo;
        int stop = 9;
        // Rewritten: a gun imported from another stage sounds as it does there.
        int route = frontline::imports::GunRoute(m_weaponType, m_pProperties->m_crc);
        frontline::imports::RouteNextSound(route);
        AEMS_SendEvent(&stop);
        frontline::imports::RouteNextSound(route);
        if (placed) {
            // (A mounted gun, or its slit, stands right in front of the muzzle.)
            const bool gun = m_pProperties->m_isProjectile != 0 && !tankGun;
            frontline::placement::How how(gun ? 0.0f : 1.4f, m_pHolder, true);
            how.clear = gun ? 1.0f : how.clear;
            frontline::placement::PlaceNext(shooter, g_scene.GetPlayer(0), how);
            frontline::placement::PlaceNext(round, g_scene.GetPlayer(0));
        }
        AEMS_SendEvent(sound);
    }
    // The player's grenade without a cooked fuse: the pin sound.
    if (m_pHolder->AsPlayerObject() != NULL && m_pProperties->m_bulletType == 3 &&
        m_pProperties->m_isProjectile == 0 && m_fuse < 0.0f) {
        sound[0] = 1;
        sound[1] = 0x18;
        sound[2] = 1;
        sound[7] = m_clipAmmo;
        sound[5] = 0;
        sound[6] = 0;
        sound[3] = 0;
        sound[4] = 0;
        AEMS_SendEvent(sound);
    }
    MakeNoise(m_pHolder, 0x34, m_pProperties->m_noise, 10);
    // Rewritten's player guns: their own rates, and a semi-automatic's pull
    // is spent.
    NativeWeaponFired(this);
    m_refireTime += (float)NativeRefireRate(this);
}

// Refill the clip from the reserve (all of it with infinite ammo), to `size`:
// Rewritten's magazines and the round in the chamber (weapons/RewrittenWeapons.h).
static inline void Refill(CWeapon* w, s16 size) {
    w->m_bReloading = false;
    if (w->m_infiniteAmmo) {
        w->m_clipAmmo = size;
    } else {
        s16 clip = w->m_clipAmmo;
        s16 reserve = w->m_reserveAmmo;
        if ((s16)(clip + reserve) < size) {
            w->m_clipAmmo = clip + reserve;
            w->m_reserveAmmo = 0;
        } else {
            w->m_reserveAmmo = reserve - (size - clip);
            w->m_clipAmmo = size;
        }
    }
}

// Script events on the holder: 0x19 out of ammo (reload; with the
// reserve), 0x15 ready to fire again.
void CWeapon::Update(float dt, bool paused) {
    m_fired = false;
    if (g_cheats.field_0x1 && m_reserveAmmo == 0) {
        m_reserveAmmo = 1;
    }
    switch (m_shootType) {
    case WEAPON_SHOOT_HOLD:
        if (m_refireTime <= 0.0f) {
            if (m_clipAmmo > 0 && !m_bReloading) {
                if (!paused) {
                    FireBullet();
                }
            } else if (!m_bReloading && !paused) {
                if (m_pHolder != NULL) {
                    m_pHolder->TriggerScriptEvent(0x19, ADDR_TO_PTR(void, m_reserveAmmo), false);
                }
                m_bReloading = true;
            }
        } else {
            m_refireTime -= dt;
        }
        if (m_refireTime <= 0.0f && m_pHolder != NULL && !paused) {
            m_pHolder->TriggerScriptEvent(0x15, NULL, true);
        }
        break;
    case WEAPON_SHOOT_NONE:
        if (m_refireTime > 0.0f) {
            m_refireTime -= dt;
            if (m_refireTime <= 0.0f && m_pHolder != NULL && !paused) {
                m_pHolder->TriggerScriptEvent(0x15, NULL, true);
            }
        }
        if (m_clipAmmo <= 0 && !m_bReloading && !paused) {
            if (m_pHolder != NULL) {
                m_pHolder->TriggerScriptEvent(0x19, ADDR_TO_PTR(void, m_reserveAmmo), false);
            }
            m_bReloading = true;
        }
        break;
    case WEAPON_SHOOT_ONCE:
        m_shootType = WEAPON_SHOOT_NONE;
        if (!paused) {
            FireBullet();
        }
        if (m_clipAmmo <= 0 && !paused) {
            if (m_pHolder != NULL) {
                m_pHolder->TriggerScriptEvent(0x19, ADDR_TO_PTR(void, m_reserveAmmo), false);
            }
            AddAmo(NativeClipSize(this));
            Refill(this, NativeClipLimit(this));
        }
        break;
    }

    if (m_bDropped) {
        // Fall until a 1-unit probe below finds the floor, then lie on it.
        CCollision clsn;
        const IVolume* world = g_scene.m_world->GetWorldBoundingVolume((ISceneNode::EVolumeType)0);
        CVector3 pos(*(const CVector3*)m_tm.m[3]);
        CVector3 bottom(pos.x, pos.y, pos.z - 0.05f);
        CVector3 top(pos.x, pos.y, 1.0f + bottom.z);
        CLine3 line;
        line.SetSE(top, bottom);
        CVolFiber probe(line);
        if (world->TestCollision(probe, clsn, true) == CLSN_NONE) {
            m_tm.Translate(m_velocity);
            m_velocity.z = -0.005455351f * dt + m_velocity.z;
        } else {
            m_velocity.z = 0.99f - clsn.m_fraction;
            m_tm.Translate(m_velocity);
            m_velocity.z = 0.0f;
            CVector3 normal(clsn.m_pContacts->m_normal);
            CVector3 front(*(const CVector3*)m_tm.m[1]);
            CVector3 up;
            Cross(up, normal, front);
            Cross(front, up, normal);
            up.Normalize();
            front.Normalize();
            m_tm.SetFront(front);
            m_tm.SetRight(normal);
            m_tm.SetUp(up);
            m_bDropped = false;
        }
    }
    if (m_muzzleFlash) {
        m_flashShown = true;
        if (!m_fired) {
            m_flashTime += dt;
        }
        // (The original ended it when something asked whether it showed, so out
        // of view it never did.)
        if (m_flashTime > m_flashDuration) {
            m_flashShown = false;
            m_muzzleFlash = false;
            m_flashTime = 0.0f;
        }
    }
    if (!m_fired && m_shotAge <= m_flashDuration) {
        m_shotAge += dt;
    }
    m_flashSpin = MathFunCosmeticReal(0.0f, 6.28f);
}

void CWeapon::Draw(CDrawContext& ctx) {
    if (m_pMesh != NULL && m_pHolder->AsPlayerObject() == NULL) {
        CStaticObject::Draw(ctx);
    }
}

int CWeapon::BeginUpdate(float dt) {
    if (m_bDropped) {
        ForceUpdateProximityTriggerStatus(&m_bsgo, true);
    }
    return CStaticObject::BeginUpdate(dt);
}

void CWeapon::DoneReloading() {
    Refill(this, NativeClipLimit(this));
    NativeWeaponReloaded(this);
}

void CWeapon::ReloadSingle() {
    if (m_clipAmmo < NativeClipLimit(this) && m_reserveAmmo > 0) {
        m_clipAmmo++;
        m_reserveAmmo--;
    }
}

void CWeapon::StartReloading() {
    m_shootType = WEAPON_SHOOT_NONE;
    m_bReloading = true;
}

void CWeapon::Empty() {
    m_reserveAmmo = 0;
    m_clipAmmo = 0;
}

// Picking up ammo with an empty gun starts a reload.
void CWeapon::AddAmo(short count) {
    if (m_reserveAmmo + m_clipAmmo == 0) {
        m_bReloading = true;
    }
    m_reserveAmmo += count;
    s16 reserve = m_reserveAmmo;
    if (reserve > m_pProperties->m_maxAmmo) {
        reserve = m_pProperties->m_maxAmmo;
    }
    m_reserveAmmo = reserve;
}

void CWeapon::Shoot(EWeaponShootType type, float power, float fuse) {
    m_shootType = type;
    m_power = power;
    m_fuse = fuse;
}

CSprite* CWeapon::GetBulletSprite() const {
    return g_pBulletFactory->GetBulletSprite(m_pProperties->m_isProjectile != 0, m_pProperties->m_bulletType);
}

void CWeapon::Shutdown() {}

// The holder's collision id picks the bullets' (players 3/9, soldiers
// 4/10, tanks 6/11 for projectile/thrown).
void CWeapon::Init(EWeaponTypes type, WeaponProperties_struct* props, ISceneNode* holder, short ammo) {
    CStaticObject::Init();
    m_refireTime = 0.0f;
    m_shootType = WEAPON_SHOOT_NONE;
    m_fired = false;
    m_flashDuration = 4.0f;
    m_pHolder = holder;
    m_infiniteAmmo = false;
    m_pProperties = props;
    m_weaponType = type;
    m_pMesh = props->m_pMesh;
    m_flashShown = false;
    m_muzzleFlash = false;
    m_flashTime = 0.0f;
    m_flashSpin = 0.0f;
    m_shot = 0.0f;
    m_shotAge = m_flashDuration + 1.0f;
    m_bDropped = false;
    m_left = false;
    m_speedScale = 1.0f;
    if (ammo > m_pProperties->m_maxAmmo) {
        ammo = m_pProperties->m_maxAmmo;
    }
    m_reserveAmmo = ammo;
    // The pool reuses weapons, so the clip may hold a past owner's rounds:
    // a new weapon gets a plain clip, never the chambered round.
    Refill(this, NativeClipSize(this));
    m_aimOrigin.z = 0.0f;
    m_aimOrigin.y = 0.0f;
    m_aimOrigin.x = 0.0f;
    if (m_pHolder != NULL) {
        switch (m_pHolder->GetCollisionId()) {
        case 2:
        case 13:
        case 23:
            m_clsnId = m_pProperties->m_isProjectile != 0 ? 4 : 10;
            break;
        case 1:
            m_clsnId = m_pProperties->m_isProjectile != 0 ? 3 : 9;
            break;
        case 5:
            m_clsnId = m_pProperties->m_isProjectile != 0 ? 6 : 11;
            break;
        default:
            m_clsnId = -1;
            break;
        }
    }
    switch (m_weaponType) {
    case 0x23:
    case 0x24:
    case 0x25:
    case 0x26:
    case 0x28:
        m_pMuzzleFlash = NULL;
        break;
    default:
        m_pMuzzleFlash = g_pStaticObjectMuzzleFlashNPC;
        break;
    }
    m_bsgo.m_proximity[1] = 0;
    m_bsgo.m_proximity[0] = 0;
    m_bsgo.m_proximity[3] = 0;
    m_bsgo.m_proximity[2] = 0;
    m_bsgo.m_object = NULL;
    m_bsgo.m_node = this;
}

CWeapon::~CWeapon() {}

CWeapon::CWeapon() {
    m_bsgo.m_object = NULL;
    m_bsgo.m_pNext = NULL;
    m_bsgo.m_pPrev = NULL;
    m_reserveAmmo = 0;
    m_clipAmmo = 0;
    m_refireTime = 0.0f;
    m_shootType = WEAPON_SHOOT_NONE;
    m_pProperties = NULL;
}

void* CWeapon::operator new[](unsigned long size, char* name) {
    return DWI_alloc(name, size, 0x400);
}
