// Loads from the disc's vertex data, which stays big-endian in memory.
#ifndef _GAME_BIGENDIAN_H_
#define _GAME_BIGENDIAN_H_

#include "types.h"

#include <string.h>

static inline u16 LoadBE16(const void* p) {
    u16 v;
    memcpy(&v, p, 2);
    return __builtin_bswap16(v);
}
static inline s16 LoadBES16(const void* p) {
    return (s16)LoadBE16(p);
}

#endif
