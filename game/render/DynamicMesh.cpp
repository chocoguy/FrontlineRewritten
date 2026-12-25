// Character meshes. Each part of a mesh is its own render bin: a drawn
// object's state (its place, bones, lights and projection) is kept once in the
// render list's memory (DrawnCharacter), and queued on each visible part with
// the texture it has now (sleeve parts take one per object). The parts hang
// under one of two top-level bins, the world's and the first-person weapon's,
// which hands them all to the renderer.
#include "render/DynamicMesh.h"
#include "render/DynamicMeshRender.h"
#include "render/DynamicMeshMorph.h"
#include "render/RenderList.h"
#include "render/DrawContext.h"
#include "render/Camera.h"
#include "render/Fog.h"
#include "render/Texture.h"
#include "render/StaticMesh.h"
#include "render/TexturePack.h"
#include "math/Matrix.h"
#include "frontline/hooks.h"
#include "frontline/scene.h"
#include "core/OffsetPtr.h"
#include "render/Screen.h"
#include "render/Stickers.h"
#include "ui/ShellMenu.h"
#include "core/Main.h"
#include "dolphin/os.h"
#include "string.h"

#include <vector>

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
    stickers::Worn worn;
    int object;  // its number for the renderer, once it has it
};

// What CPartBin::Render queues for each of them.
struct DrawnPart {
    PTR32(DrawnCharacter) character;
    CTexture* texture;
};

// The lights that are on, of the object's three. Returns how many.
struct Lights {
    u8 color[3][4];
    int from[3];
    int count;
};
static Lights LightsOn(const DMRenderObject_T& obj) {
    Lights on;
    on.count = 0;
    for (int i = 0; i < 3; i++) {
        const f32* color = obj.m_lightColor[i];
        if (color[0] != 0.0f || color[1] != 0.0f || color[2] != 0.0f) {
            u8* c = on.color[on.count];
            c[0] = color[0];
            c[1] = color[1];
            c[2] = color[2];
            c[3] = obj.m_ambient[3];
            on.from[on.count++] = i;
        }
    }
    return on;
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
        memcpy(object.lightColor[l], lights.color[l], sizeof(object.lightColor[l]));
    }
    for (int c = 0; c < 4; c++) {
        object.ambient[c] = state.m_ambient[c];
        object.material[c] = lights.count != 0 && c < 3 ? 0xFF : object.ambient[c];
    }
    return NativeObjectAdd(&object);
}

bool CDMRenderBin::IsUsed() {
    return m_used;
}

