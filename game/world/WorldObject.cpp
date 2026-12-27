// The world object: the level geometry as a scene node. The whole stage is
// loaded before play and shown (docs/port/load-levels-plan.md). Also the effects of bullets hitting the
// world (sparks, decals, sounds, breakable texture swaps).
#include "world/WorldObject.h"

#include "world/Compartment.h"
#include "collision/CDBObject.h"
#include "collision/Collision.h"
#include "collision/CollisionContact.h"
#include "weapons/Bullet.h"
#include "ai/AIDoodad.h"
#include "render/ScorchMarks.h"
#include "render/ParticleSystem.h"
#include "render/Decal.h"
#include "core/GameLoop.h"
#include "collision/SurfaceType.h"
#include "audio/Sound.h"
#include "script/BuiltIns.h"
#include "world/LevelFile.h"
#include "math/Matrix.h"
#include "core/Memory.h"
#include "ea/real.h"
#include "math.h"
#include "dolphin/os.h"
#include "frontline/hooks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

bool Tracing() {
    static const bool s_on = getenv("FRONTLINE_WORLD_TRACE") != NULL;
    return s_on;
}

// A whole file of comp.viv, aligned as the textures inside need; NULL, with the
// reason printed, if it can't be read.
void* ReadFile(const char* name, int* size) {
    int file = 0;
    FILESYS_opensync(name, 0x21, 100, &file);
    *size = file != 0 ? FILESYS_sizesync(file, 100) : 0;
    void* data = NULL;
    int read = 0;
    if (*size > 0) {
        data = DWI_allocalign("Compartment", *size, 0x80, 0x400);
        read = FILESYS_readsync(file, 0, data, *size, 100);
    }
    if (file != 0) {
        FILESYS_closesync(file, 100);
    }
    if (*size <= 0 || read < *size) {
        fprintf(stderr, "frontline: world: can't read %s (%d of %d bytes); the level is missing a piece\n", name,
                read, *size);
        if (data != NULL) {
            MEM_free(data);
        }
        return NULL;
    }
    return data;
}

u64 Hash(u64 hash, const void* data, int size) {
    for (int i = 0; i < size; i++) {
        hash = (hash ^ ((const u8*)data)[i]) * 0x100000001B3ull;  // FNV-1a
    }
    return hash;
}

u32 Bits(const CWorldObject::SCompartmentSet& set) {
    u32 bits = 0;
    for (int i = 0; i < 4; i++) {
        bits |= 1u << set.m_ids[i];
    }
    return bits;
}

// FRONTLINE_WORLD=sets: only the last set is shown, for comparing.
bool SetsOnly() {
    static const char* const s_world = getenv("FRONTLINE_WORLD");
    return s_world != NULL && strcmp(s_world, "sets") == 0;
}

// Compartments that can't be shown together: the disc never wants both at once,
// and one runs through the other (tools/compartments.py and world/WorldTour.h
// find them). The last set's four come first; any other is shown if it's apart
// from none that are.
struct SApart {
    int mission, stage, compartment;
    u32 from;  // bits
};
const SApart kApart[] = {
    // The beach's cliff goes through the bunker's rooms behind it (6, 7): across
    // the tunnel in 7, solid too. The rooms past those would show from outside,
    // as boxes in the air.
    {6, 2, 0, 0x3FC0},
    // So would the lower rooms from the gun rooms at the top.
    {6, 2, 10, 0x7F},
    {6, 2, 11, 0x7F},
    // For the view from the bunker's top: its roof, and the beach and the sea
    // from afar, which run through the real beach and the rooms below.
    {6, 2, 12, 0x3FF},
    {6, 2, 13, 0x1FF},
};

}  // namespace

CWorldObject::CWorldObject(int mission, int stage)
    : m_numCompartments(0), m_setChanged(false), m_shown(0), m_volume(CPT_MAX_COMPARTMENTS) {
    m_drawEnabled = true;
    m_collisionHash = 0xCBF29CE484222325ull;
    m_set = {{0, 1, 2, 3}};
    memset(m_apart, 0, sizeof(m_apart));
    for (const SApart& a : kApart) {
        for (int i = 0; a.mission == mission && a.stage == stage && i < CPT_MAX_COMPARTMENTS; i++) {
            if ((a.from >> i & 1) != 0) {
                m_apart[a.compartment] |= 1u << i;
                m_apart[i] |= 1u << a.compartment;
            }
        }
    }
    CCompartment::LoadShared();
    while (m_numCompartments < CPT_MAX_COMPARTMENTS && GetCompartmentSizeFromIndex(m_numCompartments) >= 0) {
        m_numCompartments++;
    }
}

