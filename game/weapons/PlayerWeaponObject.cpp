// CPlayerWeaponObject: the player's first-person weapons (see
// player_weapon_object.h).
#include "weapons/PlayerWeaponObject.h"
#include "player/PlayerObject.h"
#include "weapons/Weapon.h"
#include "weapons/WeaponFactory.h"
#include "weapons/ThrownObject.h"
#include "script/ObjectCreation.h"
#include "anim/AnimObjectFactory.h"
#include "core/GameLoop.h"
#include "world/Scene.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "render/Light.h"
#include "render/LightVolumeManager.h"
#include "core/DrawCheck.h"
#include "render/ParticleSystem.h"
#include "render/RenderList.h"
#include "render/ScreenSpace.h"
#include "render/Sprite.h"
#include "render/Screen.h"
#include "render/Viewport.h"
#include "core/GameConfig.h"
#include "ui/FreeCamera.h"
#include "ui/ShellMenu.h"
#include "math/MathFun.h"
#include "core/Main.h"
#include "world/LevelFile.h"
#include "render/TexturePack.h"
#include "weapons/IronSights.h"
#include "weapons/NewGuns.h"
#include "weapons/RewrittenWeapons.h"
#include "math.h"
#include "string.h"
#include "frontline/scene.h"

// Shell casing types with their own ejection.
#define SHELL_PISTOL 0xF2C8FB78
#define SHELL_SHOTGUN 0xB2134D62
// The muzzle flash particles when the weapon names none.
#define PARTICLES_MUZZLE_FLASH 0x67D7FA88

// The projection the weapon is drawn with (the scene's, replaced in Draw).
static CMatrix g_Cam2clip;
// The weapon's near plane, as a fraction of the camera's.
static float g_fNearMultiplier = 0.05f;

// The flash the GPU draws (frontline/scene.h NativeFlash), where the disc's
// sprite goes in the order: over the scene, under the weapon.
class CFlashBin : public CRenderBin {
public:
    CFlashBin() { m_type = 7; }
    virtual int Render(CDmaPacket& packet, void* flash) {
        *(NativeFlash*)packet.m_ptr = *(const NativeFlash*)flash;
        packet.m_ptr += sizeof(NativeFlash);
        return 0;
    }
    virtual void Link(CDmaTag* tags, CDmaPacket&) {
        const CScreenSpace screen;
        for (CDmaTag* tag = tags; tag != NULL; tag = tag->m_next) {
            NativeFlashDraw((const NativeFlash*)tag->m_data, screen.m_view);
        }
    }
    virtual ~CFlashBin() {}
};
static CFlashBin g_FlashBin;
static CRenderList* g_pRenderList;

int CPlayerWeaponObject::IsVisible(CDrawContext&) const {
    return IsDrawEnabled();
}

// Multiplayer: the arms' texture.
void CPlayerWeaponObject::SetSleeveTexture(char* name) {
    bool loaded = false;
    LevelFileContentsStruct_* res = TLT_FindNextResourceByType((TLTResourceID)0xD, NULL);
    CTexturePack* pack =
        (CTexturePack*)TLT_LoadFromRepository(ADDR_TO_PTR(const char, res->fields[28].value), NULL, &loaded);
    m_pSleeveTexture = pack->FindTexture(name);
}

void CPlayerWeaponObject::Destroy() {
    g_AnimObjFactory.ReleaseObject(this);
}

void CPlayerWeaponObject::InitClass(CRenderList* renderList) {
    g_pRenderList = renderList;
    renderList->Register(g_FlashBin);
}

void SetMuzzleStatusForPlayer(bool) {
    g_scene.GetPlayer(0)->GetCurrentWeapon()->StartFlash();
}

void CPlayerWeaponObject::SetWeaponName(const char* name) {
    if (name != NULL) {
        strcpy(m_name, name);
        return;
    }
    m_name[0] = 0;
}

