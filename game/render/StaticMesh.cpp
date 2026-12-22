// staticmesh: static meshes and their drawing. Each Draw culls the mesh's
// node tree against the camera frustum, queues the visible chunks on their
// material bins and has the render list record them, with the mesh's place and
// lights once (DrawnMesh). The bins' parent then hands them all to the scene
// renderer, or each bin draws them as display lists. Mirrors the compartment
// code.
#include "render/StaticMesh.h"
#include "frontline/hooks.h"
#include "frontline/render.h"
#include "frontline/scene.h"

#include "render/RenderList.h"
#include "render/RenderBin.h"
#include "render/DrawContext.h"
#include "render/Camera.h"
#include "render/Fog.h"
#include "render/Light.h"
#include "render/LevelLight.h"
#include "math/Matrix.h"
#include "render/Shape.h"
#include "render/GXStore.h"
#include "core/GameConfig.h"
#include "core/OffsetPtr.h"
#include "dolphin/gx.h"
#include "dolphin/os.h"
#include "string.h"
#include "math.h"

static int g_GCFogType[4] = {0, 2, 4, 5};  // GX_FOG_NONE, LIN, EXP, EXP2 by CFog type

static CMatrix g_ActualWorldToCameraMatrix;  // the view
f32 g_LightParam[8][3];
static CMshSimpleBin g_MshSimpleBin(3);
static CMshSimpleBin g_MshSimpleAlphaBin(7);

static CRenderList* g_pRenderList;
static CScreen* g_pScreen;
static BPDLightVolume* g_pLightVolume;
static bool g_bAllowLighting;
static CDrawContext* g_pContext;
static CFrustum* g_pFrustum;
static CFog* g_pFog;
static const CMatrix* g_pModelToWorld;
bool g_bCacheLightParam;
static int g_CurrState;  // 1 opaque, 2 alpha: emitted before the next chunk
static CMSHMatBin* g_CurrMaterial;
static f32 g_NearPlane;
static f32 g_FarPlane;

enum { LIGHT_AMBIENT = 6 };

// A mesh drawn this frame, in the render list's memory.
struct DrawnMesh {
    u32 id, slot;  // CDrawContext::m_objectId, m_objectSlot
    f32 world[4][4];
    f32 modelView[3][4];
    f32 lights[8][3];  // UpdateLightingParams
    int object;        // its number for the scene renderer in the pass `pass`
    u32 pass;          // (0: it has none yet)
};
static DrawnMesh* g_pDrawn;  // the mesh being drawn

// What a bin records for a chunk; ended by a null mesh. The first of a mesh's
// opaque or alpha chunks has the state to draw them with before it (its value,
// 1 opaque or 2 alpha, in `mesh`'s place).
struct ChunkRecord {
    PTR32(DrawnMesh) mesh;
    PTR32(MSHChunk) chunk;
};

int CStaticAnimMesh::ticksPerFrame() const {
    return m_anim->m_ticksPerFrame;
}

int CStaticAnimMesh::numFrames() const {
    return m_anim->m_numFrames;
}

void CStaticAnimMesh::Init(void* data, bool relocate) {
    m_anim = (StaticAnimMesh*)data;
    if (relocate) {
        StaticAnimMesh* anim = m_anim;
        StaticAnimMeshFromBigEndian(anim);
        offsetPtr(anim->m_frames, (int)PTR_TO_ADDR(anim));
        for (int i = 0; i < m_anim->m_numFrames; i++) {
            offsetPtr(m_anim->m_frames[i], (int)PTR_TO_ADDR(anim));
            m_pData = m_anim->m_frames[i];
            CStaticMesh::Init();
        }
    }
    m_pData = m_anim->m_frames[0];
}

// Draws frame `frame`.
void CStaticAnimMesh::Draw(CDrawContext& ctx, int frame) {
    m_pData = m_anim->m_frames[frame];
    CStaticMesh::Draw(ctx, frame);
    m_pData = m_anim->m_frames[0];
}

CStaticAnimMesh::~CStaticAnimMesh() {}

