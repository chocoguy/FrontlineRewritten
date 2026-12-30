// Drawing the scene from somewhere else (render/FreeView.h).
#include "render/FreeView.h"

#include "math/Matrix.h"
#include "math/Vector.h"
#include "render/Camera.h"
#include "ui/ShellMenu.h"

namespace freeview {
namespace {

// The scene's camera as it was.
struct Saved {
    bool active;
    CCamera* camera;
    CMatrix localToWorld, worldToCamera, worldToClip, projection;
    CFrustum frustum;
    bool projectionValid;
    float xScale, yScale;
    float extents[4];
} s_saved;

// The camera's place in the scene's sorted extents.
void Extents(CCamera* camera, CSceneExtentNode* extents[4]) {
    extents[0] = camera->m_extentMinX;
    extents[1] = camera->m_extentMinY;
    extents[2] = camera->m_extentMaxX;
    extents[3] = camera->m_extentMaxY;
}

}  // namespace

void Begin(CCamera* camera, const float rows[3][3], const float position[3], float halfWidth, float halfHeight) {
    End();
    s_saved.active = true;
    s_saved.camera = camera;
    s_saved.localToWorld = camera->m_localToWorld;
    s_saved.worldToCamera = camera->m_worldToCamera;
    s_saved.worldToClip = camera->m_worldToClip;
    s_saved.projection = camera->m_projection;
    s_saved.frustum = camera->m_frustum;
    s_saved.projectionValid = camera->m_projectionValid;
    s_saved.xScale = camera->m_xScale;
    s_saved.yScale = camera->m_yScale;
    CSceneExtentNode* extents[4];
    Extents(camera, extents);
    for (int i = 0; i < 4; i++) {
        s_saved.extents[i] = extents[i] != NULL ? extents[i]->m_value : 0.0f;
    }
    camera->SetBasis(CVector3(rows[0][0], rows[0][1], rows[0][2]), CVector3(rows[1][0], rows[1][1], rows[1][2]),
                     CVector3(rows[2][0], rows[2][1], rows[2][2]));
    camera->SetPosition(CVector3(position[0], position[1], position[2]));
    // As AttemptUpdate would.
    camera->UpdateWorldToCamera();
    if (halfWidth > 0.0f) {
        camera->SetPerspective(halfWidth, halfHeight);
        camera->m_projection.Perspective(camera->m_xScale, camera->m_yScale, camera->m_near, 100.0f * camera->m_far);
        camera->m_projectionValid = true;
    }
    camera->m_worldToClip.Multiply(camera->m_worldToCamera, camera->m_projection);
    if (!g_bInMultiplayerMode) {
        const float values[4] = {position[0], position[1], position[0], position[1]};
        for (int i = 0; i < 4; i++) {
            if (extents[i] != NULL) {
                extents[i]->m_value = values[i];
            }
        }
    }
}

bool Active() { return s_saved.active; }

void End() {
    if (!s_saved.active) {
        return;
    }
    s_saved.active = false;
    CCamera* camera = s_saved.camera;
    camera->m_localToWorld = s_saved.localToWorld;
    camera->m_worldToCamera = s_saved.worldToCamera;
    camera->m_worldToClip = s_saved.worldToClip;
    camera->m_projection = s_saved.projection;
    camera->m_frustum = s_saved.frustum;
    camera->m_xScale = s_saved.xScale;
    camera->m_yScale = s_saved.yScale;
    camera->m_worldToCameraValid = true;
    camera->m_projectionValid = s_saved.projectionValid;
    camera->m_frustumValid = true;
    if (!g_bInMultiplayerMode) {
        CSceneExtentNode* extents[4];
        Extents(camera, extents);
        for (int i = 0; i < 4; i++) {
            if (extents[i] != NULL) {
                extents[i]->m_value = s_saved.extents[i];
            }
        }
    }
}

}  // namespace freeview