// Throws a casing of type `type` out of the "Casing" point (else "Fire"),
// tumbling, carried along by the player's motion.
void CPlayerWeaponObject::CreateEjectedShell(int type) {
    CharSkel_t* skel = m_anim.m_pSkel;
    CThrownObject* shell = CreateSpecialThrownObject(NULL, type, -1);
    if (shell == NULL) {
        return;
    }
    u32 point;
    for (point = 0; point < skel->numMatrices; point++) {
        if (stricmp(skel->matrices[point].name, "Casing") != 0) {
            continue;
        }
        break;
    }
    if (point == skel->numMatrices) {
        for (point = 0; point < skel->numMatrices; point++) {
            if (stricmp(skel->matrices[point].name, "Fire") != 0) {
                continue;
            }
            break;
        }
        if (point == skel->numMatrices) {
            return;
        }
    }
    CMatrix attach;
    attach = *skel->matrices[point].matrix;
    CMatrix tm;
    tm.BuildScale(m_scale);
    tm.Multiply(tm, attach);
    // (The joint is the muzzle's, as in the original.)
    tm.Multiply(tm, m_bones[skel->matrices[m_firePoint].joint]);
    CVector3 pos;
    m_tm.TransformPoint(pos, *(CVector3*)tm.m[3]);
    CVector3 start(pos);

    float vx;
    float vy;
    float vz;
    float rx;
    float ry;
    float rz;
    switch (type) {
    case (int)SHELL_PISTOL:
        vx = 0.016683351f * MathFunRandomReal(-2.0f, 0.0f);
        vy = 0.016683351f * MathFunRandomReal(2.0f, 4.0f);
        vz = 0.016683351f * MathFunRandomReal(2.0f, 3.0f);
        rx = MathFunRandomReal(-0.5f, 0.5f);
        ry = MathFunRandomReal(-0.5f, 0.5f);
        rz = MathFunRandomReal(-0.5f, 0.5f);
        break;
    case (int)SHELL_SHOTGUN:
        vx = 0.016683351f * MathFunRandomReal(0.5f, 1.0f);
        vy = 0.016683351f * MathFunRandomReal(0.0f, 1.0f);
        vz = 0.016683351f * MathFunRandomReal(3.5f, 4.5f);
        rx = MathFunRandomReal(-0.1f, 0.1f);
        ry = MathFunRandomReal(-0.1f, 0.1f);
        rz = MathFunRandomReal(-0.1f, 0.1f);
        break;
    default:
        vx = 0.016683351f * MathFunRandomReal(2.0f, 2.5f);
        vy = 0.016683351f * MathFunRandomReal(0.0f, 0.5f);
        vz = 0.016683351f * MathFunRandomReal(1.0f, 2.0f);
        rx = MathFunRandomReal(-0.5f, 0.5f);
        ry = MathFunRandomReal(-0.5f, 0.5f);
        rz = MathFunRandomReal(-0.5f, 0.5f);
        break;
    }
    CVector3 vel;
    vel.x = vx;
    vel.y = vy;
    vel.z = vz;
    m_tm.TransformVector(vel, vel);
    shell->SetPosition(start);
    CVector3 carried = ((IMovingSceneNode*)m_pPlayer)->GetWorldLinearVelocity();
    vel.x = vel.x + 0.5f * carried.x;
    vel.y = vel.y + 0.5f * carried.y;
    vel.z = vel.z + 0.5f * carried.z;
    shell->SetCollisionId((EClsnId)-1);
    shell->SetVelocity(vel);
    CMatrix spin;
    spin = m_tm;
    spin.RotateX(rx);
    spin.RotateY(ry);
    spin.RotateZ(rz);
    shell->m_spin.SetFromMatrix(spin);
    shell->BeginUpdate(1.0f);
}

int CPlayerWeaponObject::IsDrawEnabled() const {
    int enabled = 0;
    if (m_active && !m_pPlayer->m_hideWeapon && !freecamera::On()) {
        enabled = 1;
    }
    return enabled;
}

// Adds ammo; weapon pickups of this type can be taken while not full.
void CPlayerWeaponObject::AddAmo(int amount) {
    m_pWeapon->AddAmo(amount);
    CWeapon* weapon = m_pWeapon;
    EnableDumpCollisionsByType((EDumpType)1, weapon->m_weaponType,
                               (u32)weapon->m_reserveAmmo < (u32)weapon->m_pProperties->m_maxAmmo);
}

void CPlayerWeaponObject::DoneReloading() {
    m_pWeapon->DoneReloading();
}

void CPlayerWeaponObject::Shoot(EWeaponShootType type, int accuracy) {
    m_pWeapon->Shoot(type, accuracy, -1.0f);
}

