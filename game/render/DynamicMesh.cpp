// Character meshes. Each part of a mesh is its own render bin: a drawn
// object's state (its place, bones, lights and projection) is kept once in the
// render list's memory (DrawnCharacter), and queued on each visible part with
// the texture it has now (sleeve parts take one per object). The parts hang
// under one of two top-level bins, the world's and the first-person weapon's
// (which clears z first), which hands them all to the scene renderer, or
// leaves each part to draw its own as skinned display lists.
#include "render/DynamicMesh.h"
#include "render/DynamicMeshRender.h"
#include "render/DynamicMeshMorph.h"
#include "render/RenderList.h"
#include "render/DrawContext.h"
#include "render/Camera.h"
#include "render/Fog.h"
#include "render/Texture.h"
#include "render/TexturePack.h"
#include "math/Matrix.h"
#include "frontline/hooks.h"
#include "frontline/render.h"
#include "frontline/scene.h"
#include "core/OffsetPtr.h"
#include "render/Screen.h"
#include "ui/ShellMenu.h"
#include "core/Main.h"
#include "dolphin/gx.h"
#include "dolphin/os.h"
#include "string.h"

#include <vector>

static int g_GCFogType[4] = {0, 2, 4, 5};  // GX_FOG_NONE, LIN, EXP, EXP2 by CFog type

static CDMRenderBin _DMRenderBin(3);
static CDMRenderBin _DMRenderBinWeapon(8);
static CFinishPartBin _finish_bin;
static CFinishPartBin _finish_bin_weapon;

static CRenderList* _renderList;
static CMatrix g_View;
static CFog* g_pFog;
static f32 g_NearPlane;
static f32 g_FarPlane;

static bool _finish_draw = true;
static bool _finish_draw_weapon = true;

// An object drawn this frame.
struct DrawnCharacter {
    u32 id, slot;  // CDrawContext::m_objectId, m_objectSlot
    f32 world[4][4];
    f32 proj[4][4];
    DMRenderObject_T state;
    f32 (*cameraBones)[3][4];  // its bones as the camera sees them, once a list needs them
    int object;                // its number for the scene renderer, once it has it
};

// What CPartBin::Render queues for each of them.
struct DrawnPart {
    PTR32(DrawnCharacter) character;
    CTexture* texture;
};

// The lights that are on, of the object's three. Returns how many.
struct Lights {
    GXColor color[3];
    int from[3];
    int count;
};
static Lights LightsOn(const DMRenderObject_T& obj) {
    Lights on;
    on.count = 0;
    for (int i = 0; i < 3; i++) {
        const f32* color = obj.m_lightColor[i];
        if (color[0] != 0.0f || color[1] != 0.0f || color[2] != 0.0f) {
            GXColor& c = on.color[on.count];
            c.r = color[0];
            c.g = color[1];
            c.b = color[2];
            c.a = obj.m_ambient[3];
            on.from[on.count++] = i;
        }
    }
    return on;
}

static GXColor AmbientColor(const DMRenderObject_T& obj) {
    GXColor c;
    c.r = obj.m_ambient[0];
    c.g = obj.m_ambient[1];
    c.b = obj.m_ambient[2];
    c.a = obj.m_ambient[3];
    return c;
}

