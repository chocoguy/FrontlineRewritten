#include "render/Fader.h"

#include "math/MathFun.h"
#include "render/RenderList.h"
#include "render/ScreenSpace.h"
#include "frontline/scene.h"

static CFaderBin g_FaderBin;
static CFaderControl* g_pFaderControl;
static CRenderList* g_pRenderList;
static CColor g_color(0, 0, 0, 0);

void CFader::Init(CRenderList* renderList) {
    g_pRenderList = renderList;
    renderList->Register(g_FaderBin);
}

void CFader::Update(float dt) {
    if (g_pFaderControl != NULL) {
        g_pFaderControl->Update(dt);
        if (!g_pFaderControl->IsFading()) {
            g_pFaderControl = NULL;
        }
    }
}

void CFader::SetColor(CColor color) {
    g_color = color;
}

void CFader::SetControl(CFaderControl* control) {
    if (control != NULL) {
        control->m_time = 0.0f;
        g_color = CColor(control->m_from.r, control->m_from.g, control->m_from.b,
                         control->m_from.a);
    }
    g_pFaderControl = control;
}

CFaderControl::CFaderControl(CColor from, CColor to, float duration) {
    m_from = from;
    m_to = to;
    m_duration = duration;
    m_time = 0.0f;
}

// Still fading (including the last step).
bool CFaderControl::IsFading() const {
    return m_time <= m_duration;
}

static inline u8 Lerp(u8 from, u8 to, float t) {
    float step = ((float)to - (float)from) * t;
    return (u8)(int)(step + (float)from);
}

void CFaderControl::Update(float dt) {
    if (m_time < m_duration) {
        float t = m_time / m_duration;
        float time = m_time + dt;
        g_color = CColor(Lerp(m_from.r, m_to.r, t), Lerp(m_from.g, m_to.g, t),
                         Lerp(m_from.b, m_to.b, t), Lerp(m_from.a, m_to.a, t));
        m_time = time;
        if (m_time > m_duration) {
            m_time = m_duration;
        }
    } else if (m_time == m_duration) {
        g_color = m_to;
        m_time = m_time + dt;
    }
}

// Draws a screen-covering quad in g_color.
void CFaderBin::Link(CDmaTag*, CDmaPacket&) {
    const CScreenSpace screen(224.0f, -224.0f, -320.0f, 320.0f);
    NativeFlatBegin(NATIVE_PART_2D, screen.m_view);
    NativeFlatMaterial(NULL, NATIVE_BRIGHT_ONCE);
    const u32 color = VtxColors(g_color.r, g_color.g, g_color.b, g_color.a);
    NativeCorner* corner = NativeFlatShape(4, 0);
    NativeCornerSet(corner++, -320.0f, 224.0f, 0.0f, color, 0.0f, 0.0f);
    NativeCornerSet(corner++, 320.0f, 224.0f, 0.0f, color, 0.0f, 0.0f);
    NativeCornerSet(corner++, 320.0f, -224.0f, 0.0f, color, 0.0f, 0.0f);
    NativeCornerSet(corner++, -320.0f, -224.0f, 0.0f, color, 0.0f, 0.0f);
    NativeFlatEnd();
}

bool CFaderBin::IsUsed() {
    return g_color.a != 0;
}
