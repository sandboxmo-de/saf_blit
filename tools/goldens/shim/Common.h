/* Stands in for SexyAppFramework's Common.h when the golden host compiles 1.3 code on a
 * machine that isn't Windows: the standard headers 1.3's code expects, and its integer names
 * with the widths they have on 32-bit Windows. ulong in particular has to be 32 bits, since the
 * blitter's packed arithmetic wraps at 2^32.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/Common.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_COMMON_H
#define SAF_BLIT_GOLDEN_COMMON_H

#include <stdint.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <string>
#include <utility>
#include <vector>

typedef uint32_t saf_blit_golden_u32;
/* macros rather than typedefs: the system headers already declare a 64-bit ulong */
#define ulong saf_blit_golden_u32
#define uchar uint8_t
#define ushort uint16_t
#define DWORD uint32_t
#define BYTE uint8_t

/* windows.h's min and max are macros that take mixed int and double arguments */
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

/* Graphics::PFDelete shifts its edge list down with an overlapping memcpy. MSVC's copy runs
 * forward, which makes that a memmove; say so outright here. */
#define memcpy memmove

/* The 1.3 SDK drop has no version guards; it is version 0x013000. */
#ifndef SAF_VERSION
#define SAF_VERSION 0x013000
#endif

/* MSVC calling conventions some versions spell out */
#define __fastcall
#define __int64 long long

/* MSVC 7's math.h makes cosf and sinf inline calls to the double functions on 32-bit x86, where
 * the C library has no float versions; the rotated blits' clipping goes through them. */
#define cosf(x) ((float)std::cos((double)(float)(x)))
#define sinf(x) ((float)std::sin((double)(float)(x)))

#define FALSE 0
#define DBG_ASSERTE(x) \
  ((x) ? (void)0 : (std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), std::abort()))
#define OPTIMIZE_SOFTWARE_DRAWING

typedef std::string SexyString;
typedef SexyString::value_type SexyChar;
#define sexystrncmp strncmp

/* windows.h's rectangle, which Rect.h converts to */
struct RECT {
  int32_t left, top, right, bottom;
};

#endif