// The GX state chunks draw with. Later bins take some of it too (the fog, for
// one), whoever draws the chunks.
static void SetState(bool blended) {
    GXClearVtxDesc();
    GXSetVtxAttrFmt(0, 9, 1, 4, 0);   // xyz f32
    GXSetVtxAttrFmt(0, 10, 0, 1, 0);  // normal s8
    GXSetVtxAttrFmt(0, 11, 1, 5, 0);  // rgba8
    GXSetVtxAttrFmt(0, 13, 1, 4, 0);  // st f32
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(0, 0, 4, 60, 0, 125);
    GXSetColorUpdate(1);
    GXSetNumTevStages(1);
    GXSetTevOp(0, 0);
    GXSetTevOrder(0, 0, 0, 4);
    GXColor fogColor;
    fogColor.r = g_pFog->m_color.r;
    fogColor.g = g_pFog->m_color.g;
    fogColor.b = g_pFog->m_color.b;
    fogColor.a = 0xFF;
    GXSetFog(g_GCFogType[g_pFog->m_enabled], g_pFog->m_start, g_pFog->m_range, g_NearPlane, g_FarPlane, fogColor);
    if (!blended) {
        GXSetBlendMode(1, 1, 0, 5);
        GXSetZCompLoc(0);
        GXSetAlphaCompare(4, 0xA0, 0, 7, 0);
    } else {
        GXSetBlendMode(1, 4, 5, 5);
        GXSetZCompLoc(1);
        GXSetAlphaCompare(7, 0, 0, 7, 0);
    }
    GXSetZMode(1, 3, !blended);
}

// Leaves GX as the bins after these have always had it.
static void EndState() {
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
    f32 view[3][4];
    g_ActualWorldToCameraMatrix.GetGAMECUBEMatrix34(view);
    GXLoadPosMtxImm(view, 0);
}

static void LoadMaterial(CMSHMatBin* material) {
    GXSetCullMode((material->m_flags & MSHMAT_TWO_SIDED) ^ 1);
    if (material->m_hasTlut != 0) {
        GXLoadTlut(&material->m_tlut, 0);
    }
    GXLoadTexObj(&material->m_texObj, 0);
}

// The mesh's lights as colors and directions, and what they light.
static int AddObject(const DrawnMesh& mesh) {
    NativeObject object = {};
    object.id = mesh.id;
    object.slot = mesh.slot;
    object.world = mesh.world;
    const bool corrected = NativeCorrectedLighting() != 0;
    for (int n = 0; n < 3; n++) {
        const f32* color = mesh.lights[3 + n];
        if (color[0] == 0.0f && color[1] == 0.0f && color[2] == 0.0f) {
            continue;
        }
        const int l = object.numLights++;
        for (int c = 0; c < 3; c++) {
            object.lightColor[l][c] = (u8)(int)color[c];
        }
        object.lightColor[l][3] = 0xFF;
        // (The original lights props in their own space, from the directions
        // as places in the camera's.)
        const f32* dir = mesh.lights[n];
        for (int r = 0; r < 3; r++) {
            const f32* m = mesh.modelView[r];
            object.lightDir[l][r] = corrected ? m[0] * dir[0] + m[1] * dir[1] + m[2] * dir[2] : dir[r];
        }
    }
    for (int c = 0; c < 3; c++) {
        object.ambient[c] = (u8)(int)mesh.lights[LIGHT_AMBIENT][c];
        object.material[c] = object.numLights != 0 ? 0xAC : object.ambient[c];
    }
    object.ambient[3] = object.material[3] = 0xFF;
    return NativeObjectAdd(&object);
}

// Whether the bins now linking draw their chunks themselves (CMshSimpleBin::Link).
static bool s_oldDraws = true;
static bool s_sceneDraws;  // and the scene has drawn them too, to be compared

