#include "core/DrawCheck.h"

#include <mach-o/ldsyms.h>
#include <mach-o/loader.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/SoldierObject.h"
#include "ai/TankObject.h"
#include "anim/AnimObject.h"
#include "collision/VolBox.h"
#include "core/Main.h"
#include "dolphin/os.h"
#include "player/AnimatedPlayer.h"
#include "player/PlayerObject.h"
#include "render/Light.h"
#include "ui/UserMessages.h"
#include "weapons/PlayerWeaponObject.h"
#include "weapons/ProjectileBullet.h"
#include "weapons/ThrownBullet.h"
#include "weapons/ThrownObject.h"
#include "weapons/Weapon.h"
#include "world/Scene.h"

namespace drawcheck {
namespace {

struct Field {
    const char* name;
    size_t offset;
    size_t size;
    bool renderer;  // only drawing uses it: changes are fine
};

#define FIELD(T, f) {#f, offsetof(T, f), sizeof(((T*)0)->f), false}
#define RENDERER(T, f) {#f, offsetof(T, f), sizeof(((T*)0)->f), true}

// The fields worth naming; anything else is printed as an offset. A field is
// looked up in the class's own table, then its base's.
const Field kSceneFields[] = {
    RENDERER(CScene, m_lights),   // what's in view, for the lighting
    RENDERER(CScene, m_shadows),
    FIELD(CScene, m_deferMods), FIELD(CScene, m_modCommands), FIELD(CScene, m_numNodes),
};
const Field kAnimFields[] = {
    RENDERER(CAnimObject, m_anim.m_render),
    RENDERER(CAnimObject, m_anim.m_clusterObject),
    FIELD(CAnimObject, m_anim.m_animFlags), FIELD(CAnimObject, m_anim.field_0xA3C),
    FIELD(CAnimObject, m_anim.m_frame), FIELD(CAnimObject, m_anim.m_jointData), FIELD(CAnimObject, m_anim),
    FIELD(CAnimObject, m_bones), FIELD(CAnimObject, m_tm), FIELD(CAnimObject, m_velocity),
    FIELD(CAnimObject, m_lightVolumes),
};
const Field kSoldierFields[] = {
    RENDERER(CSoldierObject, m_face.m_render),
    RENDERER(CSoldierObject, m_face.m_clusterObject),
    RENDERER(CSoldierObject, m_shadow.m_box),
    RENDERER(CSoldierObject, m_shadow.m_alpha),
    FIELD(CSoldierObject, m_shadow.m_alphaScale), FIELD(CSoldierObject, m_face.m_animFlags),
    FIELD(CSoldierObject, m_face.field_0xA3C), FIELD(CSoldierObject, m_face), FIELD(CSoldierObject, m_pWeapons),
    FIELD(CSoldierObject, m_attached), FIELD(CSoldierObject, m_attachType), FIELD(CSoldierObject, m_hasEmitter),
    FIELD(CSoldierObject, m_fadeDropped), FIELD(CSoldierObject, m_mmgFired), FIELD(CSoldierObject, m_pMMG),
    FIELD(CSoldierObject, m_pMMGWeapon),
};
const Field kPlayerWeaponFields[] = {
    FIELD(CPlayerWeaponObject, m_hideFrames), FIELD(CPlayerWeaponObject, m_flashSpin),
    FIELD(CPlayerWeaponObject, m_flashPos),
};
const Field kStaticFields[] = {
    FIELD(CStaticObject, m_tm), FIELD(CStaticObject, m_rotation), FIELD(CStaticObject, m_lightVolumes),
};
const Field kThrownFields[] = {FIELD(CThrownObject, m_spin)};
const Field kWeaponFields[] = {
    {"m_muzzleFlash and its byte", offsetof(CWeapon, m_aimOrigin) + sizeof(CVector3), 1, false},
    FIELD(CWeapon, m_flashTime),
};
const Field kPlayerFields[] = {
    RENDERER(CPlayerObject, m_camera.m_frustum),
    FIELD(CPlayerObject, m_camera), FIELD(CPlayerObject, m_ui),
    {"m_scopeView and its byte", offsetof(CPlayerObject, m_stepTimer) - 6, 1, false},
};
const Field kPopUpFields[] = {FIELD(PopUpMessageHandler, m_messages)};

struct Type {
    const char* name;
    size_t size;
    const Field* fields;
    int numFields;
    const Type* base;
};

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
const Type kScene = {"CScene", sizeof(CScene), kSceneFields, COUNT(kSceneFields), NULL};
const Type kAnim = {"CAnimObject", sizeof(CAnimObject), kAnimFields, COUNT(kAnimFields), NULL};
const Type kSoldier = {"CSoldierObject", sizeof(CSoldierObject), kSoldierFields, COUNT(kSoldierFields), &kAnim};
const Type kPlayerBody = {"CAnimatedPlayer", sizeof(CAnimatedPlayer), NULL, 0, &kSoldier};
const Type kPlayerWeapon = {"CPlayerWeaponObject", sizeof(CPlayerWeaponObject), kPlayerWeaponFields,
                            COUNT(kPlayerWeaponFields), &kAnim};
const Type kStatic = {"CStaticObject", sizeof(CStaticObject), kStaticFields, COUNT(kStaticFields), NULL};
const Type kHier = {"CHierObject", sizeof(CHierObject), NULL, 0, &kStatic};
const Type kTank = {"CTankObject", sizeof(CTankObject), NULL, 0, &kHier};
const Type kThrown = {"CThrownObject", sizeof(CThrownObject), kThrownFields, COUNT(kThrownFields), &kStatic};
const Type kWeapon = {"CWeapon", sizeof(CWeapon), kWeaponFields, COUNT(kWeaponFields), &kStatic};
const Type kPlayer = {"CPlayerObject", sizeof(CPlayerObject), kPlayerFields, COUNT(kPlayerFields), NULL};
const Type kLight = {"CLight", sizeof(CLight), NULL, 0, NULL};
const Type kProjectile = {"CProjectileBullet", sizeof(CProjectileBullet), NULL, 0, NULL};
const Type kThrownBullet = {"CThrownBullet", sizeof(CThrownBullet), NULL, 0, NULL};
const Field kBoundsFields[] = {{"bounds", 0, sizeof(CVolBox), false}};
const Type kBounds = {"CAnimObject", sizeof(CVolBox), kBoundsFields, 1, NULL};
const Type kPopUps = {"PopUpMessageHandler", sizeof(PopUpMessageHandler), kPopUpFields, COUNT(kPopUpFields), NULL};

struct Object {
    const u8* at;
    const Type* type;
    size_t copy;  // into s->copies
};

const int kMaxObjects = 4096;
const size_t kCopyRoom = 32 << 20;
const int kMaxKinds = 512;

// Outside the image, or the check would find itself.
struct State {
    Object objects[kMaxObjects];
    int numObjects;
    size_t used;
    u8* copies;
    u8* image;  // the writable segment, and its copy
    size_t imageSize;
    size_t imageOffset;  // from the image's start, as its symbols count
    u8* imageCopy;
    u8* imageSeen;  // bytes already printed
    char kinds[kMaxKinds][96];
    int numKinds;
    u32 frames;  // drawings checked: the HUD's and the scene's
    u32 posed;
    u32 poseErrors;
    BOOL interrupts;
    bool begun;
};
State* s;

void FindImage() {
    const mach_header_64* header = (const mach_header_64*)&_mh_bundle_header;
    const load_command* cmd = (const load_command*)(header + 1);
    for (u32 i = 0; i < header->ncmds; i++) {
        if (cmd->cmd == LC_SEGMENT_64) {
            const segment_command_64* seg = (const segment_command_64*)cmd;
            if (strcmp(seg->segname, "__DATA") == 0) {
                // (The image is linked at 0.)
                s->image = (u8*)header + seg->vmaddr;
                s->imageSize = seg->vmsize;
                s->imageOffset = seg->vmaddr;
                s->imageCopy = (u8*)malloc(s->imageSize);
                s->imageSeen = (u8*)calloc(1, s->imageSize);
            }
        }
        cmd = (const load_command*)((const u8*)cmd + cmd->cmdsize);
    }
}

void Print(const char* type, const char* what) {
    char kind[96];
    snprintf(kind, sizeof(kind), "%s %s", type, what);
    for (int i = 0; i < s->numKinds; i++) {
        if (strcmp(s->kinds[i], kind) == 0) {
            return;
        }
    }
    if (s->numKinds < kMaxKinds) {
        strcpy(s->kinds[s->numKinds++], kind);
    }
    fprintf(stderr, "[drawcheck] %s (drawing %u)\n", kind, s->frames);
}

void Add(const void* at, const Type& type) {
    if (at == NULL || s->numObjects == kMaxObjects || s->used + type.size > kCopyRoom) {
        return;
    }
    for (int i = 0; i < s->numObjects; i++) {
        if (s->objects[i].at == at) {
            return;
        }
    }
    Object& o = s->objects[s->numObjects++];
    o.at = (const u8*)at;
    o.type = &type;
    o.copy = s->used;
    memcpy(s->copies + s->used, at, type.size);
    s->used += type.size;
}

void AddStatic(CStaticObject* object) {
    if (object == NULL) {
        return;
    }
    if (object->AsWeaponObject() != NULL) {
        Add(object, kWeapon);
    } else if (object->AsThrownObject() != NULL) {
        Add(object, kThrown);
    } else if (object->AsHierTankObject() != NULL) {
        CTankObject* tank = object->AsHierTankObject();
        Add(tank, kTank);
        for (int i = 0; i < 3; i++) {
            Add(tank->m_weapons[i], kWeapon);
        }
    } else if (object->AsHierObject() != NULL) {
        Add(object, kHier);
    } else {
        Add(object, kStatic);
    }
    CHierObject* hier = object->AsHierObject();
    if (hier != NULL && hier->m_isRoot) {
        for (int i = 0; i < CHierObject::MAX_PARTS; i++) {
            if (hier->m_parts[i] != NULL && hier->m_parts[i] != hier) {
                Add(hier->m_parts[i], kHier);
            }
        }
    }
}

void AddSoldier(CSoldierObject* soldier, const Type& type) {
    Add(soldier, type);
    Add(soldier->m_pLocalBound, kBounds);
    Add(soldier->m_pWorldBound, kBounds);
    for (int i = 0; i < SOLDIER_NUM_WEAPONS; i++) {
        Add(soldier->m_pWeapons[i], kWeapon);
    }
    Add(soldier->m_pMMGWeapon, kWeapon);
    for (int i = 0; i < SOLDIER_NUM_ATTACH; i++) {
        if (soldier->m_attachType[i] == SOLDIER_ATTACH_OBJECT) {
            AddStatic((CStaticObject*)soldier->m_attached[i]);
        }
    }
    AddStatic(soldier->m_pFloatingObject);
}

void AddPlayer(CPlayerObject* player) {
    Add(player, kPlayer);
    Add(player->m_pMGGun, kWeapon);
    Add(player->m_pMGGun2, kWeapon);
    Add(player->m_pMGCannon, kWeapon);
}

ISceneNode* Next(ISceneNode* node) {
    return ((PTR32(ISceneNode)*)((u8*)node + sizeof(void*)))[1];
}

void Gather() {
    Add(&g_scene, kScene);
    for (int i = 0; i < 4; i++) {
        Add(g_pPopUpMessageHandler[i], kPopUps);
    }
    for (ISceneNode* node = g_scene.m_pFirst; node != NULL; node = Next(node)) {
        if (node->AsPlayerWeaponObject() != NULL) {
            CPlayerWeaponObject* weapon = node->AsPlayerWeaponObject();
            Add(weapon, kPlayerWeapon);
            Add(weapon->m_pWeapon, kWeapon);
        } else if (node->AsAnimatedPlayerObject() != NULL) {
            AddSoldier(node->AsSoldierObject(), kPlayerBody);
        } else if (node->AsSoldierObject() != NULL) {
            AddSoldier(node->AsSoldierObject(), kSoldier);
        } else if (node->AsAnimObject() != NULL) {
            Add(node->AsAnimObject(), kAnim);
        } else if (node->AsPlayerObject() != NULL) {
            AddPlayer(node->AsPlayerObject());
        } else if (node->AsStaticObject() != NULL) {
            AddStatic(node->AsStaticObject());
        } else if (node->AsLight() != NULL) {
            Add(node->AsLight(), kLight);
        } else if (node->AsBullet() != NULL) {
            CBullet* bullet = node->AsBullet();
            if (bullet->AsProjectile() != NULL) {
                Add(bullet->AsProjectile(), kProjectile);
            } else if (bullet->AsThrown() != NULL) {
                Add(bullet->AsThrown(), kThrownBullet);
            }
        }
    }
}

const Field* FindField(const Type* type, size_t offset) {
    for (; type != NULL; type = type->base) {
        for (int i = 0; i < type->numFields; i++) {
            const Field& f = type->fields[i];
            if (offset >= f.offset && offset < f.offset + f.size) {
                return &f;
            }
        }
    }
    return NULL;
}

void Compare(const Object& o) {
    const u8* before = s->copies + o.copy;
    if (memcmp(before, o.at, o.type->size) == 0) {
        return;
    }
    for (size_t i = 0; i < o.type->size;) {
        if (before[i] == o.at[i]) {
            i++;
            continue;
        }
        const Field* field = FindField(o.type, i);
        if (field != NULL) {
            if (!field->renderer) {
                Print(o.type->name, field->name);
            }
            i = field->offset + field->size;
            continue;
        }
        char offset[32];
        snprintf(offset, sizeof(offset), "+%#zx", i & ~(size_t)3);
        Print(o.type->name, offset);
        i = (i | 3) + 1;
    }
}

void CompareImage() {
    for (size_t page = 0; page < s->imageSize; page += 0x1000) {
        if (memcmp(s->image + page, s->imageCopy + page, 0x1000) == 0) {
            continue;
        }
        for (size_t i = page; i < page + 0x1000; i += 4) {
            if (memcmp(s->image + i, s->imageCopy + i, 4) == 0 || s->imageSeen[i]) {
                continue;
            }
            size_t end = i;
            while (end < page + 0x1000 && memcmp(s->image + end, s->imageCopy + end, 4) != 0) {
                s->imageSeen[end] = 1;
                end += 4;
            }
            fprintf(stderr, "[drawcheck] image %#zx-%#zx (drawing %u)\n", s->imageOffset + i, s->imageOffset + end,
                    s->frames);
            i = end;
        }
    }
}

}  // namespace

bool On() {
    static const bool on = [] {
        const char* env = getenv("FRONTLINE_DRAW_CHECK");
        return env != NULL && atoi(env) != 0;
    }();
    return on;
}

void Begin() {
    if (!On()) {
        return;
    }
    if (s == NULL) {
        s = (State*)calloc(1, sizeof(State));
        s->copies = (u8*)malloc(kCopyRoom);
        FindImage();
    }
    s->interrupts = OSDisableInterrupts();
    s->frames++;
    s->numObjects = 0;
    s->used = 0;
    Gather();
    s->begun = true;
    memcpy(s->imageCopy, s->image, s->imageSize);
}

void End() {
    if (!On() || s == NULL || !s->begun) {
        return;
    }
    CompareImage();
    s->begun = false;
    for (int i = 0; i < s->numObjects; i++) {
        Compare(s->objects[i]);
    }
    if (s->frames % 1200 == 0) {
        fprintf(stderr, "[drawcheck] %u drawings checked, %d objects in this one; %d kinds of change; %u poses, %u stale\n",
                s->frames, s->numObjects, s->numKinds, s->posed, s->poseErrors);
    }
    OSRestoreInterrupts(s->interrupts);
}

void Pose(CAnimObject& object) {
    if (!On() || s == NULL || !s->begun || object.m_anim.m_pSkel == NULL) {
        return;
    }
    static CMatrix bones[CAnimObject::NUM_BONES];
    object.m_anim.UpdateSkeletonMatrices(bones, NULL, NULL);
    s->posed++;
    if (memcmp(bones, object.m_bones, object.m_anim.m_pSkel->numJoints * sizeof(CMatrix)) != 0) {
        s->poseErrors++;
        Print(object.AsPlayerWeaponObject() != NULL ? "CPlayerWeaponObject" : "CSoldierObject", "drawn in a stale pose");
    }
}

int DrawTimes() {
    static const int times = [] {
        const char* env = getenv("FRONTLINE_DRAW_TIMES");
        return env != NULL ? atoi(env) : 1;
    }();
    return times;
}

}  // namespace drawcheck
