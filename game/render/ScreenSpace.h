// Drawing on the screen: while one of these lives, the projection is the
// screen's, and `m_view` is the camera to draw through.
#ifndef _GAME_SCREENSPACE_H_
#define _GAME_SCREENSPACE_H_

#include <dolphin/mtx.h>
#include "frontline/scene.h"
#include "math/MathFun.h"
#include "render/Color.h"
#include "render/Screen.h"
#include "render/Viewport.h"

class CScreenSpace {
public:
    // The game's 640 x 448, y down, in the current viewport's part of it.
    // Widescreen: in the middle, the margins beyond it.
    CScreenSpace() {
        Set(448.0f * g_viewport.m_top, 448.0f * g_viewport.m_bottom,
            (640.0f + 2 * g_nativeWideMargin) * g_viewport.m_left - g_nativeWideMargin,
            (640.0f + 2 * g_nativeWideMargin) * g_viewport.m_right - g_nativeWideMargin);
    }
    CScreenSpace(f32 top, f32 bottom, f32 left, f32 right) { Set(top, bottom, left, right); }
    ~CScreenSpace() { NativeRestoreProjection(m_saved); }

    f32 m_view[3][4];

private:
    void Set(f32 top, f32 bottom, f32 left, f32 right) {
        NativeGetProjection(m_saved);
        f32 projection[4][4];
        C_MTXOrtho(projection, top, bottom, left, right, 5.0f, 2000.0f);
        NativeSetProjection(projection, 1);
        PSMTXIdentity(m_view);
        m_view[2][3] = -1200.0f;
    }

    f32 m_saved[7];
};

// Screen colors are 0..0x7F (0x80 = full); vertices want 0..0xFF.
static inline u8 VtxColor(u8 c) {
    return MathFunClamp<int>(c * 2, 0, 0xFF);
}
// The four of them, as NativeCornerSet takes them.
static inline u32 VtxColors(u8 r, u8 g, u8 b, u8 a) {
    return (u32)VtxColor(r) << 24 | VtxColor(g) << 16 | VtxColor(b) << 8 | VtxColor(a);
}

#endif