// The scene renderer draws every chunk queued on `parent`'s materials, in the
// order they would link. False if it can't yet.
static bool DrawInScene(const CMshSimpleBin& parent, bool blended) {
    f32 view[3][4];
    g_ActualWorldToCameraMatrix.GetGAMECUBEMatrix34(view);
    static u32 pass = 0;  // counted up; a mesh can be in both, opaque and blended
    pass++;
    SetState(blended);
    if (NativeObjectsBegin(NATIVE_PART_PROPS, view, blended) == 0) {
        return false;
    }
    CMSHMatBin* textured = NULL;  // the last with a texture: one without draws with it
    for (CRenderBin* bin = parent.m_pChildren; bin != NULL; bin = bin->m_pNext) {
        if (bin->m_count == 0) {
            continue;
        }
        CMSHMatBin* material = (CMSHMatBin*)bin;
        if (material->m_shape != NULL) {
            textured = material;
        }
        NativeObjectMaterial(textured != NULL ? &textured->m_texObj : NULL,
                             textured != NULL && textured->m_hasTlut != 0 ? &textured->m_tlut : NULL,
                             textured != NULL ? (textured->m_flags & MSHMAT_TWO_SIDED) ^ 1 : 0,
                             (material->m_flags & MSHMAT_UNLIT) != 0);
        for (CDmaTag* tag = ADDR_TO_PTR(CDmaTag, bin->m_count); tag != NULL; tag = tag->m_next) {
            for (const ChunkRecord* record = (const ChunkRecord*)tag->m_data; record->mesh != NULL; record++) {
                if (record->mesh.addr() <= 2) {
                    continue;  // a state marker
                }
                DrawnMesh& mesh = *record->mesh;
                if (mesh.pass != pass) {
                    mesh.pass = pass;
                    mesh.object = AddObject(mesh);
                }
                NativeObjectPiece(record->chunk->m_native, mesh.object);
            }
        }
    }
    NativeObjectsEnd();
    if (textured != NULL) {
        LoadMaterial(textured);
    }
    EndState();
    return true;
}

// Draws the recorded chunks as display lists.
void CMSHMatBin::Link(CDmaTag* tag, CDmaPacket&) {
    if (!s_oldDraws) {
        return;
    }
    static GXLightObj light[3];
    static int CurIndexType = 0;  // 1 8-bit, 2 16-bit indices
    NativeOldOnly(s_sceneDraws);
    NativeMeshBin(NATIVE_BIN_PROP);
    for (; tag != NULL; tag = tag->m_next) {
        for (const ChunkRecord* record = (const ChunkRecord*)tag->m_data; record->mesh != NULL; record++) {
            if (record->mesh.addr() <= 2) {
                SetState(record->mesh.addr() == 2);
                g_CurrMaterial = NULL;
                CurIndexType = 0;
                continue;
            }

            const DrawnMesh& mesh = *record->mesh;
            GXLoadPosMtxImm(mesh.modelView, 0);
            const f32(*params)[3] = mesh.lights;
            if (!(m_flags & MSHMAT_UNLIT)) {
                u32 lightMask = 0;
                for (int n = 0; n < 3; n++) {
                    const f32* color = params[3 + n];
                    if (color[0] != 0.0f || color[1] != 0.0f || color[2] != 0.0f) {
                        GXColor c;
                        c.r = (u8)(int)color[0];
                        c.g = (u8)(int)color[1];
                        c.b = (u8)(int)color[2];
                        c.a = 0xFF;
                        GXInitLightColor(&light[n], c);
                        GXInitLightPos(&light[n], params[n][0], params[n][1], params[n][2]);
                        u32 id = 1 << n;
                        GXLoadLightObjImm(&light[n], id);
                        lightMask |= id;
                    }
                }
                GXColor amb;
                amb.r = (u8)(int)params[LIGHT_AMBIENT][0];
                amb.g = (u8)(int)params[LIGHT_AMBIENT][1];
                amb.b = (u8)(int)params[LIGHT_AMBIENT][2];
                amb.a = 0xFF;
                GXSetChanAmbColor(4, amb);
                GXColor mat = {0xAC, 0xAC, 0xAC, 0xFF};
                GXSetChanMatColor(4, mat);
                if (lightMask != 0) {
                    GXSetChanCtrl(4, 1, 0, 0, lightMask, 2, 2);
                } else {
                    GXSetChanMatColor(4, amb);
                    GXSetChanCtrl(4, 0, 0, 0, 0, 0, 2);
                }
            } else {
                GXColor white = {0xFF, 0xFF, 0xFF, 0xFF};
                GXSetChanAmbColor(4, white);
                GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
            }

            MSHChunk* chunk = record->chunk;
            MSHDisplayList* list = chunk->m_list;
            CMSHMatBin* material = chunk->m_material;
            if (list != NULL) {
                if (material->m_shape != NULL && material != g_CurrMaterial) {
                    g_CurrMaterial = material;
                    LoadMaterial(material);
                }
                if (list->m_flags & 1) {
                    if (CurIndexType != 1) {
                        GXSetVtxDesc(9, 2);   // GX_INDEX8
                        GXSetVtxDesc(10, 2);
                        GXSetVtxDesc(11, 2);
                        GXSetVtxDesc(13, 2);
                        CurIndexType = 1;
                    }
                } else if (CurIndexType != 2) {
                    GXSetVtxDesc(9, 3);  // GX_INDEX16
                    GXSetVtxDesc(10, 3);
                    GXSetVtxDesc(11, 3);
                    GXSetVtxDesc(13, 3);
                    CurIndexType = 2;
                }
                GXCallDisplayList(list->m_list, list->m_size);
            }
        }
    }
    EndState();
    NativeMeshBin(NATIVE_BIN_NONE);
    NativeOldOnly(0);
}