// Grenades only while there are any; other weapons once picked up.
bool CPlayerWeaponObject::IsSelectable() const {
    CWeapon* weapon = m_pWeapon;
    int type = weapon->m_weaponType;
    if (type == 0x21 || type == 0x22) {
        return weapon->m_clipAmmo + weapon->m_reserveAmmo != 0;
    }
    return m_selectable;
}

// The disc's flash: its picture, `hi` either side of (cx, cy) and turned by `spin`.
static void DrawFlashSprite(CSprite* sprite, float cx, float cy, float hi, float spin) {
    const float lo = -hi;
    _spritepolyvert verts[4] = {
        {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, {0x80, 0x80, 0x80, 0x55}},
        {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, {0x80, 0x80, 0x80, 0x55}},
        {1.0f, 1.0f, 0.0f, 0.0f, 1.0f, {0x80, 0x80, 0x80, 0x55}},
        {0.0f, 1.0f, 0.0f, 0.0f, 1.0f, {0x80, 0x80, 0x80, 0x55}},
    };
    verts[0].x = lo;
    verts[0].y = lo;
    verts[1].x = hi;
    verts[1].y = lo;
    verts[2].x = hi;
    verts[2].y = hi;
    verts[3].x = lo;
    verts[3].y = hi;
    _spritepolyvert* v = verts;
    for (int i = 0; i < 4; i++, v++) {
        MathFunRotateAboutY(&v->x, &v->y, spin);
        v->x = v->x * g_screen.m_widthScale;
        v->x = v->x + cx;
        v->y = v->y * g_screen.m_heightScale;
        v->y = v->y + cy;
    }
    sprite->DrawPoly(verts, 4, (CSprite::EPolyPrimType)5);
}

// Smoke is lit as the weapon in hand is.
static void LightSmoke(const BPDLightVolume* volume) {
    if (volume == NULL || volume->numLights == 0) {
        return;
    }
    float light[3] = {0.0f, 0.0f, 0.0f};
    const BPDLight* l = volume->lights;
    for (int i = 0; i < volume->numLights; i++, l++) {
        const float share = l->type == BPD_LIGHT_AMBIENT ? 1.0f : 0.6f;  // (the others come from one side)
        for (int c = 0; c < 3; c++) {
            light[c] += share * l->intensity * l->color[c];
        }
    }
    NativeSmokeLight(light);
}

