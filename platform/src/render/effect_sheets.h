// The animated pictures explosions are drawn from (ROADMAP GR11): fireballs,
// puffs of smoke, flames, and earth and water thrown up, each a life of frames the
// GPU works out from noise (sheet_shader.cpp), a few of each kind so that they
// don't repeat. They're the
// same in every stage, so they're made once, in the background as the program
// starts, on a queue of their own.
//
// They hold how hot, how lit and how thick it is, not its color, so one kind
// serves many effects (look_shader.cpp colors them). A fireball's fourth number is
// a flame's heat; the thrown ones have earth in the first two and water in the
// others.
//
// FRONTLINE_SHEETS=off: none are made, and the effects drawn from them keep the
// disc's pictures.
#pragma once

#ifdef __OBJC__
#import <Metal/Metal.h>
#endif

#include <cstdint>

namespace frontline::render {

// A kind's: so many lives of so many frames, one after another in an array.
struct SheetKind {
    uint32_t side, lives, frames;
};
constexpr SheetKind kFireSheets = {256, 3, 36}, kSmokeSheets = {192, 4, 24};
// Earth and water thrown up: two lives of a column, and two of a spray of bits.
constexpr SheetKind kThrownSheets = {192, 4, 24};

// As the shader declares it.
struct SheetFrame {
    float t, seed;
    uint32_t slice;
    uint32_t kind;  // fire (1) or smoke (0); a column (0) or a spray (1)
};
static_assert(sizeof(SheetFrame) == 16);

extern const char kSheetShaderSource[];

#ifdef __OBJC__
// Starts making them, once.
void MakeSheets(id<MTLDevice> device);
// Whether they're there to be drawn from, and them.
bool SheetsReady();
id<MTLTexture> FireSheets();
id<MTLTexture> SmokeSheets();
id<MTLTexture> ThrownSheets();
#endif

}  // namespace frontline::render