// Records this frame's chunks (the state marker first).
int CMSHMatBin::Render(CDmaPacket& packet, void*) {
    ChunkRecord* record = (ChunkRecord*)packet.m_ptr;
    if (g_CurrState != 0) {
        record->mesh = ADDR_TO_PTR(DrawnMesh, g_CurrState);
        record->chunk = NULL;
        record++;
        g_CurrState = 0;
    }
    while (m_chunks != NULL) {
        MSHChunk* chunk = m_chunks;
        record->mesh = g_pDrawn;
        record->chunk = chunk;
        record++;
        m_chunks = chunk->m_next;
        chunk->m_next = NULL;
    }
    record->mesh = NULL;
    record->chunk = NULL;
    record++;
    packet.m_ptr = (u8*)record;
    return 0;
}

void CMshSimpleBin::Init() {
    m_used = false;
    CUcodeRenderBin::Init();
}

bool CMshSimpleBin::IsUsed() {
    return m_used;
}

// Its materials link right after.
void CMshSimpleBin::Link(CDmaTag*, CDmaPacket&) {
    const int by = NativePartBy(NATIVE_PART_PROPS);
    s_sceneDraws = (by & NATIVE_BY_SCENE) != 0 && DrawInScene(*this, m_type == 7);
    s_oldDraws = (by & NATIVE_BY_OLD) != 0 || !s_sceneDraws;
}

// Queues the materials that collected chunks. The first records the mesh.
static inline void RenderMaterials(CMSHMatBin* materials, int count, CMshSimpleBin& parent) {
    for (int i = 0; i < count; i++) {
        if (materials[i].m_chunks != NULL) {
            if (g_pDrawn == NULL) {
                g_pDrawn = (DrawnMesh*)g_pRenderList->Allocate(sizeof(DrawnMesh));
                g_pDrawn->id = g_pContext->m_objectId;
                g_pDrawn->slot = g_pContext->m_objectSlot;
                g_pDrawn->pass = 0;
                memcpy(g_pDrawn->world, g_pModelToWorld->m, sizeof(g_pDrawn->world));
                CMatrix modelView;
                modelView.Multiply(*g_pModelToWorld, *g_pContext->m_pView);
                modelView.GetGAMECUBEMatrix34(g_pDrawn->modelView);
                UpdateLightingParams(g_pDrawn->lights);
            }
            parent.m_used = true;
            g_pRenderList->Render(materials[i], NULL);
        }
    }
}

void CStaticMesh::Draw(CDrawContext& ctx, int) {
    if (g_config.noStaticMeshes) {
        return;
    }
    g_pContext = &ctx;
    g_bCacheLightParam = false;
    g_bAllowLighting = m_lighting;
    g_NearPlane = ((CCamera*)ctx.m_pCamera)->m_near;
    g_FarPlane = ((CCamera*)ctx.m_pCamera)->m_far;
    g_pModelToWorld = ctx.m_pWorld;
    g_ActualWorldToCameraMatrix = *ctx.m_pView;
    g_pFrustum = &((CCamera*)ctx.m_pCamera)->m_frustum;
    g_pFog = (CFog*)ctx.field_0xD8;
    DrawNode(*m_pData->m_nodes, 0x3FF);
    g_pDrawn = NULL;
    g_CurrState = 1;
    RenderMaterials(m_pData->m_opaque, m_pData->m_numOpaque, g_MshSimpleBin);
    g_CurrState = 2;
    RenderMaterials(m_pData->m_alpha, m_pData->m_numAlpha, g_MshSimpleAlphaBin);
}