// Draws the weapon with its own field of view (and a near plane close to
// the eye), plus the 2D muzzle flash sprite.
void CPlayerWeaponObject::Draw(CDrawContext& ctx) {
    if (ctx.field_0x114 != (int)m_pPlayer->field_0x768) {
        return;
    }
    if (m_hidden) {
        return;
    }
    LightSmoke(GetLightVolume());
    if (g_bInMultiplayerMode && m_pSleeveTexture != NULL) {
        m_anim.BindSleeveTexture(m_pSleeveTexture);
    }
    if (g_config.field_0x3) {
        return;
    }
    if (g_config.field_0x5) {
        return;
    }
    CMatrix proj;
    CMatrix viewProj;
    const CMatrix* sceneProj = ctx.m_pProj;
    viewProj = ctx.m_ViewProj;
    g_Cam2clip = *ctx.m_pProj;
    float fov;
    if (m_pPlayer->m_fov > 0.0f) {
        // Rewritten's wider field of view leaves the weapon as drawn at the
        // original's; zooms (narrower than that) still apply.
        float playerFov = m_pPlayer->m_fov < 35.0f ? m_pPlayer->m_fov : 35.0f;
        fov = m_fovScale * (0.017453292f * playerFov);
    } else {
        fov = m_fovScale * (0.017453292f * DEFAULT_FOV);
    }
    // Iron sights: raised, the gun keeps its hip view while the world zooms.
    fov = NativeSightWeaponFov(this, fov);

    // (Ours has a time of its own for each shot.)
    const int kind = newguns::ActsAs(m_pWeapon->m_weaponType);
    const bool ours = NativeFlashOurs(kind);
    const bool flash = ours ? m_pWeapon->IsShotFresh() : (u8)m_pWeapon->GetMuzzleFlashStatus();
    if (flash && !m_pPlayer->m_scopeView && !g_cheats.field_0xB) {
        // The flash sprite, centred on the projected "Fire" point.
        float left = (float)g_screen.GetWidth() * g_viewport.m_left;
        float top = (float)g_screen.GetHeight() * g_viewport.m_top;
        CVector4 clip;
        // Rewritten's iron sights draw the raised gun with its own view, not
        // the zoomed scene's, so the flash goes where that view puts the muzzle.
        // (Ours always does: it's too small to hide being beside it, as the
        // disc's is with a wide field of view.)
        CMatrix flashProj;
        flashProj = g_Cam2clip;
        if ((ours || NativeSightRaised(this) > 0.0f) && g_NumPlayers != 2) {
            const CCamera* view = (const CCamera*)ctx.m_pCamera;
            flashProj.Perspective(tan(fov) * g_nativeWideScale, tan(fov * CCamera::ASPECT_4x3),
                                  g_fNearMultiplier * view->m_near, view->m_far);
        }
        flashProj.Transform(clip, m_flashPos);
        clip.x = clip.x / m_flashPos.z;
        clip.y = clip.y / m_flashPos.z;
        clip.x = clip.x * -320.0f * g_nativeWideScale;  // widescreen: the wider projection's screen
        float sy = clip.y * 224.0f;
        clip.y = sy;
        if (g_NumPlayers == 2) {
            sy = 0.5f * sy;
        }
        clip.y = sy;
        float cx = ((ours ? 0.0f : 4.0f) + (320.0f + clip.x)) * g_viewport.m_width + left;
        float cy = (224.0f + sy) * g_viewport.m_height + top;
        float size = m_flashScale;
        size *= NativeSightFlashScale(this);  // smaller in front of the raised sights
        if (g_bInMultiplayerMode) {
            size *= 0.5f;
        }
        const float hi = 96.0f * size;
        if (ours) {
            const NativeFlash shot = {kind,                           cx + g_nativeHudShift, cy, hi * g_screen.m_widthScale,
                                      hi * g_screen.m_heightScale, m_pWeapon->m_shotAge, m_pWeapon->m_shot};
            g_pRenderList->Render(g_FlashBin, (void*)&shot);
        } else {
            DrawFlashSprite(m_pPlayer->m_pMuzzleFlashSprite, cx, cy, hi, m_flashSpin);
        }
    }

    const CCamera* camera = (const CCamera*)ctx.m_pCamera;
    float sightTanX = 0.0f;
    float sightTanY = 0.0f;
    if (g_NumPlayers != 2) {
        float far = camera->m_far;
        float near = camera->m_near;
        float y = tan(fov * CCamera::ASPECT_4x3);
        // Widescreen: as wide as the view (CCamera::SetPerspective).
        // Iron sights: raised, a gun can clip what's nearest the eye (an arm).
        proj.Perspective(tan(fov) * g_nativeWideScale, y, NativeSightWeaponNear(this, g_fNearMultiplier * near), far);
        sightTanX = tan(fov) * g_nativeWideScale;
        sightTanY = y;
    } else {
        // Split screen: half height.
        float far = camera->m_far;
        float near = camera->m_near;
        float y = tan(CCamera::ASPECT_4x3 * (0.75f * fov));
        proj.Perspective(tan(1.3333334f * fov), y, g_fNearMultiplier * near, far);
    }
    ctx.m_pProj = &proj;
    ctx.m_ViewProj.Multiply(*ctx.m_pView, *ctx.m_pProj);
    ctx.m_pWorld = &m_tm;
    drawcheck::Pose(*this);
    NativeSightDrawCheck(this, sightTanX, sightTanY);
    bool draw = true;
    // (The scale and the word after it are saved as two doubles.)
    f64 savedScale0 = ((f64*)ctx.m_scale)[0];
    f64 savedScale1 = ((f64*)ctx.m_scale)[1];
    ctx.m_scale[0] = m_scale.x;
    ctx.m_scale[1] = m_scale.y;
    ctx.m_scale[2] = m_scale.z;
    // Rewritten's iron sights: drawn while it rises to its overlay.
    if (NativeSightOverlay(this, m_pPlayer->m_zoomed)) {
        int mode = g_cheats.field_0x2 ? 3 : m_hideMode;
        if (mode == 3) {
            if (!m_pWeapon->m_bReloading || m_pWeapon->m_reserveAmmo == 0) {
                draw = false;
            }
        } else if (m_pSprite0 != NULL && (!m_pWeapon->m_bReloading || m_pWeapon->m_reserveAmmo == 0)) {
            draw = false;
        }
    }
    if (!g_scene.GetPlayer(0)->m_ui.m_letterbox && draw) {
        m_anim.Draw(ctx);
    }
    ctx.m_pProj = sceneProj;
    ctx.m_ViewProj = viewProj;
    ((f64*)ctx.m_scale)[0] = savedScale0;
    ((f64*)ctx.m_scale)[1] = savedScale1;
}

