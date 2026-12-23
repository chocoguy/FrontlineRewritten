// The sky box: six textured faces of a cube centred on the camera, drawn
// with the view rotation only and no depth test/write. Faces turned away
// from the camera are skipped. Rewritten: most stages have one drawn by the GPU
// instead (frontline/scene.h NativeSkyReady), which goes through the first face's bin.
#include "render/SkyBox.h"

#include "render/SkyBoxRenderBin.h"
#include "render/RenderList.h"
#include "render/Screen.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "render/Fog.h"
#include "core/GameConfig.h"
#include "world/LevelFile.h"
#include "core/Main.h"
#include "frontline/hooks.h"
#include "frontline/scene.h"

class CVector4 {
public:
    f32 x, y, z, w;
};

// Shared with the render bins: the frame's projection, then the cube.
static CMatrix g_ProjectionMatrix;
static CFog* g_pFog;
static f32 g_NearPlane, g_FarPlane;  // the camera's
static CVector3 g_skyBoxVerts[8] = {
    CVector3(-1.0f, -1.0f, -1.0f), CVector3(1.0f, -1.0f, -1.0f), CVector3(1.0f, -1.0f, 1.0f),
    CVector3(-1.0f, -1.0f, 1.0f),  CVector3(-1.0f, 1.0f, -1.0f), CVector3(1.0f, 1.0f, -1.0f),
    CVector3(1.0f, 1.0f, 1.0f),    CVector3(-1.0f, 1.0f, 1.0f),
};
static CVector3 g_skyBoxNormals[CSkyBox::NUM_FACES] = {
    CVector3(0.0f, -1.0f, 0.0f), CVector3(-1.0f, 0.0f, 0.0f), CVector3(0.0f, 1.0f, 0.0f),
    CVector3(1.0f, 0.0f, 0.0f),  CVector3(0.0f, 0.0f, 1.0f),  CVector3(0.0f, 0.0f, -1.0f),
};
static CSkyBoxRenderBin g_skyBoxRenderBin[CSkyBox::NUM_FACES];