// Culls the node (moved to world space) against the frustum planes still
// straddled by its parent (`planes` bits), then queues its chunks or
// visits its children.
void CStaticMesh::DrawNode(MSHNode& node, unsigned long planes) {
    MSHNode world = node;
    g_pModelToWorld->TransformVector(world.m_axisX, node.m_axisX);
    g_pModelToWorld->TransformVector(world.m_axisY, node.m_axisY);
    g_pModelToWorld->TransformVector(world.m_axisZ, node.m_axisZ);
    g_pModelToWorld->TransformPoint(world.m_center, node.m_center);
    unsigned long clipped = 0;
    if (planes != 0) {
        for (int i = 0; i < FRUSTUM_NUM_PLANES; i++) {
            unsigned long bit = 1 << i;
            if (planes & bit) {
                const CPlane& plane = g_pFrustum->m_planes[i];
                f32 nx = plane.m_normal[0];
                f32 ny = plane.m_normal[1];
                f32 nz = plane.m_normal[2];
                CVector3 center = world.m_center;
                f32 radius = (f32)fabs(world.m_axisX.x * nx + world.m_axisX.y * ny + world.m_axisX.z * nz) +
                             (f32)fabs(world.m_axisY.x * nx + world.m_axisY.y * ny + world.m_axisY.z * nz) +
                             (f32)fabs(world.m_axisZ.x * nx + world.m_axisZ.y * ny + world.m_axisZ.z * nz);
                f32 dist = (nx * center.x + ny * center.y + nz * center.z) - plane.m_d;
                if (dist > radius) {
                    return;
                }
                if (dist >= -radius) {
                    clipped |= bit;
                }
            }
        }
    }
    node.m_drawFlags = 0;
    if (clipped & 0x3C1) {
        node.m_drawFlags |= MSHNODE_CLIPPED;
    }
    if (m_fogging) {
        node.m_drawFlags |= MSHNODE_FOGGED;
    }
    if (m_lighting) {
        node.m_drawFlags |= MSHNODE_LIT;
    }
    if (!m_lighting) {
        // (Permanently: the materials are shared by every user of the mesh.)
        for (int i = 0; i < m_pData->m_numOpaque; i++) {
            m_pData->m_opaque[i].m_flags |= MSHMAT_UNLIT;
        }
        for (int i = 0; i < m_pData->m_numAlpha; i++) {
            m_pData->m_alpha[i].m_flags |= MSHMAT_UNLIT;
        }
    }
    if (node.m_chunks != NULL) {
        if (!g_config.noStaticMeshes) {
            MSHChunk* chunk = node.m_chunks;
            for (int i = 0; i < node.m_numChunks; i++) {
                CMSHMatBin* material = chunk->m_material;
                chunk->m_next = material->m_chunks;
                material->m_chunks = chunk;
                chunk++;
            }
        }
    } else {
        if (node.m_children[0] != NULL) {
            DrawNode(*node.m_children[0], clipped);
        }
        if (node.m_children[1] != NULL) {
            DrawNode(*node.m_children[1], clipped);
        }
    }
}

// NULL for no level lighting.
void CStaticMesh::SetLightVolume(BPDLightVolume* volume) {
    g_pLightVolume = volume;
    g_bCacheLightParam = false;
    if (volume != NULL) {
        memset(g_LightParam, 0, sizeof(g_LightParam));
    }
}

void CStaticMesh::InitClass(CRenderList* renderList, CScreen* screen) {
    // (Never set, as the original.)
    static bool bReady = false;
    if (!bReady) {
        g_pScreen = screen;
        g_pRenderList = renderList;
        renderList->Register(g_MshSimpleBin);
        renderList->Register(g_MshSimpleAlphaBin);
        g_pLightVolume = NULL;
        memset(g_LightParam, 0, sizeof(g_LightParam));
    }
}

CStaticMesh::~CStaticMesh() {}

CStaticMesh::CStaticMesh(StaticMesh* data, bool relocate) {
    m_pData = data;
    m_lighting = 1;
    m_fogging = 1;
    if (relocate) {
        Init();
    }
}

