// The scene for rays to be traced through (frontline/scene.h NATIVE_VIEW_RAYS):
// everything solid around the player, whether he can see it or not, posed as it's
// drawn.
//
// It goes the way the key light's view does (KeyLightView.cpp): the scene is drawn
// once more, with a camera of its own. This one stands where the player's does and
// is never turned, so that its eye space is the world's axes with the camera in
// the middle: places there are small, and a step of the camera moves everything
// alike. It sees every way at once, as far as kReach.
//
// The level itself isn't gone through: the renderer has it from when it loaded
// (CCompartment::Draw).
#include "render/RayView.h"

#include "frontline/scene.h"
#include "math/Matrix.h"
#include "render/Camera.h"
#include "render/DrawContext.h"
#include "render/Fog.h"
#include "render/RenderList.h"
#include "render/Screen.h"
#include "render/Viewport.h"
#include "world/Scene.h"

namespace {

const float kReach = 100.0f;  // how far props and soldiers are taken from

void SetPlane(CPlane& plane, float x, float y, float z) {
    plane.m_normal[0] = x, plane.m_normal[1] = y, plane.m_normal[2] = z;
    plane.m_d = kReach;
}

void Place(CCamera& camera, const CVector3& at) {
    camera.SetBasis(CVector3(1.0f, 0.0f, 0.0f), CVector3(0.0f, 1.0f, 0.0f), CVector3(0.0f, 0.0f, 1.0f));
    camera.SetPosition(at);
    camera.UpdateWorldToCamera();
    camera.m_near = 0.0f;
    camera.m_far = kReach;
    camera.m_xScale = camera.m_yScale = kReach;
    camera.m_projection.Ident();  // (nothing is drawn through it)
    CPlane* planes = camera.m_frustum.m_planes;
    SetPlane(planes[0], 0.0f, -1.0f, 0.0f);
    SetPlane(planes[1], 0.0f, 1.0f, 0.0f);
    for (int i = 2; i < FRUSTUM_NUM_PLANES; i += 4) {  // (and the four inside them)
        SetPlane(planes[i], -1.0f, 0.0f, 0.0f);
        SetPlane(planes[i + 1], 1.0f, 0.0f, 0.0f);
        SetPlane(planes[i + 2], 0.0f, 0.0f, 1.0f);
        SetPlane(planes[i + 3], 0.0f, 0.0f, -1.0f);
    }
    camera.m_frustum.Transform(camera.m_localToWorld);
}

}  // namespace

void NativeDrawRayView(CScene& scene, CScreen& screen, CRenderList& list, CFog& fog) {
    if (!NativeViewWanted(NATIVE_VIEW_RAYS)) {
        return;
    }
    static CCamera camera;
    CVector3 at;
    scene.m_camera->GetPosition(at);
    Place(camera, at);
    f32 view[3][4];
    camera.m_worldToCamera.GetGAMECUBEMatrix34(view);
    NativeViewBegin(NATIVE_VIEW_RAYS, view, camera.m_projection.m);
    static CViewport whole;
    CDrawContext ctx(camera.m_worldToCamera, camera.m_projection, whole.GetTMClipToView(), screen.GetTMViewToScreen(),
                     -1);  // (no player's)
    ctx.m_pCamera = &camera;
    ctx.field_0xD8 = (uptr)&fog;
    ctx.m_keyLight = ctx.m_rays = true;
    u8* const from = list.m_ptr;
    scene.DrawSolid(ctx);
    list.DrawScene(from);
    NativeViewEnd();
}
