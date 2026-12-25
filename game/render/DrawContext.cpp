#include "render/DrawContext.h"

#include "frontline/scene.h"

CDrawContext::CDrawContext(const CMatrix& view, const CMatrix& proj, const CMatrix& clip,
                           const CMatrix& screen, int arg4) {
    m_pWorld = NULL;
    m_objectId = 0;
    m_objectSlot = DRAW_SLOT_BODY;
    m_pStickers = NULL;
    m_keyLight = false;
    m_rays = false;
    m_pView = &view;
    m_pProj = &proj;
    m_pClip = &clip;
    m_pScreen = &screen;
    m_pCamera = NULL;
    field_0xD8 = 0;
    m_scale[0] = 1.0f;
    m_scale[1] = 1.0f;
    m_scale[2] = 1.0f;
    m_pLights = NULL;
    m_pLightVolume = NULL;
    m_pNearestLight = NULL;
    field_0x114 = arg4;

    m_ViewProj.Multiply(*m_pView, *m_pProj);
    m_ClipScreen.Multiply(*m_pClip, *m_pScreen);
    m_ViewScreen.Multiply(m_ViewProj, m_ClipScreen);

    NativeSetProjection(m_pProj->m, 0);
}
