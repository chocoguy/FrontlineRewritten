// Dolphin SDK matrix functions the game uses (platform/src/mtx.cpp).
#ifndef _DOLPHIN_MTX_H_
#define _DOLPHIN_MTX_H_

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

void PSMTXIdentity(f32 m[3][4]);
void PSMTXMultVec(const f32 m[3][4], const f32* src, f32* dst);  // Vec* in the SDK
void C_MTXFrustum(f32 m[4][4], f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);
void C_MTXOrtho(f32 m[4][4], f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);

#ifdef __cplusplus
}
#endif

#endif
