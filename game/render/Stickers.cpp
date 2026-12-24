// Unit patches and rank insignia (render/Stickers.h).
#include "render/Stickers.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai/SoldierObject.h"
#include "ai/enhanced/EnhancedAI.h"
#include "anim/AnimObjectFactory.h"
#include "anim/Skeleton.h"
#include "core/GameLoop.h"
#include "frontline/hooks.h"
#include "frontline/ranks.h"
#include "math/Matrix.h"
#include "render/DynamicMesh.h"
#include "render/DynamicMeshCluster.h"
#include "render/TexturePack.h"
#include "script/ScriptTypes.h"
#include "world/LevelFile.h"
#include "world/PropertyData.h"
#include "world/imports/Imports.h"

#define RES_FIELD(res, i) ((res)->fields[i].value)
#define RES_STRING(res, i) ADDR_TO_PTR(char, (res)->fields[i].value)

namespace stickers {
namespace {

const int kMaxBones = 0x100, kMaxPieces = 64;  // (a vertex has a byte for its bone)

bool s_on;
int s_mission, s_stage;  // the level's
const NativeInsigniaRecord* s_byHand;
int s_numByHand;
const char* const s_trace = getenv("FRONTLINE_STICKER_TRACE");

// The meshes made this level, by body and sticker: every soldier with the body
// shares them.
struct Made {
    const CDMesh* body;
    NativeSticker sticker;
    u32 mesh;
    Worn::Panel panel;  // the part it goes on in place of what's painted there, or NULL
};
const int kMaxMade = 512;
Made s_made[kMaxMade];
int s_numMade;

// The body last posed, since a soldier's stickers are made one after another.
const CDMesh* s_posed;
CMatrix s_joints[0x50];
float s_bones[kMaxBones][3][4];

bool Pose(const CDMesh* mesh, CharSkel_t* skel) {
    if (s_posed == mesh) {
        return true;
    }
    if (mesh->m_numClusters > kMaxBones || skel->numJoints > 0x50) {
        return false;
    }
    DMClusterRestPose(s_bones, mesh, skel, s_joints);
    s_posed = mesh;
    return true;
}

// The part of `mesh` with the texture `name`, or NULL.
const CPartBin* PartWith(CDMesh* mesh, CTexturePack* pack, const char* name) {
    const CTexture* texture = pack != NULL ? pack->FindTexture((char*)name) : NULL;
    for (u32 i = 0; i < mesh->m_numParts && texture != NULL; i++) {
        if (mesh->m_parts[i].m_texture == texture) {
            return &mesh->m_parts[i];
        }
    }
    return NULL;
}

const Made* MadeFor(CDMesh* mesh, CharSkel_t* skel, CTexturePack* pack, NativeSticker sticker, const char* body) {
    for (int i = 0; i < s_numMade; i++) {
        if (s_made[i].body == mesh && s_made[i].sticker == sticker) {
            return &s_made[i];
        }
    }
    if (s_numMade == kMaxMade) {
        return NULL;
    }
    Made& made = s_made[s_numMade++];
    made.body = mesh;
    made.sticker = sticker;
    made.mesh = 0;
    made.panel.part = NULL;
    NativeStickerPlace place;
    if (NativeStickerPlaceOn(sticker, body, &place) && Pose(mesh, skel)) {
        const int joint = CharSkelGetJointByName(skel, (char*)place.joint);
        if (joint >= 0) {
            float at[3][4];
            s_joints[joint].GetGAMECUBEMatrix34(at);
            unsigned pieces[kMaxPieces];
            int count = 0;
            for (u32 i = 0; i < mesh->m_numParts && count < kMaxPieces; i++) {
                pieces[count++] = mesh->m_parts[i].m_native;
            }
            made.mesh = NativeStickerMesh(sticker, &place, at, pieces, count, s_bones, mesh->m_numClusters);
        }
    }
    if (made.mesh == 0) {
        fprintf(stderr, "frontline: stickers: %s has no place on %s\n", NativeStickerName(sticker), body);
    } else if (place.panel != NULL) {
        made.panel.part = PartWith(mesh, pack, place.panel);
        if (made.panel.part != NULL) {
            made.panel.mesh = NativeStickerCloth(made.panel.part->m_native, place.cloth);
        }
    }
    return &made;
}

void Wear(CSoldierObject* soldier, const NativeSticker* list, int count) {
    Worn& worn = soldier->m_stickers;
    const char* body = RES_STRING(worn.look, 1);
    worn.count = worn.numPanels = 0;
    for (int i = 0; i < count; i++) {
        const Made* made = MadeFor(soldier->m_anim.m_pMesh, soldier->m_anim.m_pSkel, worn.pack, list[i], body);
        if (made == NULL || made->mesh == 0) {
            continue;
        }
        worn.list[worn.count] = list[i];
        worn.meshes[worn.count++] = made->mesh;
        if (made->panel.part != NULL && worn.numPanels < Worn::kMaxPanels) {
            worn.panels[worn.numPanels++] = made->panel;
        }
    }
}

NativeStickerWearer Wearer(const LevelFileContentsStruct_* look, int rank) {
    NativeStickerWearer wearer;
    wearer.body = RES_STRING(look, 1);
    wearer.uniform = RES_STRING(look, 2);
    wearer.rank = rank;
    frontline::imports::RecordParts parts;
    if (frontline::imports::PartsFor(look, &parts)) {
        wearer.mission = parts.uniform.mission;
        wearer.stage = parts.uniform.stage;
    } else {
        wearer.mission = s_mission;
        wearer.stage = s_stage;
    }
    return wearer;
}

// By the rules, and `byHand` (or NULL).
void Choose(CSoldierObject* soldier, int rank, const NativeInsigniaRecord* byHand) {
    const NativeStickerWearer wearer = Wearer(soldier->m_stickers.look, rank);
    NativeSticker list[NATIVE_MAX_STICKERS];
    int count = NativeStickersFor(&wearer, list, NATIVE_MAX_STICKERS);
    if (byHand != NULL) {
        for (int i = 0; i < byHand->count && count < NATIVE_MAX_STICKERS; i++) {
            list[count++] = byHand->stickers[i];
        }
    }
    Wear(soldier, list, count);
    if (s_trace != NULL && soldier->m_stickers.record >= 0) {
        // tools/stickers.py compare reads this.
        const int clone = NativeOverlayCloneOrdinal(soldier->m_stickers.record);
        fprintf(stderr, "[sticker] %d_%d %c%d %s/%s of %d_%d rank %d:", s_mission, s_stage, clone >= 0 ? 'c' : 'r',
                clone >= 0 ? clone : soldier->m_stickers.record, wearer.body,
                wearer.uniform != NULL ? wearer.uniform : "-", wearer.mission, wearer.stage, rank);
        for (int i = 0; i < soldier->m_stickers.count; i++) {
            fprintf(stderr, " %s", NativeStickerName(soldier->m_stickers.list[i]));
        }
        fprintf(stderr, "\n");
    }
}

// What the stage's overlay gives the soldier of placed record `record`.
const NativeInsigniaRecord* ByHand(int record) {
    for (int i = 0; i < s_numByHand; i++) {
        const NativeInsigniaRecord& r = s_byHand[i];
        if (NativeRecordIs(record, r.record, r.clone != 0, r.classCRC, r.at)) {
            return &r;
        }
    }
    return NULL;
}

// Whom FRONTLINE_STICKER_LOOK looks at.
const char* const s_lookAt = getenv("FRONTLINE_STICKER_LOOK");
CSoldierObject* s_seen;

}  // namespace

void LevelStart(int mission, int stage) {
    s_mission = mission;
    s_stage = stage;
    s_numMade = 0;
    s_posed = NULL;
    s_seen = NULL;
    s_on = NativeStickersLevelStart() != 0;
    s_numByHand = s_on ? NativeLevelInsignia(mission, stage, &s_byHand) : 0;
}

void Dress(CSoldierObject* soldier, const LevelFileContentsStruct_* res, CTexturePack* pack) {
    soldier->m_stickers = Worn();
    if (!s_on || res == NULL || RES_FIELD(res, 1) == 0 || soldier->m_anim.m_pMesh == NULL ||
        soldier->m_anim.m_pSkel == NULL) {
        return;
    }
    soldier->m_stickers.look = res;
    soldier->m_stickers.pack = pack;
    Choose(soldier, NATIVE_RANK_NONE, NULL);
}

void DressPlaced(CSoldierObject* soldier, int record) {
    soldier->m_stickers.record = record;
    if (s_lookAt != NULL && atoi(s_lookAt) == record) {
        s_seen = soldier;
    }
    if (soldier->m_stickers.look != NULL) {
        Choose(soldier, NativeRankOfRecord(record), ByHand(record));
    }
}

bool WearerOf(int record, NativeStickerWearer* wearer) {
    const TriggerObjectData_struct* data =
        record >= 0 && record < g_pNumTriggers ? g_pTriggerObjects[record].m_data : NULL;
    if (data == NULL || data->m_type != 3) {
        return false;
    }
    for (u32 i = 0; i < g_AnimObjFactory.m_numDefs; i++) {
        const CAnimObjDef& def = g_AnimObjFactory.m_defs[i];
        if (def.m_crc == data->field_0x48 && def.m_pResource != NULL && RES_FIELD(def.m_pResource, 1) != 0) {
            *wearer = Wearer(def.m_pResource, NativeRankOfRecord(record));
            return true;
        }
    }
    return false;
}

bool Camera(float rows[3][3], float position[3]) {
    if (s_seen == NULL || s_seen->m_stickers.record != atoi(s_lookAt)) {
        return false;
    }
    int record;
    float degrees = 30.0f, meters = 1.6f, above = 0.0f;
    sscanf(s_lookAt, "%d,%f,%f,%f", &record, &degrees, &meters, &above);
    // From the arm on that side, `degrees` round from his left to his front and
    // `above` up from there.
    CMatrix tm;
    s_seen->GetTMLocalToWorld(tm);
    const float a = degrees * 3.14159265f / 180.0f, c = cosf(a), s = sinf(a);
    float away[3];
    for (int i = 0; i < 3; i++) {
        away[i] = -tm.m[0][i] * c + tm.m[1][i] * s;
    }
    away[2] = 0.0f;
    const float length = sqrtf(away[0] * away[0] + away[1] * away[1]);
    if (length <= 0.0f) {
        return false;
    }
    for (int i = 0; i < 2; i++) {
        away[i] /= length;
    }
    const float right[3] = {-away[1], away[0], 0.0f};
    const float lift = sinf(above * 3.14159265f / 180.0f), level = cosf(above * 3.14159265f / 180.0f);
    const float up[3] = {-away[0] * lift, -away[1] * lift, level};
    away[0] *= level;
    away[1] *= level;
    away[2] = lift;
    const float front[3] = {-away[0], -away[1], -away[2]};
    memcpy(rows[0], right, sizeof(right));
    memcpy(rows[1], front, sizeof(front));
    memcpy(rows[2], up, sizeof(up));
    const int joint = CharSkelGetJointByName(s_seen->m_anim.m_pSkel, (char*)(c >= 0.0f ? "uparm_L" : "uparm_R"));
    CMatrix arm;
    arm.Multiply(s_seen->m_bones[joint >= 0 ? joint : 0], tm);
    for (int i = 0; i < 3; i++) {
        position[i] = arm.m[3][i] + away[i] * meters;
    }
    return true;
}

}  // namespace stickers
