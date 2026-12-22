// GCHW_VD: draws movie frames, centred on the screen. The renderer takes the
// frame's planes as they are (NativeMovieDraw).
#include "movie/hwvideodisplaylist.h"
#include "render/Screen.h"
#include "render/ScreenSpace.h"
#include "frontline/scene.h"

GCHW_VD::GCHW_VD(RCMP::DECODER* decoder, RCMP::FRAME* frame) {
    m_decoder = decoder;
    int width = frame->m_shape->width;
    int height = frame->m_shape->height;
    m_width = width;
    m_height = height;
    m_screenHeight = g_screen.GetHeight();
    m_screenWidth = g_screen.GetWidth();
    m_frame = NULL;
    m_x0 = (g_screen.m_frameWidth - width) / 2;
    m_y0 = (g_screen.m_frameHeight - height) / 2;
    m_x1 = m_x0 + width;
    m_y1 = m_y0 + height;
    m_scaleX = 1.0f;
    m_scaleY = 1.0f;
}

RCMP::VIDEO_DRIVER* RCMP::MOHFL_VD_create(DECODER* decoder, FRAME* frame) {
    return new GCHW_VD(decoder, frame);
}

void GCHW_VD::SetPosition(float x, float y, float z) {
    m_x0 = x;
    m_y0 = y;
    m_x1 = m_width * m_scaleX + m_x0;
    m_y1 = m_height * m_scaleY + m_y0;
}

void GCHW_VD::SetScale(float x, float y) {
    m_scaleX = x;
    m_scaleY = y;
    m_x1 = m_width * m_scaleX + m_x0;
    m_y1 = m_height * m_scaleY + m_y0;
}

GCHW_VD::~GCHW_VD() {
    if (m_frame != NULL) {
        m_decoder->ReleaseFrame(m_frame);
    }
}

void GCHW_VD::iDraw(bool fresh) {
    RCMP::SHAPE* shape = m_frame->m_shape;
    NativeMovie movie;
    movie.width = shape->width;
    movie.height = shape->height;
    movie.y = shape->Data();
    movie.u = movie.y + movie.width * movie.height;
    movie.v = movie.u + (movie.width / 2) * (movie.height / 2);
    movie.x0 = m_x0;
    movie.y0 = m_y0;
    movie.x1 = m_x1;
    movie.y1 = m_y1;
    const CScreenSpace screen(0.0f, (f32)m_screenHeight, 0.0f, (f32)m_screenWidth);
    NativeMovieDraw(&movie, screen.m_view, fresh);
}

// Shows `frame`, releasing the one shown before.
void GCHW_VD::Draw(RCMP::FRAME* frame) {
    if (m_frame != NULL) {
        m_decoder->ReleaseFrame(m_frame);
    }
    m_frame = frame;
    iDraw(true);
}

void GCHW_VD::ReDraw() {
    iDraw(false);
}

void GCHW_VD::CompleteDraw() {}