// The GX state parts draw with.
static void SetState(bool weapon) {
    GXColor fogColor;
    GXClearVtxDesc();
    GXSetVtxDesc(0, 1);  // GX_VA_PNMTXIDX, GX_DIRECT
    GXSetVtxAttrFmt(1, 9, 1, 3, 14);   // pos xyz s16
    GXSetVtxAttrFmt(1, 10, 0, 3, 15);  // nrm s16
    GXSetVtxDesc(13, 3);  // GX_VA_TEX0, GX_INDEX16
    GXSetVtxAttrFmt(1, 13, 1, 3, 14);  // st s16
    GXSetNumChans(1);
    GXSetNumTevStages(1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    GXSetTevOrder(0, 0, 0, 4);
    GXSetTevOp(0, 0);
    if (weapon) {
        GXSetFog(0, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);
    } else {
        fogColor.r = g_pFog->m_color.r;
        fogColor.g = g_pFog->m_color.g;
        fogColor.b = g_pFog->m_color.b;
        fogColor.a = 0xFF;
        GXSetFog(g_GCFogType[g_pFog->m_enabled], g_pFog->m_start, g_pFog->m_range, g_NearPlane, g_FarPlane,
                 fogColor);
    }
    GXSetBlendMode(1, 4, 5, 5);
    GXSetAlphaCompare(7, 0, 0, 7, 0);
    GXSetZCompLoc(1);
    GXSetZMode(1, 3, 1);
    GXSetCullMode(0);
}

// Leaves GX as the bins after these have always had it.
static void EndState() {
    GXColor fogColor;
    f32 identity[3][4];
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
    GXSetFog(0, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);
    PSMTXIdentity(identity);
    for (int i = 0; i < 30; i += 3) {
        GXLoadNrmMtxImm(identity, i);
    }
}

int CPartBin::Render(CDmaPacket& packet, void* data) {
    DrawnPart* drawn = (DrawnPart*)packet.m_ptr;
    drawn->character = (DrawnCharacter*)data;
    drawn->texture = m_texture;
    packet.m_ptr += sizeof(DrawnPart);
    return 0;
}

static int AddObject(const DrawnCharacter& character) {
    const DMRenderObject_T& state = character.state;
    NativeObject object = {};
    object.id = character.id;
    object.slot = character.slot;
    object.world = character.world;
    object.projection = character.proj;
    object.bones = state.m_clusterMatrices;
    object.numBones = state.m_model->m_numClusters;
    if (state.m_parts[0].m_blended != NULL) {
        object.blended = (const short(*)[6])state.m_parts[0].m_blended;
        object.numBlended = state.m_parts[0].m_numBlended;
    }
    const Lights lights = LightsOn(state);
    object.numLights = lights.count;
    for (int l = 0; l < lights.count; l++) {
        memcpy(object.lightDir[l], state.m_lightDir[lights.from[l]], sizeof(object.lightDir[l]));
        memcpy(object.lightColor[l], &lights.color[l], sizeof(object.lightColor[l]));
    }
    const GXColor ambient = AmbientColor(state);
    const GXColor white = {0xFF, 0xFF, 0xFF, ambient.a};
    memcpy(object.ambient, &ambient, sizeof(object.ambient));
    memcpy(object.material, lights.count != 0 ? &white : &ambient, sizeof(object.material));
    return NativeObjectAdd(&object);
}

// Whether the bins now linking draw their parts themselves (CDMRenderBin::Link).
static bool s_oldDraws = true;
static bool s_sceneDraws;  // and the scene has drawn them too, to be compared

// The scene renderer draws every part queued under `parent`, in the order they
// would link. False if it can't yet.
static bool DrawInScene(const CDMRenderBin& parent, bool weapon) {
    f32 view[3][4];
    g_View.GetGAMECUBEMatrix34(view);
    SetState(weapon);
    if (NativeObjectsBegin(weapon ? NATIVE_PART_WEAPON : NATIVE_PART_CHARACTERS, view, 1) == 0) {
        return false;
    }
    CTexture* texture = NULL;  // the last one: a part without draws with it
    bool any = false;
    for (CRenderBin* bin = parent.m_pChildren; bin != NULL; bin = bin->m_pNext) {
        if (bin->m_count == 0) {
            continue;  // (and the finish bin, which is no part)
        }
        CPartBin* part = (CPartBin*)bin;
        for (CDmaTag* tag = ADDR_TO_PTR(CDmaTag, bin->m_count); tag != NULL; tag = tag->m_next) {
            const DrawnPart* drawn = (const DrawnPart*)tag->m_data;
            if (!any || (drawn->texture != NULL && drawn->texture != texture)) {
                any = true;
                texture = drawn->texture;
                NativeObjectMaterial(texture != NULL ? &texture->m_texObj : NULL,
                                     texture != NULL && texture->m_isCI != 0 ? &texture->m_tlut : NULL, 0, 0);
            }
            DrawnCharacter& character = *drawn->character;
            if (character.object < 0) {
                character.object = AddObject(character);
            }
            NativeObjectPiece(part->m_native, character.object);
        }
    }
    NativeObjectsEnd();
    if (texture != NULL) {
        CDmaPacket none;
        texture->Load(none, NULL);
    }
    EndState();
    return true;
}

void CPartBin::Link(CDmaTag* tag, CDmaPacket& packet) {
    if (!s_oldDraws) {
        return;
    }
    GXLightObj lights[3];
    f32 nrm[3][4];
    f32 proj[7];

    NativeOldOnly(s_sceneDraws);
    // Indexed s16 positions and normals, skinned by up to ten matrices.
    SetState((m_flags & DMESHPART_WEAPON) != 0);
    NativeMeshBin((m_flags & DMESHPART_WEAPON) ? NATIVE_BIN_VIEWMODEL : NATIVE_BIN_CHARACTER);

    for (; tag != NULL; tag = tag->m_next) {
        GXGetProjectionv(proj);
        const DrawnPart* drawn = (const DrawnPart*)tag->m_data;
        DrawnCharacter& character = *drawn->character;
        const DMRenderObject_T* obj = &character.state;
        CDMesh* mesh = obj->m_model;
        if (character.cameraBones == NULL) {
            const int count = mesh->m_numClusters;
            character.cameraBones = CDMesh::FrameMatrices(count);
            for (int i = 0; i < count; i++) {
                CMatrix bone;
                bone.Ident();
                for (int r = 0; r < 4; r++) {
                    for (int c = 0; c < 3; c++) {
                        bone.m[r][c] = obj->m_clusterMatrices[i][c][r];
                    }
                }
                bone.Multiply(bone, obj->m_localToCamera);
                bone.GetGAMECUBEMatrix34(character.cameraBones[i]);
            }
        }
        float (*matrices)[3][4] = character.cameraBones;
        GXSetProjection(character.proj, GX_PERSPECTIVE);
        // A morphed object draws its own copy of the list, with the
        // vertices inline.
        u8* morphed = NULL;
        u32 morphedSize = 0;
        if (obj->m_parts[0].m_blended != NULL) {
            morphedSize = DMMorphWriteList(obj, &morphed);
        }
        if (morphed != NULL) {
            GXSetVtxDesc(9, 1);
            GXSetVtxDesc(10, 1);
        } else {
            GXSetVtxDesc(9, 3);
            GXSetVtxDesc(10, 3);
        }
        GXSetArray(9, mesh->m_positions, 6);
        GXSetArray(10, mesh->m_normals, 6);
        GXSetArray(13, mesh->m_texCoords, 4);
        GXSetArray(21, matrices, 0x30);  // GX_POS_MTX_ARRAY
        GXInvalidateVtxCache();

        const Lights on = LightsOn(*obj);
        for (int l = 0; l < on.count; l++) {
            const f32* dir = obj->m_lightDir[on.from[l]];
            GXInitLightColor(&lights[l], on.color[l]);
            GXInitLightPos(&lights[l], dir[0], dir[1], dir[2]);
            GXLoadLightObjImm(&lights[l], 1 << l);
        }
        const GXColor ambColor = AmbientColor(*obj);
        GXSetChanAmbColor(4, ambColor);  // GX_COLOR0A0
        if (on.count != 0) {
            const GXColor matColor = {0xFF, 0xFF, 0xFF, ambColor.a};
            GXSetChanMatColor(4, matColor);
            GXSetChanCtrl(4, 1, 0, 0, (1 << on.count) - 1, 2, 2);  // lit, clamped diffuse
        } else {
            GXSetChanMatColor(4, ambColor);
            GXSetChanCtrl(4, 0, 0, 0, 0, 0, 2);
        }
        if (drawn->texture != NULL) {
            drawn->texture->Load(packet, NULL);
        }
        PPCSync();

        for (u32 i = 0; i < m_numLists; i++) {
            CDMeshDisplayList* list = &m_lists[i];
            for (int j = 0; j < list->numMatrices; j++) {
                u8 matrix = list->matrices[j];
                GXLoadPosMtxIndx(matrix, j * 3);
                PSMTXInvXpose(matrices[matrix], nrm);
                GXLoadNrmMtxImm(nrm, j * 3);
            }
            if (morphed != NULL) {
                GXCallDisplayList(morphed, morphedSize);
            } else {
                GXCallDisplayList(list->data, list->size << 5);
            }
        }
        GXSetProjectionv(proj);
    }

    EndState();
    NativeMeshBin(NATIVE_BIN_NONE);
    NativeOldOnly(0);
}

bool CDMRenderBin::IsUsed() {
    return m_used;
}

void CDMRenderBin::Link(CDmaTag*, CDmaPacket&) {
    m_used = false;
    if (m_type == 8) {
        _finish_draw_weapon = true;
    }
    if (m_type != 8) {
        _finish_draw = true;
    }
    if (m_type == 8) {
        // Clear z so the weapon draws over the world.
        static const GXColor clear = {0, 0, 0, 0};
        GXSetZMode(1, 3, 1);
        GXSetColorUpdate(0);
        GXSetCopyClear(clear, 0xFFFFFF);
        // Before the copy, which then isn't taken for the frame's end.
        NativeDrawClass(NATIVE_DRAW_VIEWMODEL);
        GXCopyDisp(g_screen.m_pDrawBuffer, 1);
        GXSetColorUpdate(1);
    }
    // Its parts link right after.
    const bool weapon = m_type == 8;
    const int by = NativePartBy(weapon ? NATIVE_PART_WEAPON : NATIVE_PART_CHARACTERS);
    s_sceneDraws = (by & NATIVE_BY_SCENE) != 0 && DrawInScene(*this, weapon);
    s_oldDraws = (by & NATIVE_BY_OLD) != 0 || !s_sceneDraws;
}

float (*CDMesh::FrameMatrices(int count))[3][4] {
    return (float(*)[3][4])_renderList->Allocate(count * sizeof(float[3][4]));
}

int CPart::Render(CDmaPacket&, void*) {
    return 0;
}

void CPartBin::Init() {
    field_0xC = 0;
    m_count = 0;
}

void CDMesh::Draw(CDrawContext& ctx, DMRenderObject_T* obj) {
    g_pFog = (CFog*)ctx.field_0xD8;
    g_NearPlane = ((CCamera*)ctx.m_pCamera)->m_near;
    g_FarPlane = ((CCamera*)ctx.m_pCamera)->m_far;
    g_View = *ctx.m_pView;
    // Once per frame each top-level bin queues its finish bin.
    if (!(m_flags & DMESH_WEAPON)) {
        _DMRenderBin.m_used = true;
        if (_finish_draw) {
            _finish_draw = false;
            _renderList->Render(_finish_bin, NULL);
        }
    } else {
        _DMRenderBinWeapon.m_used = true;
        if (_finish_draw_weapon) {
            _finish_draw_weapon = false;
            _renderList->Render(_finish_bin_weapon, NULL);
        }
    }

    DrawnCharacter* drawn = (DrawnCharacter*)_renderList->Allocate(sizeof(DrawnCharacter));
    drawn->id = ctx.m_objectId;
    drawn->slot = ctx.m_objectSlot;
    memcpy(drawn->world, ctx.m_pWorld->m, sizeof(drawn->world));
    memcpy(drawn->proj, ctx.m_pProj->m, sizeof(drawn->proj));
    memcpy(&drawn->state, obj, sizeof(drawn->state));
    drawn->cameraBones = NULL;
    drawn->object = -1;
    DMGeomPartData_T* data = obj->m_parts;
    for (u32 i = 0; i < (u32)obj->m_numParts; i++, data++) {
        _renderList->Render(m_parts[data->m_part], drawn);
    }
}

// Looks up each part's texture by name. The player's body and head
// textures (and in multiplayer the GI's) are left for the sleeve texture.
void CDMesh::BindTextures(CTexturePack* pack, char*) {
    for (u32 i = 0; i < m_numParts; i++) {
        char* name = m_textureNames[(u32)PTR_TO_ADDR(m_parts[i].m_texture)];
        bool body = stricmp(name, "mohf_body") == 0;
        bool head = stricmp(name, "mohf_head") == 0;
        bool gi = false;
        if (g_bInMultiplayerMode && stricmp(name, "gi_256") == 0) {
            gi = true;
        }
        if (!body && !head && !gi) {
            m_parts[i].m_texture = pack != NULL ? pack->FindTexture(name) : NULL;
            m_parts[i].m_flags &= ~DMESHPART_SLEEVE;
        } else {
            m_parts[i].m_flags |= DMESHPART_SLEEVE;
            if (gi) {
                m_parts[i].m_flags |= DMESHPART_SLEEVE;  // as the original: the same flag again
            }
        }
    }
    m_flags |= DMESH_TEXTURES_BOUND;
}

// Maps the mesh's joints to the skeleton's: the clusters' joints and the
// base pose (12.4 in the file) move to skeleton order.
void CDMesh::BindSkeleton(CharSkel_t* skel) {
    s8 jointMap[0x80];
    CharOrient3_t pose[130];

    if (m_flags & DMESH_SKELETON_BOUND) {
        return;
    }
    for (u32 i = 0; i < m_numJoints; i++) {
        int joint = CharSkelGetJointByName(skel, m_jointNames[i]);
        if (joint >= 0) {
            jointMap[i] = joint;
        } else {
            jointMap[i] = -1;
        }
    }
    for (u32 i = 0; i < (u32)m_numClusters; i++) {
        u8 joint = m_clusters[i].m_joint;
        if (jointMap[joint] == -1) {
            // Not fatal: the cluster then reads past the skeleton's joints.
            DebugMsg("ERROR: Skeleton node '%s' not found in skeleton for model '%s'\n", m_jointNames[joint], m_name);
        }
        m_clusters[i].m_joint = jointMap[m_clusters[i].m_joint];
        m_clusters[i].m_matrix = skel->joints[m_clusters[i].m_joint].node->parent->index;
    }
    if (field_0x5 == 1) {
        memcpy(pose, m_basePose, m_numJoints * sizeof(CharOrient3_t));
        for (u32 i = 0; i < m_numJoints; i++) {
            if (jointMap[i] != -1) {
                CharOrient3_t* dst = &m_basePose[jointMap[i]];
                dst->x = pose[i].x >> 4;
                dst->y = pose[i].y >> 4;
                dst->z = pose[i].z >> 4;
            }
        }
    }
    m_flags |= DMESH_SKELETON_BOUND;
}

// Relocates the loaded mesh, makes its parts render bins and links them
// under the world's or the weapon's bin.
void CDMesh::Init(bool weapon) {
    CDMeshPart* prev = NULL;
    DMeshFromBigEndian(this);

    m_flags |= weapon ? DMESH_WEAPON : 0;
    if (m_flags & DMESH_INIT) {
        return;
    }
    int base = (int)PTR_TO_ADDR(this);
    offsetPtr(m_clusters, base);
    offsetPtr(m_parts, base);
    // A CPartBin doesn't fit in the file's 0x38-byte part record natively, so
    // the parts are separate objects built from the records.
    {
        const DMeshPartRecord* records = (const DMeshPartRecord*)m_parts.get();
        CDMeshPart* parts = (CDMeshPart*)operator new(m_numParts * sizeof(CDMeshPart));
        for (u32 i = 0; i < m_numParts; i++) {
            CDMeshPart* part = new (&parts[i]) CPartBin;
            part->unk_0x20 = records[i].unk_0x20;
            part->m_flags = records[i].m_flags;
            part->m_texture = ADDR_TO_PTR(CTexture, records[i].m_texture);  // an index until BindTextures
            part->m_numLists = records[i].m_numLists;
            part->m_lists = records[i].m_lists.addr() != 0 ? ADDR_TO_PTR(CDMeshDisplayList, records[i].m_lists.addr() + base) : NULL;
            part->field_0x34 = records[i].field_0x34.addr() != 0 ? ADDR_TO_PTR(void, records[i].field_0x34.addr() + base) : NULL;
        }
        m_parts = parts;
    }
    offsetPtr(m_textureNames, base);
    offsetPtr(m_nodes, base);
    offsetPtr(m_variants, base);
    offsetPtr(m_partIndices, base);
    offsetPtr(m_jointNames, base);
    offsetPtr(m_basePose, base);
    offsetPtr(m_positions, base);
    offsetPtr(m_normals, base);
    offsetPtr(m_texCoords, base);
    DCStoreRange(m_positions, m_numPositions * 6);
    DCStoreRange(m_normals, m_numNormals * 6);
    DCStoreRange(m_texCoords, m_numTexCoords * 4);
    if (m_numParts > 1 && (m_parts[1].m_flags & DMESHPART_MORPH)) {
        m_flags |= DMESH_MORPH;
    }

    for (u32 i = 0; i < m_numParts; i++) {
        CDMeshPart* part = &m_parts[i];  // built above
        std::vector<NativeSkinList> lists;
        for (u32 j = 0; j < part->m_numLists; j++) {
            CDMeshDisplayList& list = part->m_lists[j];
            offsetPtr(list.data, base);
            NativeMeshForget(list.data);
            NativeSkinList native = {list.data, (u32)list.size << 5, list.matrices, list.numMatrices};
            lists.push_back(native);
        }
        // (A morph mesh draws part 0 alone; the others are its targets.)
        part->m_native = 0;
        if (i == 0 || !(m_flags & DMESH_MORPH)) {
            part->m_native = NativeSkinLoad(lists.data(), (int)lists.size(), m_positions, m_normals, m_texCoords);
        }
        if (!(m_flags & DMESH_MORPH)) {
            if (prev != NULL) {
                prev->m_pNext = part;
            }
            part->m_pPrev = prev;
            prev = part;
        }
        if (m_flags & DMESH_WEAPON) {
            part->m_flags |= DMESHPART_WEAPON;
        }
    }

    if (m_numParts != 0) {
        CRenderBin* next;
        if (weapon) {
            next = _DMRenderBinWeapon.m_pChildren;
            _DMRenderBinWeapon.m_pChildren = m_parts;
        } else {
            next = _DMRenderBin.m_pChildren;
            _DMRenderBin.m_pChildren = m_parts;
        }
        // Morph meshes only draw part 0.
        if (m_flags & DMESH_MORPH) {
            m_parts->m_pNext = next;
            if (next != NULL) {
                next->m_pPrev = m_parts;
            }
        } else {
            m_parts[m_numParts - 1].m_pNext = next;
            if (next != NULL) {
                next->m_pPrev = &m_parts[m_numParts - 1];
            }
        }
    }
    m_flags |= DMESH_INIT;
}

void CDMesh::InitClass(CRenderList* list) {
    _renderList = list;
    list->Register(_DMRenderBin);
    _renderList->Register(_DMRenderBinWeapon);
    _DMRenderBin.m_pChildren = &_finish_bin;
    _DMRenderBinWeapon.m_pChildren = &_finish_bin_weapon;
}