static const int g_skyBoxVertIndices[CSkyBox::NUM_FACES][4] = {
    {2, 3, 0, 1}, {3, 7, 4, 0}, {7, 6, 5, 4}, {6, 2, 1, 5}, {3, 2, 6, 7}, {4, 5, 1, 0},
};
static const f32 g_skyBoxUV[4][2] = {
    {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
};

CRenderList* CSkyBox::sm_pRenderList;
CScreen* CSkyBox::sm_pScreen;
CSkyBox* CSkyBox::sm_pSingleton;

bool CSkyBoxRenderBin::IsUsed() {
    bool used = false;
    if (m_pSkyBox != NULL && m_visible) {
        used = true;
    }
    return used;
}

// Draws the queued faces, in the level's fog. The original's took what the last
// thing drawn had left, so D-Day's haze (the only one that starts this near) went
// when there was a gun in hand.
void CSkyBoxRenderBin::Link(CDmaTag* tags, CDmaPacket&) {
    if (tags == NULL) {
        return;
    }
    NativeSetProjection(g_ProjectionMatrix.m, 0);
    g_pFog->Apply(g_NearPlane, g_FarPlane);
    for (CDmaTag* tag = tags; tag != NULL; tag = tag->m_next) {
        const u32* data = (const u32*)tag->m_data;  // the sky and the face
        CSkyBox* sky = ADDR_TO_PTR(CSkyBox, data[0]);
        const int face = data[1];
        f32 view[3][4];
        sky->m_view.GetGAMECUBEMatrix34(view);
        if (sky->m_numVerts[face] == 0) {
            NativeSkyDraw(view);
            continue;
        }
        NativeFlatBegin(NATIVE_PART_SKY, view);
        NativeFlatMaterial(&sky->m_textures[face].m_native, NATIVE_BRIGHT_ONCE);
        NativeCorner* corner = NativeFlatShape(sky->m_numVerts[face], 0);
        for (int i = 0; i < sky->m_numVerts[face]; i++) {
            const CSkyBox::SVertex& v = sky->m_verts[face][i];
            NativeCornerSet(corner++, v.m_pos.x, v.m_pos.y, v.m_pos.z, 0xFFFFFFFF, v.m_u, v.m_v);
        }
        NativeFlatEnd();
    }
}

int CSkyBoxRenderBin::Render(CDmaPacket& packet, void* data) {
    m_pSkyBox = (CSkyBox*)data;
    *(PTR32(CSkyBox)*)packet.m_ptr = m_pSkyBox;
    packet.m_ptr += 4;
    *(int*)packet.m_ptr = m_face;
    packet.m_ptr += 4;
    return 0;
}

CSkyBoxRenderBin::CSkyBoxRenderBin() {
    m_pSkyBox = NULL;
    m_face = 0;
    m_visible = false;
    m_type = 1;
    Init();
}

CSkyBoxRenderBin::~CSkyBoxRenderBin() {}

// Like the original, the guard is never set, so each call registers again.
void CSkyBox::InitClass(CRenderList* renderList, CScreen* screen) {
    static bool ready = false;
    if (!ready) {
        sm_pRenderList = renderList;
        sm_pScreen = screen;
        for (int i = 0; i < NUM_FACES; i++) {
            g_skyBoxRenderBin[i].m_face = i;
            sm_pRenderList->Register(g_skyBoxRenderBin[i]);
        }
    }
}

static inline void SetFacesVisible(bool visible) {
    for (int i = 0; i < CSkyBox::NUM_FACES; i++) {
        g_skyBoxRenderBin[i].m_visible = visible;
    }
}

// The sky covers the screen, so the screen stops clearing.
CSkyBox* CSkyBox::CreateInstance() {
    if (sm_pSingleton == NULL) {
        sm_pSingleton = new CSkyBox;
        sm_pScreen->SetClear(false);
        SetFacesVisible(true);
    }
    return sm_pSingleton;
}

CSkyBox* CSkyBox::GetInstance() {
    return sm_pSingleton;
}

void CSkyBox::DestroyInstance() {
    NativeSkyFaces(NULL);
    if (sm_pSingleton != NULL) {
        delete sm_pSingleton;
    }
    sm_pScreen->SetClear(true);
    sm_pSingleton = NULL;
    SetFacesVisible(false);
}

CSkyBox::~CSkyBox() {
    for (int i = 0; i < NUM_FACES; i++) {
        TLT_CloseFile(m_files[i]);
    }
}

void CSkyBox::SetTextures() {
    LevelFileContentsStruct_* res = TLT_FindNextResourceByType((TLTResourceID)0xD, NULL);
    if (res == NULL) {
        DebugMsg("No Skybox textures found in level contents file\n");
        return;
    }
    for (int i = 0; i < NUM_FACES; i++) {
        m_files[i] = TLT_LoadFileFromLevelBigFile(ADDR_TO_PTR(const char, res->fields[1 + i].value), NULL);
    }
    for (int i = 0; i < NUM_FACES; i++) {
        if (m_files[i] != NULL) {
            m_textures[i].Set((ShapeFile*)m_files[i], false);
        }
    }
    const NativeTexture* faces[NUM_FACES];
    bool all = true;
    for (int i = 0; i < NUM_FACES; i++) {
        faces[i] = &m_textures[i].m_native;
        all = all && m_files[i] != NULL;
    }
    NativeSkyFaces(all ? faces : NULL);
}

// The sky option off: the screen clears instead and no face draws.
void CSkyBox::Draw(CDrawContext& ctx) {
    g_ProjectionMatrix = *ctx.m_pProj;
    g_pFog = (CFog*)ctx.field_0xD8;
    g_NearPlane = ((CCamera*)ctx.m_pCamera)->m_near;
    g_FarPlane = ((CCamera*)ctx.m_pCamera)->m_far;
    if (g_config.field_0x7) {
        sm_pScreen->SetClear(true);
        SetFacesVisible(false);
        return;
    }
    sm_pScreen->SetClear(false);
    m_view = *ctx.m_pView;
    CVector3 zero(0.0f, 0.0f, 0.0f);
    m_view.SetPos(zero);
    m_viewProj.Multiply(m_view, *ctx.m_pProj);
    // The transformed corners are not used (as in the original).
    CVector4 corners[8];
    for (int i = 0; i < 8; i++) {
        m_viewProj.Transform(corners[i], g_skyBoxVerts[i]);
    }
    if (NativeSkyReady()) {
        SetFacesVisible(false);
        g_skyBoxRenderBin[0].m_visible = true;
        m_numVerts[0] = 0;  // (no corners: it's the GPU's)
        sm_pRenderList->Render(g_skyBoxRenderBin[0], this);
        return;
    }
    CVector3 forward;
    ctx.m_pCamera->GetForward(forward);
    for (int face = 0; face < NUM_FACES; face++) {
        const CVector3& n = g_skyBoxNormals[face];
        bool facing = forward.z * n.z + (forward.x * n.x + forward.y * n.y) > 0.0f;
        // A wider view sees faces at its sides that this test drops (past a
        // tangent of 0.707; the original's 0.700 is just inside it).
        facing = facing || g_nativeWideScale > 1.0f;
        if (facing) {
            g_skyBoxRenderBin[face].m_visible = true;
            for (int i = 0; i < 4; i++) {
                SVertex& v = m_verts[face][i];
                const CVector3& p = g_skyBoxVerts[g_skyBoxVertIndices[face][i]];
                v.m_pos.x = p.x;
                v.m_pos.y = p.y;
                v.m_pos.z = p.z;
                v.m_u = g_skyBoxUV[i][0];
                v.m_v = g_skyBoxUV[i][1];
                v.m_w = 0.0f;
            }
            m_numVerts[face] = 4;
            sm_pRenderList->Render(g_skyBoxRenderBin[face], this);
        } else {
            g_skyBoxRenderBin[face].m_visible = false;
        }
    }
}

int CSkyBox::IsDrawEnabled() const {
    return m_drawEnabled;
}

int CSkyBox::IsVisible(CDrawContext&) const {
    return 1;
}