// Builds a material bin in place and sets up its texture.
static inline void InitMaterial(CMSHMatBin* material, int base) {
    // Built and relocated by InitMaterials.
    ShapeFile* file = ShapeFileFromBigEndian(material->m_shape);
    if (file != NULL) {
        Shape* shape = (Shape*)((u8*)file + file->firstShape);
        // The pixels (0x10 bytes in) must be 32-byte aligned.
        if (((u32)PTR_TO_ADDR(shape) & 0x10) == 0x10) {
            u8* palette;
            if (shape->palette == 0) {
                palette = NULL;
            } else {
                palette = (u8*)shape + shape->palette;
                u8 type = SHAPE_TYPE(palette);
                if (type != 0x20 && type != 0x21 && (u8)(type - 0x30) > 1) {
                    if (type != 0x32) {
                        palette = NULL;
                    }
                }
            }
            material->m_hasTlut = palette != NULL;
            switch (shape->format) {
            case 0x16:
            case 0x1E: {
                u32 format = 6;  // GX_TF_RGBA8
                if (shape->format == 0x1E) {
                    format = 0xE;  // GX_TF_CMPR
                }
                GXInitTexObj(&material->m_texObj, shape->data, (u16)shape->width, (u16)shape->height, format,
                             (material->m_flags & MSHMAT_WRAP) != 0, (material->m_flags >> 3) & 1, 0);
                break;
            }
            case 0x18:
            case 0x19: {
                u32 format = 9;  // GX_TF_C8
                if (shape->format == 0x18) {
                    format = 8;  // GX_TF_C4
                }
                GXInitTexObjCI(&material->m_texObj, shape->data, (u16)shape->width, (u16)shape->height, format,
                               (material->m_flags & MSHMAT_WRAP) != 0, (material->m_flags >> 3) & 1, 0, 0);
                GXInitTlutObj(&material->m_tlut, palette + 0x10, 2, (u16)((Shape*)palette)->width);
                break;
            }
            default:
                OSReport("Unknown shape type\n");
                break;
            }
            NativeTextureMade(&material->m_texObj);
        }
    }
}

// Natively a CMSHMatBin doesn't fit in the file's 0x70-byte record, so the
// materials are separate objects built from the records; chunks that point at
// a record are pointed at its object after relocation.
struct NativeMaterials {
    u32 records;  // address of the first record
    int count;
    CMSHMatBin* objects;
};
static NativeMaterials s_nativeOpaque, s_nativeAlpha;

static CMSHMatBin* NativeMaterialFor(PTR32(CMSHMatBin) record) {
    const NativeMaterials* sets[2] = {&s_nativeOpaque, &s_nativeAlpha};
    for (int s = 0; s < 2; s++) {
        u32 offset = record.addr() - sets[s]->records;
        if (offset < (u32)sets[s]->count * sizeof(MSHMaterialRecord)) {
            return &sets[s]->objects[offset / sizeof(MSHMaterialRecord)];
        }
    }
    return record;
}

// Builds the materials and links them as siblings; returns the array.
static CMSHMatBin* InitMaterials(PTR32(CMSHMatBin) records, int count, NativeMaterials& set, int base) {
    set.records = records.addr();
    set.count = count;
    set.objects = count != 0 ? (CMSHMatBin*)operator new(count * sizeof(CMSHMatBin)) : NULL;
    CMSHMatBin* prev = NULL;
    for (int i = 0; i < count; i++) {
        const MSHMaterialRecord* record = (const MSHMaterialRecord*)records.get() + i;
        CMSHMatBin* material = new (&set.objects[i]) CMSHMatBin;
        material->m_flags = record->m_flags;
        material->m_shape =
            record->m_shape.addr() != 0 ? ADDR_TO_PTR(ShapeFile, record->m_shape.addr() + base) : NULL;
        InitMaterial(material, base);
        if (prev != NULL) {
            prev->m_pNext = material;
        }
        material->m_pPrev = prev;
        prev = material;
    }
    return set.objects;
}

