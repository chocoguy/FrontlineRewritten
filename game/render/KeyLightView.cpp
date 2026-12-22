// The scene as the level's key light sees it (frontline/scene.h
// NATIVE_VIEW_KEY_LIGHT), for shadows to come: the level and everything solid
// in it around the player, whether he can see it or not.
//
// It's the scene drawn once more, as split screen draws it for each player,
// with a camera of its own: far off towards the light, looking along it, and
// orthographic, since the light's rays are all but parallel. Everything is
// culled against that camera's box, so what's behind the player is there.
#include "render/KeyLightView.h"

#include "core/DrawCheck.h"
#include "frontline/scene.h"
#include "math.h"
#include "math/Matrix.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "render/Fog.h"
#include "render/LevelLight.h"
#include "render/RenderList.h"
#include "render/Screen.h"
#include "render/Viewport.h"
#include "world/Scene.h"

extern BPDLight g_DefaultLights[4];

namespace {

const float kAround = 40.0f;  // how far from the player it reaches, each way across the light
const float kTowards = 120.0f, kBeyond = 80.0f;  // and along it
const float kTexels = 2048.0f;                   // of the renderer's picture, a side

// The brightest of the level's directional lights: the way to it. False if none
// shines.
bool KeyLight(CVector3& towards) {
    float most = 0.0f;
    for (int i = 1; i < 4; i++) {
        const BPDLight& light = g_DefaultLights[i];
        const float bright =
            light.intensity * (0.3f * light.color[0] + 0.59f * light.color[1] + 0.11f * light.color[2]);
        const float length =
            light.dir[0] * light.dir[0] + light.dir[1] * light.dir[1] + light.dir[2] * light.dir[2];
        if (bright > most && length > 0.5f) {
            most = bright;
            towards = CVector3(light.dir[0], light.dir[1], light.dir[2]);
        }
    }
    return most > 0.0f;
}

float Dot(const CVector3& a, const CVector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void SetPlane(CPlane& plane, float x, float y, float z, float d) {
    plane.m_normal[0] = x, plane.m_normal[1] = y, plane.m_normal[2] = z;
    plane.m_d = d;
}

// The camera, looking along the light at the player's camera.
void Place(CCamera& camera, const CVector3& towards, const CVector3& around) {
    const CVector3 front(-towards.x, -towards.y, -towards.z);
    // (Any way up will do, but the same one every frame.)
    const CVector3 z(0.0f, 0.0f, 1.0f), y(0.0f, 1.0f, 0.0f);
    CVector3 right, up;
    right.Cross(front, fabs(front.z) < 0.99f ? z : y);
    right.Normalize();
    up.Cross(right, front);
    up.Normalize();
    // It moves by whole texels, so that a shadow's edge doesn't crawl.
    const float texel = 2.0f * kAround / kTexels;
    const float across = floorf(Dot(around, right) / texel) * texel, high = floorf(Dot(around, up) / texel) * texel;
    const float along = floorf(Dot(around, front)) - kTowards;
    camera.SetBasis(right, front, up);
    camera.SetPosition(CVector3(right.x * across + up.x * high + front.x * along,
                                right.y * across + up.y * high + front.y * along,
                                right.z * across + up.z * high + front.z * along));
    camera.UpdateWorldToCamera();
    camera.m_near = 0.0f;
    camera.m_far = kTowards + kBeyond;
    camera.m_xScale = camera.m_yScale = kAround;
    // As C_MTXOrtho.
    float(*m)[4] = camera.m_projection.m;
    camera.m_projection.Ident();
    m[0][0] = m[1][1] = 1.0f / kAround;
    m[2][2] = -1.0f / camera.m_far;
    m[2][3] = -1.0f;
    CPlane* planes = camera.m_frustum.m_planes;
    SetPlane(planes[0], 0.0f, -1.0f, 0.0f, 0.0f);
    SetPlane(planes[1], 0.0f, 1.0f, 0.0f, camera.m_far);
    for (int i = 2; i < FRUSTUM_NUM_PLANES; i += 4) {  // (and the four inside them)
        SetPlane(planes[i], -1.0f, 0.0f, 0.0f, kAround);
        SetPlane(planes[i + 1], 1.0f, 0.0f, 0.0f, kAround);
        SetPlane(planes[i + 2], 0.0f, 0.0f, 1.0f, kAround);
        SetPlane(planes[i + 3], 0.0f, 0.0f, -1.0f, kAround);
    }
    camera.m_frustum.Transform(camera.m_localToWorld);
}

}  // namespace

void NativeDrawKeyLightView(CScene& scene, CScreen& screen, CRenderList& list, CFog& fog) {
    CVector3 towards;
    if (!NativeViewWanted(NATIVE_VIEW_KEY_LIGHT) || !KeyLight(towards)) {
        return;
    }
    static CCamera camera;
    CVector3 around;
    scene.m_camera->GetPosition(around);
    Place(camera, towards, around);
    static CViewport whole;
    CDrawContext ctx(camera.m_worldToCamera, camera.m_projection, whole.GetTMClipToView(), screen.GetTMViewToScreen(),
                     -1);  // (no player's)
    ctx.m_pCamera = &camera;
    ctx.field_0xD8 = (uptr)&fog;
    ctx.m_keyLight = true;
    u8* const from = list.m_ptr;
    scene.DrawSolid(ctx);
    f32 view[3][4];
    camera.m_worldToCamera.GetGAMECUBEMatrix34(view);
    NativeViewBegin(NATIVE_VIEW_KEY_LIGHT, view, camera.m_projection.m);
    list.DrawScene(from);
    NativeViewEnd();
}