// Poses the arms and gun, and counts down the frames a gun just picked up
// stays hidden.
void CPlayerWeaponObject::FinishUpdate(float) {
    if (!m_active) {
        return;
    }
    m_anim.UpdateSkeletonMatrices(m_bones, NULL, NULL);
    if (!m_pPlayer->m_hideWeapon) {
        m_hidden = m_hideFrames > 0;
        if (m_hidden) {
            m_hideFrames--;
        }
    }
}

int CPlayerWeaponObject::CommitUpdate() { return 0; }

int CPlayerWeaponObject::AttemptUpdate(float) { return 0; }

// Animates the arms, follows the player and, on a shot, spins the flash and
// spawns the muzzle particles. Also keeps weapon pickups of this type
// collectable only while there is room for more ammo.
int CPlayerWeaponObject::BeginUpdate(float dt) {
    CWeapon* weapon = m_pWeapon;
    if (weapon != NULL && !g_bInMultiplayerMode) {
        s16 reserve = weapon->m_reserveAmmo;
        if (reserve != m_lastReserve) {
            EnableDumpCollisionsByType((EDumpType)1, weapon->m_weaponType,
                                       (u32)reserve < (u32)weapon->m_pProperties->m_maxAmmo);
            m_lastReserve = reserve;
        }
    }
    if (!m_active) {
        return 0;
    }
    UpdateAnimation(dt);
    // Rewritten's weapons: fixes to the animated pose (the shotgun's hammer).
    NativeWeaponPose(this);
    // Rewritten's iron sights: raise or lower the gun.
    NativeSightUpdate(this, dt);
    if (m_pPlayer->m_hideWeapon) {
        return 0;
    }
    UpdateWeaponTransforms();
    m_pWeapon->Update(dt, false);
    if (!(u8)m_pWeapon->GetMuzzleFlashStatus() || m_pPlayer->m_scopeView) {
        return 0;
    }
    m_flashSpin = 0.0f;
    m_flashSpin = MathFunRandomReal(0.0f, 6.28f * dt);
    float scale = m_flashScale;
    scale *= NativeSightFlashScale(this);  // smaller in front of the raised sights
    if (m_pMuzzleFlash == NULL) {
        return 0;
    }
    CharSkel_t* skel = m_anim.m_pSkel;
    CMatrix scaleTM;
    CMatrix fire;
    CMatrix tm;
    scaleTM.BuildScale(scale);
    fire = m_fireTM;
    fire.RotateY(m_flashSpin);
    fire.Multiply(scaleTM, fire);
    tm.Multiply(fire, m_bones[skel->matrices[m_firePoint].joint]);
    scaleTM.BuildScale(m_scale);
    tm.Multiply(tm, scaleTM);
    tm.Multiply(tm, m_tm);
    u32 crc = PARTICLES_MUZZLE_FLASH;
    if (m_flashParticles != 0) {
        crc = m_flashParticles;
    }
    if (!g_bInMultiplayerMode) {
        CParticleSystem* ps = CParticleSystem::Create(crc);
        if (ps != NULL) {
            ps->SetLocalToWorld(tm);
        }
    }
    return 0;
}

