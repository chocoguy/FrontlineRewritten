// GCHW_VD: the movie player's video driver. It draws a decoded frame's Y, U and
// V planes, centred on the screen. Hand-maintained.
#ifndef _MOVIE_HWVIDEODISPLAYLIST_H_
#define _MOVIE_HWVIDEODISPLAYLIST_H_

#include "types.h"
#include "core/GameTypes.h"
#include "movie/rcmp.h"

class GCHW_VD : public RCMP::VIDEO_DRIVER {
public:
    /* 0x04 */ RCMP::DECODER* m_decoder;
    /* 0x6C */ RCMP::FRAME* m_frame;  // held until the next one
    /* 0x70 */ f32 m_width;
    /* 0x74 */ f32 m_height;
    /* 0x7C */ f32 m_x0;
    /* 0x80 */ f32 m_y0;
    /* 0x84 */ f32 m_x1;
    /* 0x88 */ f32 m_y1;
    /* 0x8C */ f32 m_scaleX;
    /* 0x90 */ f32 m_scaleY;
    /* 0x94 */ u32 m_screenHeight;
    /* 0x98 */ u32 m_screenWidth;

    RCMP_ALLOCATOR
    GCHW_VD(RCMP::DECODER* decoder, RCMP::FRAME* frame);
    virtual ~GCHW_VD();  // 0x801028D4
    virtual void SetPosition(float x, float y, float z);  // 0x801029A0
    virtual void SetScale(float x, float y);  // 0x8010296C
    virtual void Draw(RCMP::FRAME* frame);  // 0x801022B4
    virtual void ReDraw();  // 0x80102294
    virtual void CompleteDraw();  // 0x80102290
    void iDraw(bool fresh);  // 0x80102308 (`fresh`: not the frame drawn last)
};

#endif