// The level's memory goes all at once, with the reboot that ends it.
CWorldObject::~CWorldObject() {}

void CWorldObject::Load(int index) {
    const s64 start = OSGetTime();
    char name[0x80];
    int cptSize = 0;
    int cdbSize = 0;
    GetCompartmentCPTNameFromIndex(index, name, sizeof(name));
    CPTHeader* cpt = (CPTHeader*)ReadFile(name, &cptSize);
    GetCompartmentCDBNameFromIndex(index, name, sizeof(name));
    CDB* cdb = (CDB*)ReadFile(name, &cdbSize);
    if (cpt == NULL || cdb == NULL) {
        if (cpt != NULL) {
            MEM_free(cpt);
        }
        if (cdb != NULL) {
            MEM_free(cdb);
        }
        return;
    }
    const s64 readAt = OSGetTime();
    m_collisionHash = Hash(m_collisionHash, cdb, cdbSize);  // (Init changes it in place)
    NativeSpinWait();  // (interrupts have waited while the files were read)
    CCompartment& c = m_compartments[index];
    c.Init(index, cpt, cdb);
    c.m_drawEnabled = false;
    NativeSpinWait();
    if (Tracing()) {
        fprintf(stderr, "frontline: world: compartment %d of %d, %.2f MB, read in %.1f ms, set up in %.1f\n", index,
                m_numCompartments, (cptSize + cdbSize) * 1e-6, (double)(readAt - start) * 1000.0 / OS_TIMER_CLOCK,
                (double)(OSGetTime() - readAt) * 1000.0 / OS_TIMER_CLOCK);
    }
}

void CWorldObject::ResetTextures() {
    CCompartment::GlobalReset();
    for (int i = 0; i < m_numCompartments; i++) {
        if (m_compartments[i].m_header != NULL) {
            m_compartments[i].Reset();
        }
    }
}

void CWorldObject::EnterSet(const SCompartmentSet& set) {
    m_set = set;
    m_setChanged = true;
}

u32 CWorldObject::ShownFor(const SCompartmentSet& set, bool sets) const {
    u32 shown = 0;
    for (int i = 0; i < m_numCompartments; i++) {
        shown |= (u32)(m_compartments[i].m_header != NULL) << i;
    }
    if (sets) {
        return shown & Bits(set);
    }
    u32 rest = shown & ~Bits(set);
    shown &= Bits(set);
    for (int i = 0; i < m_numCompartments; i++) {
        if ((rest >> i & 1) != 0 && (m_apart[i] & shown) == 0) {
            shown |= 1u << i;
        }
    }
    return shown;
}

void CWorldObject::Show(u32 shown) {
    m_shown = shown;
    m_volume.Clear();
    for (int i = 0; i < m_numCompartments; i++) {
        CCompartment& c = m_compartments[i];
        c.m_drawEnabled = (shown >> i & 1) != 0;
        if (c.m_drawEnabled) {
            m_volume.AddSubVolume(c.m_cdbObject);
        }
    }
}

void CWorldObject::HandleExplosion(const CExplosion& explosion) {
    for (int i = 0; i < m_numCompartments; i++) {
        if (m_compartments[i].m_drawEnabled) {
            m_compartments[i].HandleExplosion(explosion);
        }
    }
}