// Relocates a display list and writes its array setup commands.
static inline void InitDisplayList(MSHDisplayList* list, int base) {
    offsetPtr(list->m_positions, base);
    offsetPtr(list->m_normals, base);
    offsetPtr(list->m_texCoords, base);
    offsetPtr(list->m_colors, base);
    offsetPtr(list->m_list, base);
    u8* cmd = (u8*)list->m_list;
    // CP array bases (physical) and strides: position, normal, color, tex0.
    cmd[0x00] = 8;
    cmd[0x01] = 0xA0;
    GX_STORE32(cmd + 0x02, (u32)PTR_TO_ADDR(list->m_positions) & 0x3FFFFFFF);
    cmd[0x06] = 8;
    cmd[0x07] = 0xB0;
    GX_STORE32(cmd + 0x08, 12);
    cmd[0x0C] = 8;
    cmd[0x0D] = 0xA1;
    GX_STORE32(cmd + 0x0E, (u32)PTR_TO_ADDR(list->m_normals) & 0x3FFFFFFF);
    cmd[0x12] = 8;
    cmd[0x13] = 0xB1;
    GX_STORE32(cmd + 0x14, 3);
    cmd[0x18] = 8;
    cmd[0x19] = 0xA2;
    GX_STORE32(cmd + 0x1A, (u32)PTR_TO_ADDR(list->m_colors) & 0x3FFFFFFF);
    cmd[0x1E] = 8;
    cmd[0x1F] = 0xB2;
    GX_STORE32(cmd + 0x20, 4);
    cmd[0x24] = 8;
    cmd[0x25] = 0xA4;
    GX_STORE32(cmd + 0x26, (u32)PTR_TO_ADDR(list->m_texCoords) & 0x3FFFFFFF);
    cmd[0x2A] = 8;
    cmd[0x2B] = 0xB4;
    GX_STORE32(cmd + 0x2C, 8);
    // Then the triangles (a strip or a list) of m_size vertices.
    cmd[0x30] = 0;
    cmd[0x31] = (list->m_flags & 4) ? 0x98 : 0x90;
    GX_STORE16(cmd + 0x32, list->m_size);
    int indexSize = 8;
    if (list->m_flags & 1) {
        indexSize = 4;
    }
    int size = list->m_size * indexSize + 0x34;
    if (size & 0x1F) {
        size += 0x20 - (size & 0x1F);
    }
    list->m_size = size;
    DCFlushRange(list->m_list, 0x34);
}

// Relocates the mesh file, builds its materials and links them into the
// ucode bins.
void CStaticMesh::Init() {
    StaticMeshFromBigEndian(m_pData);
    int base = (int)PTR_TO_ADDR(m_pData);
    offsetPtr(m_pData->m_opaque, base);
    offsetPtr(m_pData->m_alpha, base);
    offsetPtr(m_pData->m_chunks, base);
    offsetPtr(m_pData->m_nodes, base);
    offsetPtr(m_pData->m_hardPoints, base);
    m_pData->m_opaque = InitMaterials(m_pData->m_opaque, m_pData->m_numOpaque, s_nativeOpaque, base);
    m_pData->m_alpha = InitMaterials(m_pData->m_alpha, m_pData->m_numAlpha, s_nativeAlpha, base);
    MSHChunk* chunk = m_pData->m_chunks;
    for (int i = 0; i < m_pData->m_numChunks; i++) {
        offsetPtr(chunk->m_node, base);
        offsetPtr(chunk->m_material, base);
        chunk->m_material = NativeMaterialFor(chunk->m_material);
        offsetPtr(chunk->m_list, base);
        chunk->m_native = 0;
        if (chunk->m_list != NULL) {
            MSHDisplayList* list = chunk->m_list;
            InitDisplayList(list, base);
            NativeMeshForget(list->m_list);
            NativeStrip piece;
            piece.list = list->m_list;
            piece.positions = list->m_positions;
            piece.normals = list->m_normals;
            piece.colors = list->m_colors;
            piece.texCoords = list->m_texCoords;
            piece.wide = !(list->m_flags & 1);
            chunk->m_native = NativePropLoad(&piece);
        }
        chunk++;
    }
    MSHNode* node = m_pData->m_nodes;
    for (int i = 0; i < m_pData->m_numNodes; i++) {
        offsetPtr(node->m_children[0], base);
        offsetPtr(node->m_children[1], base);
        offsetPtr(node->m_chunks, base);
        node++;
    }
    // Prepend the materials to the ucode bins' children.
    if (m_pData->m_opaque != NULL) {
        CRenderBin* rest = g_MshSimpleBin.m_pChildren;
        g_MshSimpleBin.m_pChildren = m_pData->m_opaque;
        m_pData->m_opaque[m_pData->m_numOpaque - 1].m_pNext = rest;
    }
    if (m_pData->m_alpha != NULL) {
        CRenderBin* rest = g_MshSimpleAlphaBin.m_pChildren;
        g_MshSimpleAlphaBin.m_pChildren = m_pData->m_alpha;
        m_pData->m_alpha[m_pData->m_numAlpha - 1].m_pNext = rest;
    }
}