// Places the weapon at the player's eyes (plus its offset, rotation and the
// player's weapon sway), aims the weapon along the camera and finds the
// muzzle of weapons with a flash.
void CPlayerWeaponObject::UpdateWeaponTransforms() {
    ((ISceneNode*)m_pPlayer)->GetTMLocalToWorld(m_tm);
    CMatrix eye;
    eye = m_pPlayer->m_eyeTransform;
    m_tm.Multiply(eye, m_tm);
    CMatrix local;
    CVector3 offset(m_offset);
    offset.y += 1.0f;
    local.BuildTrans(offset);
    local.RotateX(m_pitch + m_pPlayer->field_0x44C);
    local.RotateY(m_yaw);
    local.RotateZ(m_roll + m_pPlayer->field_0x450);
    // Rewritten's iron sights: turned and moved onto the eye's axis, as far
    // as the gun is raised.
    NativeSightLocal(this, &local);
    m_tm.Multiply(local, m_tm);
    m_inView = m_pPlayer->m_zoomed;
    CCamera* camera = &m_pPlayer->m_camera;
    CVector3 aim;
    CVector3 eyePos;
    camera->GetForward(aim);
    camera->GetPosition(eyePos);
    m_pWeapon->m_aimOrigin = eyePos;
    m_pWeapon->m_aimDir = aim;
    const int kind = newguns::ActsAs(m_pWeapon->m_weaponType);
    switch (kind) {
    case 5:
    case 6:
    case 7:
    case 8:
    case 14:
    case 15:
    case 16:
    case 20:
    case 21:
    case 24:
    case 25:
    case 29:
    case 30:
    case 33:
    case 34:
    case 35:
    case 36: {
        m_hasFlash = 1;
        m_pMuzzleFlash = g_pStaticObjectMuzzleFlashPlayer;
        CharSkel_t* skel = m_anim.m_pSkel;
        u32 point;
        for (point = 0; point < skel->numMatrices; point++) {
            if (stricmp(skel->matrices[point].name, "Fire") != 0) {
                continue;
            }
            break;
        }
        if (point == skel->numMatrices) {
            point = 0;
        }
        m_firePoint = point;
        m_fireTM = *skel->matrices[point].matrix;
        break;
    }
    default:
        m_hasFlash = 0;
        m_pMuzzleFlash = NULL;
        break;
    }
    if (m_hasFlash) {
        // The muzzle in camera space (for the flash sprite).
        int joint = m_anim.m_pSkel->matrices[m_firePoint].joint;
        CMatrix tm;
        tm.BuildScale(m_scale);
        tm.Multiply(tm, m_fireTM);
        tm.Multiply(tm, m_bones[joint]);
        tm.Multiply(tm, m_tm);
        tm.Multiply(tm, camera->m_worldToCamera);
        m_flashPos = *(CVector3*)tm.m[3];
        if (NativeFlashOurs(kind)) {
            // The gas burns a little ahead of the muzzle, or the gun would hide
            // the hottest of it. (The point's y is the barrel's.)
            tm.TransformPoint(m_flashPos, CVector3(0.0f, NativeFlashAhead(kind), 0.0f));
        }
    }
}

void CPlayerWeaponObject::Shutdown() {
    if (m_pWeapon != NULL) {
        g_WeaponFactory.DestroyWeapon(m_pWeapon);
    }
    g_scene.Remove(*this);
}

void CPlayerWeaponObject::Init(EWeaponTypes type, int ammo, CPlayerObject* player) {
    m_pSleeveTexture = NULL;
    m_pPlayer = player;
    m_tm.Ident();
    m_inView = 0;
    m_active = 0;
    m_selectable = 0;
    m_hasFlash = 0;
    m_lastReserve = -1;
    for (int i = 0; i < NUM_BONES; i++) {
        m_bones[i].Ident();
    }
    m_pWeapon = g_WeaponFactory.CreateWeapon(type, (ISceneNode*)player, ammo);
    field_0x2452 = 1;
    g_scene.Add(*this);
    m_pMuzzleFlash = NULL;
    m_flashPos = CVector3(0.0f, 0.0f, 0.0f);
    m_hideFrames = 0;
    m_hidden = 0;
}

CPlayerWeaponObject::~CPlayerWeaponObject() {}

CPlayerWeaponObject::CPlayerWeaponObject() {
    m_pPrevAnim = NULL;
    m_pNextAnim = NULL;
    m_pNextFree = NULL;
    m_pWeapon = NULL;
    m_pLocalBound = NULL;
    m_pLocalVolume = NULL;
    m_pWorldBound = NULL;
    m_pWorldVolume = NULL;
    m_pScriptObject = NULL;
    m_pSprite0 = NULL;
    m_pSprite2 = NULL;
    m_pMuzzleFlash = NULL;
    m_collisionId = -1;
}