// Breakable textures swap (and stop colliding) when shot; otherwise sparks,
// a bullet hole, the surface's impact sound and a noise the AI can hear.
// Shoot-through surfaces let the bullet continue.
void CWorldObject::HandleBulletCollision(CBullet* bullet, const CCollision& clsn) {
    bool collide = true;
    const SClsnContact* contact = clsn.m_pContacts;
    const SClsnPoly* poly = contact->m_pPoly;
    if (poly->GetTexSwap() >= 0) {
        for (int i = 0; i < m_numCompartments; i++) {
            CCompartment& c = m_compartments[i];
            if (contact->m_pVolume == &c.m_cdbObject) {
                collide = c.TextureSwapCollisionDisabled(poly->GetTexSwap()) == 0;
                if (collide) {
                    c.TextureSwap(poly->GetTexSwap());
                }
                break;
            }
        }
    }
    if (!collide) {
        bullet->Penetrate(clsn);
        return;
    }

    // Effects face the bullet's direction reflected off the surface.
    CMatrix m;
    m.Ident();
    CVector3 dir;
    bullet->GetForward(dir);
    float d = contact->m_normal.z * dir.z + (contact->m_normal.x * dir.x + contact->m_normal.y * dir.y);
    float k = -2.0f * d;
    CVector3 up;
    up.x = k * contact->m_normal.x;
    up.y = k * contact->m_normal.y;
    up.z = k * contact->m_normal.z;
    up.x = up.x + dir.x;
    up.y = up.y + dir.y;
    up.z = up.z + dir.z;
    up.Normalize();
    bool grazing = false;
    if (d > 0.0001f) {
        grazing = true;
    }
    CVector3 front;
    CVector3 right;
    CVector3 x(1.0f, 0.0f, 0.0f);
    if ((float)fabs(up.z * x.z + (up.x * x.x + up.y * x.y)) <= 0.9999f) {
        front.Cross(up, x);
        front.Normalize();
        right.Cross(front, up);
    } else {
        CVector3 z(0.0f, 0.0f, 1.0f);
        right.Cross(up, z);
        right.Normalize();
        front.Cross(up, right);
    }
    m.SetRight(right);
    m.SetFront(front);
    m.SetUp(up);
    m.SetPos(contact->m_point);

    bool projectile = bullet->AsProjectile() != NULL;
    int surface = poly->m_surfaceType;
    if ((s16)surface >= 0) {
        u8 shootThru = CSurfaceType::IsShootThru((s16)surface);
        if (projectile || shootThru) {
            u32 crc = CSurfaceType::GetParticleCRC(poly->m_surfaceType);
            if (crc != 0) {
                CParticleSystem* ps = CParticleSystem::Create(crc);
                if (ps != NULL) {
                    ps->SetLocalToWorld(m);
                }
            }
        }
        if (projectile && CSurfaceType::GetDecalIndex(poly->m_surfaceType) != -1) {
            g_BulletDecalManager.AddBulletDecal(clsn, grazing);
        }
        int sound = CSurfaceType::GetSoundIndex(poly->m_surfaceType);
        if (sound != 0) {
            PlayBackgroundImpactSound(bullet, sound);
            CAIFilterObject* filter = NULL;
            if (bullet->GetFiredBy() != NULL) {
                filter = bullet->GetFiredBy()->GetAIDoodad()->m_pFilter;
            }
            MakeNoise(NULL, filter, contact->m_point, 0x34, 0.6f, false, 2);
        }
        if (shootThru) {
            bullet->Penetrate(clsn);
        }
    } else {
        if (projectile) {
            CParticleSystem* ps = CParticleSystem::Create(0xE9AC3F2E);
            if (ps != NULL) {
                ps->SetLocalToWorld(m);
            }
        }
        PlayBackgroundImpactSound(bullet, 1);
        CAIFilterObject* filter = NULL;
        if (bullet->GetFiredBy() != NULL) {
            filter = bullet->GetFiredBy()->GetAIDoodad()->m_pFilter;
        }
        MakeNoise(NULL, filter, contact->m_point, 0x34, 0.6f, false, 2);
    }
}

int CWorldObject::BeginUpdate(float) {
    if (m_setChanged) {
        m_setChanged = false;
        const u32 shown = ShownFor(m_set, SetsOnly());
        if (shown != m_shown) {
            Show(shown);
        }
        if (Tracing()) {
            fprintf(stderr, "frontline: world: entered %d %d %d %d, showing %#x\n", m_set.m_ids[0], m_set.m_ids[1],
                    m_set.m_ids[2], m_set.m_ids[3], m_shown);
        }
    }
    CVector3 min;
    CVector3 max;
    m_volume.GetExtents(min, max);
    SetExtents(min, max);
    return 0;
}

void CWorldObject::Draw(CDrawContext& ctx) {
    for (int i = 0; i < m_numCompartments; i++) {
        CCompartment& c = m_compartments[i];
        if (c.IsDrawEnabled() && c.IsVisible(ctx)) {
            c.Draw(ctx);
        }
    }
}

void CWorldObject::DrawShadows(CDrawContext& ctx) {
    for (int i = 0; i < m_numCompartments; i++) {
        CCompartment& c = m_compartments[i];
        if (c.IsDrawEnabled() && c.IsVisible(ctx)) {
            c.DrawShadows(ctx);
        }
    }
    scorch::Draw(ctx);
}

void CWorldObject::ChunksIn(const CVolBox& box, void (*found)(const CPTChunk&, void*), void* to) const {
    for (int i = 0; i < m_numCompartments; i++) {
        m_compartments[i].ChunksIn(box, found, to);
    }
}

const IVolume* CWorldObject::GetLocalBoundingVolume(ISceneNode::EVolumeType) const {
    return &m_volume;
}

const IVolume* CWorldObject::GetWorldBoundingVolume(ISceneNode::EVolumeType) const {
    return &m_volume;
}

int CWorldObject::IsVisible(CDrawContext&) const {
    return 1;
}

int CWorldObject::IsDrawEnabled() const {
    return m_drawEnabled;
}

int CWorldObject::GetCollisionId() const {
    return 0;
}
