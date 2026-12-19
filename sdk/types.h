// Basic types, compatible with the Dolphin SDK's dolphin/types.h.
#ifndef _TYPES_H_
#define _TYPES_H_

// Fixed-width types (`long` is 64 bits here).
#include <stddef.h>
#include <stdint.h>
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef float f32;
typedef double f64;

typedef int BOOL;
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

#ifndef NULL
#define NULL 0
#endif

// Pointer-sized integers (64 bits). Use these where code does arithmetic on an
// address.
typedef unsigned long uptr;
typedef signed long sptr;

// Fails to compile if sizeof(T) != size (no static_assert in this compiler).
#define SIZE_ASSERT_CAT2(a, b) a##b
#define SIZE_ASSERT_CAT(a, b) SIZE_ASSERT_CAT2(a, b)
#define FILE_SIZE_ASSERT(T, size) \
    typedef char SIZE_ASSERT_CAT(size_assert_, __LINE__)[(sizeof(T) == (size)) ? 1 : -1]

// Fails to compile if T::field is not at byte offset `off`.
#define FILE_OFFSET_ASSERT(T, field, off) \
    typedef char SIZE_ASSERT_CAT(offset_assert_, __LINE__)[((uptr)&((T*)0)->field == (off)) ? 1 : -1]

// SIZE_ASSERT/OFFSET_ASSERT record the GameCube layout of structs built at
// run time. Here those differ (pointers are 8 bytes), so they check nothing.
// Structs laid over file data use the FILE_ forms, which hold.
// FRONTLINE_AUDIT_SIZES checks them anyway, to list the structs whose layout
// differs (tools/build_report.py --sizes).
#ifndef FRONTLINE_AUDIT_SIZES
#define SIZE_ASSERT(T, size) typedef char SIZE_ASSERT_CAT(size_assert_, __LINE__)[1]
#define OFFSET_ASSERT(T, field, off) typedef char SIZE_ASSERT_CAT(offset_assert_, __LINE__)[1]
#else
#define SIZE_ASSERT(T, size) FILE_SIZE_ASSERT(T, size)
#define OFFSET_ASSERT(T, field, off) FILE_OFFSET_ASSERT(T, field, off)
#endif

// The body of a loop that waits for an interrupt handler to change something.
// On the console the loop spins until the interrupt; here interrupts only
// arrive at safe points, so this sleeps until one is raised and delivers it
// (docs/architecture/0002).
#ifdef __cplusplus
extern "C" void NativeSpinWait(void);
#else
void NativeSpinWait(void);
#endif
#define SPIN_WAIT() NativeSpinWait()

// The top `n` bits of a 32-bit word, n = 0..32. PowerPC shifts by 32 or more
// give 0; ARM uses the count modulo 32, so a 0-bit read (x >> 32) would give
// x.
#define TOP_BITS(x, n) ((n) == 0 ? 0u : (x) >> (32 - (n)))

// Pointers kept in 32 bits.
//   PTR32(T)          a pointer field in a struct laid over file data
//   PTR32_RAW(f)      such a field's stored 32 bits (a file offset before relocation)
//   PTR_TO_ADDR(p)    a pointer as a 32-bit address, as `(u32)p` on GameCube
//   ADDR_TO_PTR(T, a) the reverse, as `(T*)a`
// The value is an address in a GameCube-like map; see native/address.h.
#include "frontline/address.h"
#ifdef __cplusplus
#include "frontline/ptr32.h"
#endif
#define PTR32(T) ptr32<T>
#define PTR32_RAW(field) ((field).addr())
#define PTR_TO_ADDR(p) NativePtrToAddr(p)
#define ADDR_TO_PTR(T, a) ((T*)NativeAddrToPtr((u32)(a)))

#endif