void CStaticMesh::Init(void* data, bool relocate) {
    m_pData = (StaticMesh*)data;
    if (relocate) {
        Init();
    }
}

// Writes the mesh's light parameters (computed once per mesh draw): the
// light volume's directional lights (into the mesh's space) and ambient,
// plus the strongest nearby dynamic light in place of the third.
void UpdateLightingParams(f32 (*out)[3]) {
    if (g_pLightVolume != NULL && g_bAllowLighting) {
        if (!g_bCacheLightParam) {
            g_bCacheLightParam = true;
            CMatrix worldToModel;
            worldToModel.FastInverse(*g_pModelToWorld);
            int numLights = 0;
            BPDLight* light = g_pLightVolume->lights;
            f32(*param)[3] = g_LightParam;
            for (int i = 0; i < g_pLightVolume->numLights; i++) {
                switch (light->type) {
                case BPD_LIGHT_AMBIENT:
                    g_LightParam[LIGHT_AMBIENT][0] = 255.0f * (2.0f * light->color[0]) * light->intensity;
                    g_LightParam[LIGHT_AMBIENT][1] = 255.0f * (2.0f * light->color[1]) * light->intensity;
                    g_LightParam[LIGHT_AMBIENT][2] = 255.0f * (2.0f * light->color[2]) * light->intensity;
                    break;
                case BPD_LIGHT_DIRECTIONAL: {
                    // (No limit of three, as the original.)
                    CVector3 dir;
                    dir.x = light->dir[0];
                    dir.y = light->dir[1];
                    dir.z = light->dir[2];
                    CVector3 local;
                    worldToModel.TransformVector(local, dir);
                    numLights++;
                    param[0][0] = local.x;
                    param[0][1] = local.y;
                    param[0][2] = local.z;
                    param[3][0] = 255.0f * light->color[0] * light->intensity;
                    param[3][1] = 255.0f * light->color[1] * light->intensity;
                    param[3][2] = 255.0f * light->color[2] * light->intensity;
                    param++;
                    break;
                }
                }
                light++;
            }

            CLightDrawList* lights = g_pContext->m_pLights;
            if (lights != NULL && lights->count != 0) {
                CVector3 pos = *(const CVector3*)g_pContext->m_pWorld->m[3];
                CLight* best = NULL;
                f32 bestWeight = 0.0f;
                for (CLight** it = lights->items; it != g_pContext->m_pLights->items + g_pContext->m_pLights->count;
                     it++) {
                    CVector3 d;
                    (*it)->GetPosition(d);
                    d.x = d.x - pos.x;
                    d.y = d.y - pos.y;
                    d.z = d.z - pos.z;
                    CLight* l = *it;
                    f32 sqrDist = d.x * d.x + d.y * d.y + d.z * d.z;
                    f32 sqrRadius = l->m_radius * l->m_radius;
                    if (sqrDist < sqrRadius) {
                        f32 weight = 1.0f - sqrDist / sqrRadius;
                        if (weight > bestWeight) {
                            bestWeight = weight;
                            best = l;
                        }
                    }
                }
                // (Corrected lighting lights with every point light instead, per pixel.)
                if (best != NULL
                    && NativeCorrectedLighting() == 0
                ) {
                    if (numLights >= 3) {
                        numLights = 2;
                    }
                    CVector3 dir;
                    best->GetPosition(dir);
                    dir.x = dir.x - pos.x;
                    dir.y = dir.y - pos.y;
                    dir.z = dir.z - pos.z;
                    dir.Normalize();
                    f32* p = g_LightParam[numLights];
                    p[0] = dir.x;
                    p[1] = dir.y;
                    p[2] = dir.z;
                    p[9] = bestWeight * best->m_color[0];
                    p[10] = bestWeight * best->m_color[1];
                    p[11] = bestWeight * best->m_color[2];
                }
            }
        }
        memcpy(out, g_LightParam, sizeof(g_LightParam));
    } else {
        memset(out, 0, sizeof(g_LightParam));
    }
}
