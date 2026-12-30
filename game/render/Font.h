// CFont: text queued on the render list. It's drawn with EB Garamond
// (frontline/letters.h) at the size of the disc's font it was made with, which
// says how high the letters are, where a line stands and how much room it has.
// Without EB Garamond, and in 1999 mode, the disc's font itself is drawn, by EA's
// FONT library.
// Hand-maintained.
#ifndef _GAME_FONT_H_
#define _GAME_FONT_H_

#include "types.h"
#include "core/GameTypes.h"
#include "render/Color.h"
#include "render/RenderBin.h"
#include "render/Texture.h"
#include "ea/sys/font.h"
#include "frontline/letters.h"

class CFont;
class CRenderList;
class CScreen;

// The FONT driver: callbacks the library makes while drawing a string.
class CFontDriver : public FONTDRIVER {
public:
    CFontDriver() {
        draw = Draw;
        startDraw = StartDraw;
        endDraw = EndDraw;
        createFont = CreateFont;
        destroyFont = DestroyFont;
    }
    static void DestroyFont(FONT*);  // 0x8007C0FC
    static void CreateFont(FONT*);  // 0x8007C100
    static void EndDraw(FONT*);  // 0x8007C194
    static void StartDraw(FONT*);  // 0x8007C200
    static void Draw(FONT*, const FONTCHAR*, float, float);  // 0x8007C210
    ~CFontDriver();  // 0x8007C2E4
};

// A font's texture, created by CFontDriver::CreateFont (size 0x48).
struct CFontTexture : public CTexture {
    /* 0x40 */ CFont* m_owner;
    /* 0x44 */ FONT* m_font;
};

class CFont : public CRenderBin {
public:
    /* 0x20 */ FONT* m_font;
    /* 0x24 */ CFontTexture* m_texture;

    // The box `text` is drawn in, from where it's drawn, in the font's scale:
    // as high as the disc's letters, and as wide as ours.
    void Measure(const char* text, float* x, float* y, float* width, float* height);

    // Where a line of `text` that starts at `from` ends, broken at a space (or a
    // '\n') to be no wider than `room`. One word always goes on it.
    int Break(const char* text, int from, float room);
    // Ours, for text over the scene: letters this large (their em), whatever the
    // disc's font has, and as much room as they take. (The disc's font itself has only
    // the one size: lay out by Measure.)
    void SetSize(float em);
    // One line that stands on `baseline`. DrawEndingAt: it ends at `right`.
    void DrawOn(float x, float baseline, const char* text);
    void DrawEndingAt(float right, float baseline, const char* text);

    virtual void Link(CDmaTag*, CDmaPacket&);  // 0x8007C320
    virtual int Render(CDmaPacket&, void*);  // 0x8007CA34
    float GetHeight();  // 0x8007CB04
    void SetHeight(float);  // 0x8007CB10
    void SetScale(float, float);  // 0x8007CB1C
    void GetScale(float&, float&);  // 0x8007CB30
    void SetDepth(unsigned long);  // 0x8007CB4C
    CColor GetColor();  // 0x8007CB68
    void SetColor(CColor);  // 0x8007CBA0
    void DrawTextCenteredF(float y, const char* fmt, ...);  // 0x8007CBB0
    void DrawTextCentered(float y, const char*);  // 0x8007CDB0
    void DrawText(float x, float y, const char*);  // 0x8007CF50
    static void InitClass(CRenderList*, CScreen*);  // 0x8007D004
    virtual ~CFont();  // 0x8007D0C0
    CFont(const char*, ERenderPriority);  // 0x8007D148

private:
    void SizeLetters();
    NativeLetters Fit(const char* line);
    void DrawLetters(float x, float y, const char* text);

    NativeLetters m_letters;  // ours, in place of the disc's
    bool m_sized;             // by SetSize, not by the disc's font
    f32 m_baseline;           // the line they stand on, below a line's top
    f32 m_lineHeight;
};

#endif