// Draws every part queued under it, in their order.
void CDMRenderBin::Link(CDmaTag*, CDmaPacket&) {
    const bool weapon = m_type == RENDER_TYPE_WEAPON;
    m_used = false;
    if (weapon) {
        _finish_draw_weapon = true;
        CFog::ApplyNone();
    } else {
        _finish_draw = true;
        g_pFog->Apply(g_NearPlane, g_FarPlane);
    }
    f32 view[3][4];
    g_View.GetGAMECUBEMatrix34(view);
    NativeObjectsBegin(weapon ? NATIVE_PART_WEAPON : NATIVE_PART_CHARACTERS, view, 1);
    CTexture* texture = NULL;  // the last one: a part without draws with it
    bool any = false, anyStickers = false;
    for (CRenderBin* bin = m_pChildren; bin != NULL; bin = bin->m_pNext) {
        if (bin->m_count == 0) {
            continue;  // (and the finish bin, which is no part)
        }
        CPartBin* part = (CPartBin*)bin;
        for (CDmaTag* tag = ADDR_TO_PTR(CDmaTag, bin->m_count); tag != NULL; tag = tag->m_next) {
            const DrawnPart* drawn = (const DrawnPart*)tag->m_data;
            if (!any || (drawn->texture != NULL && drawn->texture != texture)) {
                any = true;
                texture = drawn->texture;
                NativeObjectMaterial(texture != NULL ? &texture->m_native : NULL, 0, 0);
            }
            DrawnCharacter& character = *drawn->character;
            if (character.object < 0) {
                character.object = AddObject(character);
            }
            u32 mesh = part->m_native;
            for (int i = 0; i < character.worn.numPanels; i++) {
                mesh = character.worn.panels[i].part == part ? character.worn.panels[i].mesh : mesh;
            }
            NativeObjectPiece(mesh, character.object);
            for (int i = 0; i < part->m_numPieces; i++) {
                const NativeModelPiece& piece = part->m_pieces[i];
                if (piece.texture != NULL) {
                    NativeObjectMaterial(piece.texture, piece.cull, 0);
                } else {
                    NativeObjectModelMaterial(piece.material);
                }
                NativeObjectPiece(part->m_pieces[i].mesh, character.object);
                any = false;  // (the next part sets its own again)
            }
            anyStickers = anyStickers || character.worn.count != 0;
        }
    }
    // Then what's on them, over every part of each.
    for (CRenderBin* bin = m_pChildren; bin != NULL && anyStickers; bin = bin->m_pNext) {
        for (CDmaTag* tag = ADDR_TO_PTR(CDmaTag, bin->m_count); tag != NULL && bin->m_count != 0; tag = tag->m_next) {
            DrawnCharacter& character = *((const DrawnPart*)tag->m_data)->character;
            for (int i = 0; i < character.worn.count; i++) {
                NativeObjectSticker(character.worn.list[i], character.worn.meshes[i], character.object);
            }
            character.worn.count = 0;
        }
    }
    NativeObjectsEnd();
    // (What comes next takes it: the level's, or none.)
    CFog::ApplyNone();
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
    if (ctx.m_rays) {
        // (Not as last blended: another face may have that memory by now.)
        drawn->state.m_parts[0].m_blended = NULL;
        drawn->state.m_parts[0].m_numBlended = 0;
    }
    drawn->object = -1;
    drawn->worn = ctx.m_pStickers != NULL ? *ctx.m_pStickers : stickers::Worn();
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
    if (m_numParts > 1 && (m_parts[1].m_flags & DMESHPART_MORPH)) {
        m_flags |= DMESH_MORPH;
    }

    for (u32 i = 0; i < m_numParts; i++) {
        CDMeshPart* part = &m_parts[i];  // built above
        std::vector<NativeSkinList> lists;
        for (u32 j = 0; j < part->m_numLists; j++) {
            CDMeshDisplayList& list = part->m_lists[j];
            offsetPtr(list.data, base);
            NativeSkinList native = {list.data, (u32)list.size << 5, list.matrices, list.numMatrices};
            lists.push_back(native);
        }
        // (A morph mesh draws part 0 alone; the others are its targets.)
        part->m_native = 0;
        part->m_numPieces = 0;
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

enum { MAX_BONES = 128 };

// The bones that are a joint's own, not blended.
static int JointBones(const CDMesh& mesh, NativeModelBone* bones) {
    int count = 0;
    for (int i = 0; i < mesh.m_numClusters && count < MAX_BONES; i++) {
        if (mesh.m_clusters[i].m_weight == 0x1000) {
            bones[count].joint = mesh.m_jointNames[mesh.m_clusters[i].m_joint];
            bones[count++].bone = i;
        }
    }
    return count;
}

// The first part that isn't kept, which gets the pieces, or NULL.
static CDMeshPart* FirstNotKept(CDMesh& mesh, const bool* kept, u32 numKept) {
    u32 first = 0;
    while (first < mesh.m_numParts && first < numKept && kept[first]) {
        first++;
    }
    return first < mesh.m_numParts ? &mesh.m_parts[first] : NULL;
}

static bool OnlyKept(CDMesh& mesh, const CDMeshPart& on, const bool* kept, u32 numKept) {
    if (on.m_numPieces == 0) {
        return false;
    }
    for (u32 i = 0; i < mesh.m_numParts; i++) {
        if (i >= numKept || !kept[i]) {
            mesh.m_parts[i].m_native = 0;
        }
    }
    return true;
}

bool CDMesh::HangModel(const char* name, const bool* kept, u32 numKept) {
    NativeModelBone bones[MAX_BONES];
    const int numBones = JointBones(*this, bones);
    CDMeshPart* on = FirstNotKept(*this, kept, numKept);
    if (on == NULL) {
        return false;
    }
    on->m_numPieces = NativeModelPieces(name, bones, numBones, on->m_pieces);
    return OnlyKept(*this, *on, kept, numKept);
}

bool CDMesh::HangProp(const CStaticMesh& prop, const Hold* holds, int count, const bool* kept, u32 numKept) {
    enum { MAX_HOLDS = 4 };
    NativeModelBone bones[MAX_BONES];
    const int numBones = JointBones(*this, bones);
    CDMeshPart* on = FirstNotKept(*this, kept, numKept);
    if (on == NULL || prop.m_pData == NULL || count > MAX_HOLDS) {
        return false;
    }
    NativeModelHold placed[MAX_HOLDS];
    for (int h = 0; h < count; h++) {
        int b = 0;
        while (b < numBones && strcmp(bones[b].joint, holds[h].joint) != 0) {
            b++;
        }
        if (b == numBones) {
            return false;
        }
        placed[h] = holds[h].hold;
        placed[h].bone = bones[b].bone;
    }
    on->m_numPieces = 0;
    const CMSHMatBin* textured = NULL;  // (a chunk without a texture draws with the one before's)
    for (int i = 0; i < prop.m_pData->m_numChunks && on->m_numPieces < NATIVE_MAX_MODEL_PIECES; i++) {
        const MSHChunk& chunk = prop.m_pData->m_chunks[i];
        const CMSHMatBin* material = chunk.m_material;
        if (material != NULL && material->m_shape != NULL) {
            textured = material;
        }
        const u32 mesh = textured != NULL ? NativeModelHang(chunk.m_native, placed, count) : 0;
        if (mesh != 0) {
            NativeModelPiece& piece = on->m_pieces[on->m_numPieces++];
            piece.mesh = mesh;
            piece.material = 0;
            piece.texture = &textured->m_texture;
            piece.cull = !(textured->m_flags & MSHMAT_TWO_SIDED);
        }
    }
    return OnlyKept(*this, *on, kept, numKept);
}

void CDMesh::HangMore(const char* name, const bool* kept, u32 numKept) {
    NativeModelBone bones[MAX_BONES];
    const int numBones = JointBones(*this, bones);
    NativeModelPiece more[NATIVE_MAX_MODEL_PIECES];
    const int count = NativeModelPieces(name, bones, numBones, more);
    CDMeshPart* on = FirstNotKept(*this, kept, numKept);
    for (int i = 0; on != NULL && i < count && on->m_numPieces < NATIVE_MAX_MODEL_PIECES; i++) {
        on->m_pieces[on->m_numPieces++] = more[i];
    }
}

void CDMesh::InitClass(CRenderList* list) {
    _renderList = list;
    list->Register(_DMRenderBin);
    _renderList->Register(_DMRenderBinWeapon);
    _DMRenderBin.m_pChildren = &_finish_bin;
    _DMRenderBinWeapon.m_pChildren = &_finish_bin_weapon;
}
