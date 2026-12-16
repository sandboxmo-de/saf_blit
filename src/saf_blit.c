/* saf_blit: SexyAppFramework 1.3's software 2D drawing on plain memory. See saf_blit.h.
 *
 * This file is under the repo's MIT license (LICENSE). Its arithmetic follows PopCap's
 * SexyAppFramework 1.3, which is distributed under PopCap's own framework license; anyone
 * redistributing this file can check it against that license's terms for themselves.
 *
 * Extracted from the Sandbox core's src/graphics.c at commit 5056e67, with the source readers
 * and the cel rect from its src/image.c at the same commit. The arithmetic is unchanged; what
 * changed is the plumbing: plain destination and source structs in place of the Sandbox's
 * images, locks and graphics context. The rotated, sub-pixel, matrix and triangle draws at the
 * end of the file were written for this library from 1.3's BltRotatedHelper.inc with the
 * DDI_BltRotated*.inc and MI_BltRotated*.inc files that use it, and from SWTri.cpp, its software
 * triangle renderer, with the SWTri_*.cpp files it includes.
 *
 * The pixel arithmetic is 1.3's software path, worked to give the same numbers (Graphics.cpp
 * for clipping, DDImage.cpp and its DDI_*.inc files for a display surface, MemoryImage.cpp and
 * MI_*.inc for an image with alpha). Expressions are packed the way 1.3 packs them (two
 * channels in one 32-bit word in places) because the carries between channels are part of the
 * result. Pixels are 32-bit unsigned arithmetic, as 1.3's ulong is. The rotated, matrix and
 * triangle draws set up their stepping in floats and doubles, as 1.3 does.
 *
 * Where 1.3 and the framework Insaniquarium shipped with round or sample differently, the
 * state's arith, filter and sample fields pick one (see saf_blit.h); the 1.3 values give 1.3's
 * pixels. The filtered stretch follows MemoryImage::SlowStretchBlt and MI_SlowStretchBlt.inc.
 *
 * Where this differs from 1.3 on purpose is listed in DIFFERENCES.md. */
#include "saf_blit.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* The rotated, matrix and triangle draws repeat 1.3's float and double operations one by one, and
 * a fused multiply-add would round differently. GCC ignores this pragma, but doesn't fuse in its
 * ISO C modes either, and the CMake build passes -ffp-contract=off as well. */
#if defined(__clang__) || !defined(__GNUC__)
#pragma STDC FP_CONTRACT OFF
#endif

/* The most source pixels converted in one go when a row has to be copied (mirrored, or read
 * without alpha). Wider rows are done in pieces. */
#ifndef SAF_BLIT_CHUNK
#define SAF_BLIT_CHUNK 256
#endif

/* ---- rects -------------------------------------------------------------------------------- */

/* SAF's Rect::Intersection: an empty result is (0, 0, 0, 0). The far edges are worked out in 64
 * bits, so a rect near the ends of the int32 range can't wrap around into the other one. */
static saf_blit_rect isect(saf_blit_rect a, saf_blit_rect b) {
  int64_t x1 = a.x > b.x ? a.x : b.x;
  int64_t y1 = a.y > b.y ? a.y : b.y;
  int64_t ax2 = (int64_t)a.x + a.w, bx2 = (int64_t)b.x + b.w, ay2 = (int64_t)a.y + a.h, by2 = (int64_t)b.y + b.h;
  int64_t x2 = ax2 < bx2 ? ax2 : bx2;
  int64_t y2 = ay2 < by2 ? ay2 : by2;
  saf_blit_rect r = {0, 0, 0, 0};
  if (x2 - x1 < 0 || y2 - y1 < 0) return r;
  r.x = (int32_t)x1;
  r.y = (int32_t)y1;
  r.w = (int32_t)(x2 - x1);
  r.h = (int32_t)(y2 - y1);
  return r;
}

/* x + dx as an int32, or 0 in *ok when it doesn't fit. A coordinate that far out is off every
 * destination, so the callers draw nothing. */
static int32_t add_ok(int32_t x, int32_t dx, int* ok) {
  int64_t v = (int64_t)x + dx;
  if (v < INT32_MIN || v > INT32_MAX) {
    *ok = 0;
    return 0;
  }
  return (int32_t)v;
}

static saf_blit_rect rect(int32_t x, int32_t y, int32_t w, int32_t h) {
  saf_blit_rect r;
  r.x = x;
  r.y = y;
  r.w = w;
  r.h = h;
  return r;
}

/* r moved by (dx, dy), or an empty rect when it would leave the int32 range. */
static saf_blit_rect moved(const saf_blit_rect* r, int32_t dx, int32_t dy) {
  int ok = 1;
  int32_t x = add_ok(r->x, dx, &ok), y = add_ok(r->y, dy, &ok);
  return ok ? rect(x, y, r->w, r->h) : rect(0, 0, 0, 0);
}

static saf_blit_rect dest_whole(const saf_blit_dest* d) { return d ? rect(0, 0, d->w, d->h) : rect(0, 0, 0, 0); }

/* ---- state -------------------------------------------------------------------------------- */

void saf_blit_state_init(saf_blit_state* st, const saf_blit_dest* dest) {
  if (!st) return;
  memset(st, 0, sizeof(*st));
  st->clip = dest_whole(dest);
  st->color = 0xffffffffu;
  st->draw_mode = SAF_BLIT_NORMAL;
  st->arith = SAF_BLIT_ARITH_SHIPPED;
  st->filter = SAF_BLIT_FILTER_PREMUL;
  st->sample = SAF_BLIT_SAMPLE_CENTER;
}

void saf_blit_translate(saf_blit_state* st, int32_t dx, int32_t dy) {
  if (!st) return;
  st->tx += dx;
  st->ty += dy;
}

void saf_blit_clip(saf_blit_state* st, const saf_blit_rect* r) {
  if (!st || !r) return;
  st->clip = isect(st->clip, moved(r, st->tx, st->ty));
}

void saf_blit_set_clip(saf_blit_state* st, const saf_blit_dest* dest, const saf_blit_rect* r) {
  if (!st || !r) return;
  st->clip = isect(dest_whole(dest), moved(r, st->tx, st->ty));
}

void saf_blit_clear_clip(saf_blit_state* st, const saf_blit_dest* dest) {
  if (st) st->clip = dest_whole(dest);
}

/* ---- sources ------------------------------------------------------------------------------ */

static const uint32_t* src_row(const saf_blit_source* s, int32_t y) {
  return (const uint32_t*)(const void*)((const uint8_t*)s->pixels + (ptrdiff_t)y * s->pitch);
}

/* n pixels of row y from column x. Points into the source unless the alpha has to be forced,
 * in which case it fills buf (n at most SAF_BLIT_CHUNK). */
static const uint32_t* src_span(const saf_blit_source* s, int32_t x, int32_t y, int32_t n, uint32_t* buf) {
  const uint32_t* p = src_row(s, y) + x;
  if (!(s->flags & SAF_BLIT_SRC_NO_ALPHA)) return p;
  for (int32_t i = 0; i < n; i++) buf[i] = p[i] | 0xff000000u;
  return buf;
}

/* One pixel, for the stretch loops, which step through the source unevenly. */
static uint32_t src_pixel(const saf_blit_source* s, int32_t x, int32_t y) {
  uint32_t v = src_row(s, y)[x];
  return (s->flags & SAF_BLIT_SRC_NO_ALPHA) ? v | 0xff000000u : v;
}

static int src_ok(const saf_blit_source* s) { return s && s->pixels && s->w > 0 && s->h > 0; }

static saf_blit_rect src_whole(const saf_blit_source* s) { return rect(0, 0, s->w, s->h); }

uint32_t saf_blit_scan(const uint32_t* pixels, int32_t pitch, int32_t w, int32_t h) {
  uint32_t flags = 0;
  if (!pixels) return 0;
  for (int32_t y = 0; y < h; y++) {
    const uint32_t* row = (const uint32_t*)(const void*)((const uint8_t*)pixels + (ptrdiff_t)y * pitch);
    for (int32_t x = 0; x < w; x++) {
      uint32_t a = row[x] >> 24;
      if (a == 0) flags |= SAF_BLIT_SRC_HAS_TRANS;
      else if (a != 255) flags |= SAF_BLIT_SRC_HAS_ALPHA;
    }
    if (flags == (SAF_BLIT_SRC_HAS_TRANS | SAF_BLIT_SRC_HAS_ALPHA)) break;
  }
  return flags;
}

saf_blit_rect saf_blit_cel_rect(const saf_blit_source* src, int32_t cols, int32_t rows, int32_t cel) {
  saf_blit_rect r = {0, 0, 0, 0};
  if (!src) return r;
  if (cols < 1) cols = 1;
  if (rows < 1) rows = 1;
  /* A negative cel gives a negative column (C truncates toward 0), which is refused. */
  int32_t col = cel % cols, row = cel / cols;
  if (col < 0 || row < 0 || col >= cols || row >= rows) return r;
  r.w = src->w / cols;
  r.h = src->h / rows;
  r.x = r.w * col;
  r.y = r.h * row;
  return r;
}

/* ---- destinations ------------------------------------------------------------------------- */

typedef struct Dst {
  uint8_t* px;
  ptrdiff_t pitch;
  int kind;     /* SAF_BLIT_SCREEN32_OPAQUE is drawn as SAF_BLIT_SCREEN32, */
  uint32_t top; /* with 0xff000000 here to OR into every 32-bit display pixel written */
  int no_alpha; /* SAF_BLIT_IMAGE32_OPAQUE: SAF_BLIT_IMAGE32 whose flags say it has no alpha */
} Dst;

/* Fills d and returns the clip bounded by the destination, or an empty rect when there's
 * nothing to draw into. */
static saf_blit_rect dst_begin(const saf_blit_state* st, const saf_blit_dest* dest, Dst* d) {
  saf_blit_rect none = {0, 0, 0, 0};
  if (!st || !dest || !dest->pixels || dest->w <= 0 || dest->h <= 0) return none;
  switch (dest->kind) {
    case SAF_BLIT_SCREEN32:
    case SAF_BLIT_SCREEN16:
    case SAF_BLIT_IMAGE32: d->kind = dest->kind; break;
    case SAF_BLIT_SCREEN32_OPAQUE: d->kind = SAF_BLIT_SCREEN32; break;
    case SAF_BLIT_IMAGE32_OPAQUE: d->kind = SAF_BLIT_IMAGE32; break;
    default: return none;
  }
  d->px = (uint8_t*)dest->pixels;
  d->pitch = dest->pitch;
  d->top = dest->kind == SAF_BLIT_SCREEN32_OPAQUE ? 0xff000000u : 0;
  d->no_alpha = dest->kind == SAF_BLIT_IMAGE32_OPAQUE;
  return isect(st->clip, dest_whole(dest));
}

static int empty(saf_blit_rect r) { return r.w <= 0 || r.h <= 0; }

static uint32_t* row32(const Dst* d, int32_t y) { return (uint32_t*)(void*)(d->px + (ptrdiff_t)y * d->pitch); }
static uint16_t* row16(const Dst* d, int32_t y) { return (uint16_t*)(void*)(d->px + (ptrdiff_t)y * d->pitch); }

/* ---- colour pieces ------------------------------------------------------------------------ */

#define CA(c) ((c) >> 24)
#define CR(c) (((c) >> 16) & 0xffu)
#define CG(c) (((c) >> 8) & 0xffu)
#define CB(c) ((c)&0xffu)

static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* MemoryImage::GetNativeAlphaData for a 32-bit 888 display: each channel times (alpha + 1),
 * shifted down 8, alpha kept on top. */
static uint32_t native32(uint32_t s) {
  uint32_t a1 = (s >> 24) + 1;
  return (((s & 0xff0000u) * a1) >> 8 & 0xff0000u) | (((s & 0xff00u) * a1) >> 8 & 0xff00u) |
         (((s & 0xffu) * a1) >> 8 & 0xffu) | (s & 0xff000000u);
}

/* The same for a 565 display: the premultiplied channel cut to 5, 6 and 5 bits, with the
 * source alpha still in bits 24 to 31 of the word. */
static uint32_t native16(uint32_t s) {
  uint32_t a1 = (s >> 24) + 1;
  uint32_t r = ((s & 0xff0000u) * a1) >> 8;
  uint32_t g = ((s & 0xff00u) * a1) >> 8;
  uint32_t b = ((s & 0xffu) * a1) >> 8;
  return ((r >> 19) << 11 & 0xf800u) | ((g >> 10) << 5 & 0x07e0u) | ((b >> 3) & 0x001fu) | (s & 0xff000000u);
}

/* ---- fills -------------------------------------------------------------------------------- */

/* r is already clipped and in destination pixels. Additive fills into an image with alpha
 * draw as normal ones, as MemoryImage::FillRect has no additive case.
 *
 * arith picks the 32-bit rounding. The shipped framework's DDImage::NormalFillRect adds each
 * channel's mask before the >> 8 (so an opaque 255 stays 255) and rounds the translucent color
 * with 0x80; 1.3 leaves the mask out of the opaque color and the destination term and rounds
 * with 0x7f. The shipped translucent fill adds the color's part and the destination's part of
 * all three channels into one word, so a channel that comes to 256 carries into the one above
 * (red into the top byte): SAF_BLIT_ARITH_SHIPPED_CARRY keeps that, and SAF_BLIT_ARITH_SHIPPED
 * holds each channel at 255. 1.3's rounding never reaches 256. The 565 fill is the same in all. MemoryImage::FillRect blends red and blue as one
 * word in 1.3 and each channel on its own in the shipped framework, which truncates
 * differently. */
static void fill_raw(const Dst* d, saf_blit_rect r, uint32_t c, int mode, int arith) {
  if (r.w <= 0 || r.h <= 0) return;
  uint32_t A = CA(c), R = CR(c), G = CG(c), B = CB(c);
  if (d->kind == SAF_BLIT_SCREEN32) {
    if (mode == SAF_BLIT_ADDITIVE) {
      uint32_t rc = (R * A) / 255, gc = (G * A) / 255, bc = (B * A) / 255;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          p[i] = d->top | min32(((D >> 16) & 0xff) + rc, 255) << 16 | min32(((D >> 8) & 0xff) + gc, 255) << 8 |
                 min32((D & 0xff) + bc, 255);
        }
      }
    } else if (A == 255) {
      /* the round term is the mask itself in the shipped framework, nothing in 1.3 */
      uint32_t rr = arith == SAF_BLIT_ARITH_13 ? 0 : 0xff0000u, rg = arith == SAF_BLIT_ARITH_13 ? 0 : 0xff00u,
               rb = arith == SAF_BLIT_ARITH_13 ? 0 : 0xffu;
      uint32_t v = d->top | ((R * 0xff0000u + rr) >> 8 & 0xff0000u) | ((G * 0xff00u + rg) >> 8 & 0xff00u) |
                   ((B * 0xffu + rb) >> 8 & 0xffu);
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) p[i] = v;
      }
    } else {
      uint32_t half = arith == SAF_BLIT_ARITH_13 ? 0x7f : 0x80;
      uint32_t src = ((((R * A + half) >> 8) * 0xff0000u + 0xff0000u) >> 8 & 0xff0000u) +
                     ((((G * A + half) >> 8) * 0xff00u + 0xff00u) >> 8 & 0xff00u) +
                     ((((B * A + half) >> 8) * 0xffu + 0xffu) >> 8 & 0xffu);
      uint32_t oma = 256 - A;
      uint32_t rr = arith == SAF_BLIT_ARITH_13 ? 0 : 0xff0000u, rg = arith == SAF_BLIT_ARITH_13 ? 0 : 0xff00u,
               rb = arith == SAF_BLIT_ARITH_13 ? 0 : 0xffu;
      int cap = arith == SAF_BLIT_ARITH_SHIPPED;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          uint32_t dr = ((D & 0xff0000u) * oma + rr) >> 8 & 0xff0000u, dg = ((D & 0xff00u) * oma + rg) >> 8 & 0xff00u,
                   db = ((D & 0xffu) * oma + rb) >> 8 & 0xffu;
          if (cap)
            p[i] = d->top | min32((src & 0xff0000u) + dr, 0xff0000u) | min32((src & 0xff00u) + dg, 0xff00u) |
                   min32((src & 0xffu) + db, 0xffu);
          else
            p[i] = d->top | (src + dr + dg + db);
        }
      }
    }
  } else if (d->kind == SAF_BLIT_SCREEN16) {
    if (mode == SAF_BLIT_ADDITIVE) {
      uint32_t rc = ((R * A) / 255) >> 3, gc = ((G * A) / 255) >> 2, bc = ((B * A) / 255) >> 3;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint16_t* p = row16(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          p[i] = (uint16_t)(min32(((D & 0xf800u) >> 11) + rc, 31) << 11 | min32(((D & 0x07e0u) >> 5) + gc, 63) << 5 |
                            min32((D & 0x1fu) + bc, 31));
        }
      }
    } else if (A == 255) {
      uint16_t v = (uint16_t)(((R * 0xf800u + 0xf800u) >> 8 & 0xf800u) | ((G * 0x07e0u + 0x07e0u) >> 8 & 0x07e0u) |
                              ((B * 0x1fu + 0x1fu) >> 8 & 0x1fu));
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint16_t* p = row16(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) p[i] = v;
      }
    } else {
      uint32_t src = ((((R * A + 0x80) >> 8) * 0xf800u + 0xf800u) >> 8 & 0xf800u) +
                     ((((G * A + 0x80) >> 8) * 0x07e0u + 0x07e0u) >> 8 & 0x07e0u) +
                     ((((B * A + 0x80) >> 8) * 0x1fu + 0x1fu) >> 8 & 0x1fu);
      uint32_t oma = 256 - A;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint16_t* p = row16(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          p[i] = (uint16_t)(src + (((D & 0xf800u) * oma + 0xf800u) >> 8 & 0xf800u) +
                            (((D & 0x07e0u) * oma + 0x07e0u) >> 8 & 0x07e0u) + (((D & 0x1fu) * oma + 0x1fu) >> 8 & 0x1fu));
        }
      }
    }
  } else if (d->kind == SAF_BLIT_IMAGE32) {
    for (int32_t y = r.y; y < r.y + r.h; y++) {
      uint32_t* p = row32(d, y) + r.x;
      if (A == 255) {
        for (int32_t i = 0; i < r.w; i++) p[i] = c;
        continue;
      }
      for (int32_t i = 0; i < r.w; i++) {
        uint32_t D = p[i];
        uint32_t dA = D >> 24;
        uint32_t nA = dA + ((255 - dA) * A) / 255;
        uint32_t na = 255 * A / nA;
        uint32_t oma = 256 - na;
        if (arith == SAF_BLIT_ARITH_13)
          p[i] = (nA << 24) | ((((D & 0xff00ffu) * oma + (c & 0xff00ffu) * na) >> 8) & 0xff00ffu) |
                 ((((D & 0x00ff00u) * oma + (c & 0x00ff00u) * na) >> 8) & 0x00ff00u);
        else
          p[i] = (nA << 24) | (((((D & 0x0000ffu) * oma) >> 8) + (((c & 0x0000ffu) * na) >> 8)) & 0x0000ffu) |
                 (((((D & 0x00ff00u) * oma) >> 8) + (((c & 0x00ff00u) * na) >> 8)) & 0x00ff00u) |
                 (((((D & 0xff0000u) * oma) >> 8) + (((c & 0xff0000u) * na) >> 8)) & 0xff0000u);
      }
    }
  }
}

void saf_blit_fill_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r) {
  if (!st || !r || CA(st->color) == 0) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  fill_raw(&d, isect(moved(r, st->tx, st->ty), clip), st->color, st->draw_mode, st->arith);
}

void saf_blit_draw_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r) {
  if (!st || !r || CA(st->color) == 0) return;
  /* four fills, as SAF draws it whether or not the outline is clipped; a 0 by 0 outline is
   * one pixel filled twice */
  saf_blit_rect a = rect(r->x, r->y, r->w + 1, 1);
  saf_blit_rect b = rect(r->x, r->y + r->h, r->w + 1, 1);
  saf_blit_rect c = rect(r->x, r->y + 1, 1, r->h - 1);
  saf_blit_rect e = rect(r->x + r->w, r->y + 1, 1, r->h - 1);
  saf_blit_fill_rect(st, dst, &a);
  saf_blit_fill_rect(st, dst, &b);
  saf_blit_fill_rect(st, dst, &c);
  saf_blit_fill_rect(st, dst, &e);
}

void saf_blit_clear_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r) {
  if (!st || !r) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  saf_blit_rect dr = isect(moved(r, st->tx, st->ty), clip);
  for (int32_t y = dr.y; y < dr.y + dr.h; y++) {
    if (d.kind == SAF_BLIT_SCREEN16) {
      memset(row16(&d, y) + dr.x, 0, (size_t)dr.w * 2);
    } else if (d.top) {
      uint32_t* p = row32(&d, y) + dr.x;
      for (int32_t i = 0; i < dr.w; i++) p[i] = d.top;
    } else {
      memset(row32(&d, y) + dr.x, 0, (size_t)dr.w * 4);
    }
  }
}

/* ---- lines -------------------------------------------------------------------------------- */

/* One pixel of a sloped line. 1.3 packs the colour with half a step of rounding for lines
 * (the mask shifted right one), unlike fills. */
typedef struct LinePen {
  int kind, mode;
  uint32_t A, src, oma, rc, gc, bc;
  uint32_t top; /* a 32-bit pixel's top byte: 0xff into an image with alpha, else Dst::top */
  saf_blit_rect clip;
} LinePen;

static void pen_init(LinePen* p, const Dst* d, uint32_t c, int mode, saf_blit_rect clip) {
  uint32_t A = CA(c), R = CR(c), G = CG(c), B = CB(c);
  int kind = d->kind;
  p->kind = kind;
  p->top = (kind == SAF_BLIT_IMAGE32) ? 0xff000000u : d->top;
  p->clip = clip;
  p->mode = mode;
  p->A = A;
  p->oma = 256 - A;
  if (kind == SAF_BLIT_SCREEN16) {
    if (A == 255) {
      p->src = ((R * 0xf800u + 0x7c00u) >> 8 & 0xf800u) | ((G * 0x07e0u + 0x03f0u) >> 8 & 0x07e0u) |
               ((B * 0x1fu + 0x0fu) >> 8 & 0x1fu);
    } else {
      p->src = ((((R * A + 0x80) >> 8) * 0xf800u + 0x7c00u) >> 8 & 0xf800u) +
               ((((G * A + 0x80) >> 8) * 0x07e0u + 0x03f0u) >> 8 & 0x07e0u) +
               ((((B * A + 0x80) >> 8) * 0x1fu + 0x0fu) >> 8 & 0x1fu);
    }
    p->rc = ((R * A) / 255) >> 3;
    p->gc = ((G * A) / 255) >> 2;
    p->bc = ((B * A) / 255) >> 3;
  } else {
    uint32_t top = p->top;
    if (A == 255) {
      p->src = top | ((R * 0xff0000u + 0x7f8000u) >> 8 & 0xff0000u) | ((G * 0xff00u + 0x7f80u) >> 8 & 0xff00u) |
               ((B * 0xffu + 0x7fu) >> 8 & 0xffu);
    } else {
      p->src = top | ((((R * A + 0x80) >> 8) * 0xff0000u + 0x7f8000u) >> 8 & 0xff0000u) |
               ((((G * A + 0x80) >> 8) * 0xff00u + 0x7f80u) >> 8 & 0xff00u) |
               ((((B * A + 0x80) >> 8) * 0xffu + 0x7fu) >> 8 & 0xffu);
    }
    p->rc = (R * A) / 255;
    p->gc = (G * A) / 255;
    p->bc = (B * A) / 255;
  }
}

/* Pixels outside the pen's clip are left out; clip_line can let the stepping run past it (see
 * there). */
static void pen_plot(const LinePen* p, const Dst* d, int32_t x, int32_t y) {
  if (x < p->clip.x || y < p->clip.y || x - p->clip.x >= p->clip.w || y - p->clip.y >= p->clip.h) return;
  if (p->kind == SAF_BLIT_SCREEN16) {
    uint16_t* q = row16(d, y) + x;
    uint32_t D = *q;
    if (p->mode == SAF_BLIT_ADDITIVE) {
      *q = (uint16_t)(min32(((D & 0xf800u) >> 11) + p->rc, 31) << 11 | min32(((D & 0x07e0u) >> 5) + p->gc, 63) << 5 |
                      min32((D & 0x1fu) + p->bc, 31));
    } else if (p->A == 255) {
      *q = (uint16_t)p->src;
    } else {
      *q = (uint16_t)(p->src + (((D & 0xf800u) * p->oma + 0x7c00u) >> 8 & 0xf800u) +
                      (((D & 0x07e0u) * p->oma + 0x03f0u) >> 8 & 0x07e0u) + (((D & 0x1fu) * p->oma + 0x0fu) >> 8 & 0x1fu));
    }
    return;
  }
  uint32_t* q = row32(d, y) + x;
  uint32_t D = *q;
  if (p->mode == SAF_BLIT_ADDITIVE) {
    *q = p->top | min32(((D >> 16) & 0xff) + p->rc, 255) << 16 | min32(((D >> 8) & 0xff) + p->gc, 255) << 8 |
         min32((D & 0xff) + p->bc, 255);
  } else if (p->A == 255) {
    *q = p->src;
  } else {
    *q = p->src + (((D & 0xff0000u) * p->oma + 0x7f8000u) >> 8 & 0xff0000u) +
         (((D & 0xff00u) * p->oma + 0x7f80u) >> 8 & 0xff00u) + (((D & 0xffu) * p->oma + 0x7fu) >> 8 & 0xffu);
  }
}

/* A point on the line from (x0, y0) to (x1, y1) as exact fractions n / den, den > 0. */
typedef struct LinePt {
  int64_t xn, yn, den;
} LinePt;

static LinePt pt_int(int32_t x, int32_t y) {
  LinePt p;
  p.xn = x;
  p.yn = y;
  p.den = 1;
  return p;
}

/* Is n / den below v, above v... compared without dividing. */
static int64_t cmp_q(int64_t n, int64_t den, int64_t v) {
  int64_t r = n - v * den;
  return r < 0 ? -1 : r > 0 ? 1 : 0;
}

static int64_t floor_div(int64_t n, int64_t den) {
  int64_t q = n / den;
  if ((n % den != 0) && ((n < 0) != (den < 0))) q--;
  return q;
}

/* The point of the full line where x (or y) equals v. */
static LinePt at_x(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int64_t v) {
  /* y = y0 + (v - x0) * (y1 - y0) / (x1 - x0), with the denominator made positive */
  LinePt p;
  int64_t dx = (int64_t)x1 - x0;
  int64_t sgn = dx < 0 ? -1 : 1;
  p.den = dx * sgn;
  p.xn = v * p.den;
  p.yn = (int64_t)y0 * p.den + (v - x0) * (((int64_t)y1 - y0) * sgn);
  return p;
}

static LinePt at_y(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int64_t v) {
  LinePt p;
  int64_t dy = (int64_t)y1 - y0;
  int64_t sgn = dy < 0 ? -1 : 1;
  p.den = dy * sgn;
  p.yn = v * p.den;
  p.xn = (int64_t)x0 * p.den + (v - y0) * (((int64_t)x1 - x0) * sgn);
  return p;
}

/* Graphics::DrawLineClipHelper with exact fractions in place of doubles: x first, then y. An end
 * left of (or above) the clip moves along the line to its edge. An end at or past the right (or
 * bottom) edge moves back to the last pixel column (or row); one that is past the last pixel
 * but short of the edge stays where it is.
 * Moving an end in y finds it again on the whole line, so it can land outside the clip in x: for
 * a shallow line whose end sits just below the last row, far outside, even past the image. 1.3
 * does the same. The pixels it steps inside the clip are kept as they are, and the others are
 * dropped as they're drawn. */
static int clip_line(saf_blit_rect c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, LinePt* s, LinePt* e) {
  *s = pt_int(x0, y0);
  *e = pt_int(x1, y1);
  int64_t left = c.x, right = (int64_t)c.x + c.w, top = c.y, bottom = (int64_t)c.y + c.h;
  /* order by x */
  if (s->xn * e->den > e->xn * s->den) {
    LinePt t = *s;
    *s = *e;
    *e = t;
  }
  if (cmp_q(s->xn, s->den, left) < 0) {
    if (cmp_q(e->xn, e->den, left) < 0) return 0;
    *s = at_x(x0, y0, x1, y1, left);
  }
  if (cmp_q(e->xn, e->den, right) >= 0) {
    if (cmp_q(s->xn, s->den, right) >= 0) return 0;
    *e = at_x(x0, y0, x1, y1, right - 1);
  }
  /* order by y */
  if (s->yn * e->den > e->yn * s->den) {
    LinePt t = *s;
    *s = *e;
    *e = t;
  }
  if (cmp_q(s->yn, s->den, top) < 0) {
    if (cmp_q(e->yn, e->den, top) < 0) return 0;
    *s = at_y(x0, y0, x1, y1, top);
  }
  if (cmp_q(e->yn, e->den, bottom) >= 0) {
    if (cmp_q(s->yn, s->den, bottom) >= 0) return 0;
    *e = at_y(x0, y0, x1, y1, bottom - 1);
  }
  return 1;
}

/* 1.3 converts its double terms to int, which truncates toward zero. */
static int64_t trunc_div(int64_t n, int64_t den) { return n / den; }

/* Which end coordinate's fraction 1.3 adds into the starting error term. It differs by branch:
 * see saf_blit_line. */
enum { FRAC_NONE, FRAC_X, FRAC_Y };

/* The stepping of 1.3's sloped lines (DDImage::NormalDrawLine and the others, which step the
 * same way). The ends are exact fractions over one denominator den, both inside the clip, so
 * the int conversions 1.3 makes are floors. It steps one pixel per column, or per row when the
 * line is at least as steep as 45 degrees, from the left (or top) end, and stops if a step
 * would leave the box the two ends span. frac_h and frac_v say which fraction starts the error
 * term in each case. */
static void line_steps(const LinePen* pen, const Dst* d, int64_t sx, int64_t sy, int64_t ex, int64_t ey, int64_t den,
                       int frac_h, int frac_v) {
  int64_t min_x = sx < ex ? sx : ex, max_x = sx < ex ? ex : sx;
  int64_t min_y = sy < ey ? sy : ey, max_y = sy < ey ? ey : sy;
  int64_t dv = ey - sy, dh = ex - sx;
  int64_t adv = dv < 0 ? -dv : dv, adh = dh < 0 ? -dh : dh;
  int32_t inc = 1;
  int64_t t;
  if (adv < adh) {
    if (dh < 0) {
      dh = -dh;
      dv = -dv;
      t = sx, sx = ex, ex = t;
      t = sy, sy = ey, ey = t;
    }
    if (dv < 0) {
      dv = -dv;
      inc = -1;
    }
    int32_t cx = (int32_t)(sx / den), cy = (int32_t)(sy / den);
    pen_plot(pen, d, cx, cy);
    cx++;
    int64_t G = trunc_div(2 * dv - dh, den), d1 = trunc_div(2 * (dv - dh), den), d2 = trunc_div(2 * dv, den);
    int64_t f = frac_h == FRAC_Y ? sy % den : frac_h == FRAC_X ? sx % den : 0;
    G = trunc_div(G * den + d2 * f, den);
    while ((int64_t)cx * den <= ex) {
      if (G > 0) {
        G += d1;
        cy += inc;
        if ((int64_t)cx * den < min_x || (int64_t)cy * den < min_y || (int64_t)cx * den > max_x ||
            (int64_t)cy * den > max_y)
          break;
      } else {
        G += d2;
      }
      pen_plot(pen, d, cx, cy);
      cx++;
    }
  } else {
    if (dv < 0) {
      dh = -dh;
      dv = -dv;
      t = sx, sx = ex, ex = t;
      t = sy, sy = ey, ey = t;
    }
    if (dh < 0) {
      dh = -dh;
      inc = -1;
    }
    int32_t cx = (int32_t)(sx / den), cy = (int32_t)(sy / den);
    pen_plot(pen, d, cx, cy);
    cy++;
    int64_t G = trunc_div(2 * dh - dv, den), d1 = trunc_div(2 * (dh - dv), den), d2 = trunc_div(2 * dh, den);
    int64_t f = frac_v == FRAC_X ? sx % den : 0;
    G = trunc_div(G * den + d2 * f, den);
    while ((int64_t)cy * den <= ey) {
      if (G > 0) {
        G += d1;
        cx += inc;
        if ((int64_t)cx * den < min_x || (int64_t)cy * den < min_y || (int64_t)cx * den > max_x ||
            (int64_t)cy * den > max_y)
          break;
      } else {
        G += d2;
      }
      pen_plot(pen, d, cx, cy);
      cy++;
    }
  }
}

/* Longest line, in either direction, that saf_blit_line draws. It keeps the exact arithmetic
 * inside 64 bits. */
#define LINE_MAX_SPAN (1 << 20)

void saf_blit_line(const saf_blit_state* st, const saf_blit_dest* dst, int32_t x0, int32_t y0, int32_t x1,
                   int32_t y1) {
  if (!st || CA(st->color) == 0) return;
  Dst d;
  saf_blit_rect c = dst_begin(st, dst, &d);
  if (empty(c)) return;
  int ok = 1;
  x0 = add_ok(x0, st->tx, &ok);
  x1 = add_ok(x1, st->tx, &ok);
  y0 = add_ok(y0, st->ty, &ok);
  y1 = add_ok(y1, st->ty, &ok);
  if (!ok) return;
  int64_t span_x = (int64_t)x1 - x0, span_y = (int64_t)y1 - y0;
  if (span_x < -LINE_MAX_SPAN || span_x > LINE_MAX_SPAN || span_y < -LINE_MAX_SPAN || span_y > LINE_MAX_SPAN) return;
  LinePt s, e;
  if (!clip_line(c, x0, y0, x1, y1, &s, &e)) return;
  int32_t sx = (int32_t)floor_div(s.xn, s.den), sy = (int32_t)floor_div(s.yn, s.den);
  int32_t ex = (int32_t)floor_div(e.xn, e.den), ey = (int32_t)floor_div(e.yn, e.den);
  if (span_x == 0 || span_y == 0) {
    /* level and upright lines are fills, which draw a translucent colour differently from the
     * sloped-line pixels */
    saf_blit_rect box = rect(sx < ex ? sx : ex, sy < ey ? sy : ey, (sx < ex ? ex - sx : sx - ex) + 1,
                             (sy < ey ? ey - sy : sy - ey) + 1);
    /* an end can be outside the clip in x (clip_line) */
    fill_raw(&d, isect(box, c), st->color, st->draw_mode, st->arith);
    return;
  }
  /* every clipped end is a multiple of 1 / |span_x| or 1 / |span_y| */
  int64_t den = (span_x < 0 ? -span_x : span_x) * (span_y < 0 ? -span_y : span_y);
  int64_t ks = den / s.den, ke = den / e.den;
  /* 1.3's line branches don't agree on which fraction seeds the error term: the 32-bit
   * translucent ones take x's for both slopes, and the 32-bit additive ones take none */
  int opaque = CA(st->color) == 255;
  int frac_h = FRAC_Y, frac_v = FRAC_X;
  if (d.kind != SAF_BLIT_SCREEN16) {
    if (st->draw_mode == SAF_BLIT_ADDITIVE) frac_h = frac_v = FRAC_NONE;
    else if (!opaque) frac_h = FRAC_X;
  }
  LinePen pen;
  pen_init(&pen, &d, st->color, st->draw_mode, c);
  line_steps(&pen, &d, s.xn * ks, s.yn * ks, e.xn * ke, e.yn * ke, den, frac_h, frac_v);
}

/* ---- polygons ----------------------------------------------------------------------------- */

/* An edge crossing the current scanline: its x there is xn / den, and it moves dxn / den per
 * scanline. */
typedef struct PolyEdge {
  int64_t xn, dxn, den;
  uint32_t i;
} PolyEdge;

typedef struct Poly {
  const int32_t* xy;
  uint32_t n;
  int32_t tx, ty;
  PolyEdge act[SAF_BLIT_POLY_MAX_POINTS];
  uint32_t nact;
} Poly;

static int32_t px_(const Poly* p, uint32_t i) { return p->xy[2 * i]; }
static int32_t py_(const Poly* p, uint32_t i) { return p->xy[2 * i + 1]; }

static void poly_delete(Poly* p, uint32_t i) {
  uint32_t j = 0;
  while (j < p->nact && p->act[j].i != i) j++;
  if (j >= p->nact) return;
  p->nact--;
  memmove(&p->act[j], &p->act[j + 1], (p->nact - j) * sizeof(PolyEdge));
}

/* Graphics::PFInsert: the edge from vertex i to the next, with its x where it crosses the
 * middle of scanline y. */
static void poly_insert(Poly* p, uint32_t i, int32_t y) {
  uint32_t j = i < p->n - 1 ? i + 1 : 0;
  uint32_t a = i, b = j;
  if (!(py_(p, i) < py_(p, j))) a = j, b = i;
  int64_t dy = (int64_t)py_(p, b) - py_(p, a);
  int64_t dx = (int64_t)px_(p, b) - px_(p, a);
  PolyEdge* e = &p->act[p->nact++];
  e->den = 2 * dy;
  e->dxn = 2 * dx;
  /* x = dx/dy * (y + 0.5 - ay - ty) + ax + tx, times 2 dy */
  e->xn = dx * (2 * (int64_t)y + 1 - 2 * ((int64_t)py_(p, a) + p->ty)) + 2 * dy * ((int64_t)px_(p, a) + p->tx);
  e->i = i;
}

static int edge_less(const PolyEdge* a, const PolyEdge* b) { return a->xn * b->den < b->xn * a->den; }

void saf_blit_poly_fill(const saf_blit_state* st, const saf_blit_dest* dst, const int32_t* xy, uint32_t n,
                        int convex) {
  (void)convex; /* 1.3's convex short cut is its Direct3D path; software fills every polygon alike */
  if (!st || !xy || n < 3 || n > SAF_BLIT_POLY_MAX_POINTS || CA(st->color) == 0) return;
  Dst d;
  saf_blit_rect c = dst_begin(st, dst, &d);
  if (empty(c)) return;

  Poly p;
  p.xy = xy;
  p.n = n;
  p.tx = st->tx;
  p.ty = st->ty;
  p.nact = 0;

  /* vertex indices sorted by y; ties keep no particular order in 1.3 (its qsort comparator
   * never says equal), and the order of tied vertices doesn't change the spans */
  uint32_t ind[SAF_BLIT_POLY_MAX_POINTS];
  for (uint32_t k = 0; k < n; k++) ind[k] = k;
  for (uint32_t k = 1; k < n; k++) {
    uint32_t v = ind[k], j = k;
    while (j > 0 && py_(&p, ind[j - 1]) > py_(&p, v)) {
      ind[j] = ind[j - 1];
      j--;
    }
    ind[j] = v;
  }

  int32_t min_x = c.x, max_x = c.x + c.w - 1, min_y = c.y, max_y = c.y + c.h - 1;
  /* scanline y is at y + 0.5; with whole-pixel vertices, ceil(top - 0.5) is top and
   * floor(bottom - 0.5) is bottom - 1 */
  int32_t y0 = py_(&p, ind[0]) + p.ty;
  int32_t y1 = py_(&p, ind[n - 1]) + p.ty - 1;
  if (y0 < min_y) y0 = min_y;
  if (y1 > max_y) y1 = max_y;

  uint32_t k = 0;
  for (int32_t y = y0; y <= y1; y++) {
    for (; k < n && py_(&p, ind[k]) + p.ty <= y; k++) {
      uint32_t i = ind[k];
      uint32_t j = i > 0 ? i - 1 : n - 1;
      if (py_(&p, j) + p.ty < y) poly_delete(&p, j);
      else if (py_(&p, j) + p.ty > y) poly_insert(&p, j, y);
      j = i < n - 1 ? i + 1 : 0;
      if (py_(&p, j) + p.ty < y) poly_delete(&p, i);
      else if (py_(&p, j) + p.ty > y) poly_insert(&p, i, y);
    }
    /* sort the active edges by x */
    for (uint32_t a = 1; a < p.nact; a++) {
      PolyEdge v = p.act[a];
      uint32_t b = a;
      while (b > 0 && edge_less(&v, &p.act[b - 1])) {
        p.act[b] = p.act[b - 1];
        b--;
      }
      p.act[b] = v;
    }
    for (uint32_t j = 0; j + 1 < p.nact; j += 2) {
      PolyEdge* l = &p.act[j];
      PolyEdge* r = &p.act[j + 1];
      /* xl = ceil(x - 0.5), xr = floor(x - 0.5), with x = xn / den */
      int64_t xl = -floor_div(-(2 * l->xn - l->den), 2 * l->den);
      int64_t xr = floor_div(2 * r->xn - r->den, 2 * r->den);
      if (xl < min_x) xl = min_x;
      if (xr > max_x) xr = max_x;
      if (xl <= xr)
        fill_raw(&d, rect((int32_t)xl, y, (int32_t)(xr - xl + 1), 1), st->color, st->draw_mode, st->arith);
      l->xn += l->dxn;
      r->xn += r->dxn;
    }
  }
}

/* ---- blits -------------------------------------------------------------------------------- */

/* What one image draw needs to blend a span. */
typedef struct BlitOp {
  int kind;                /* SAF_BLIT_SCREEN32 and so on */
  int mode;                /* SAF_BLIT_NORMAL or _ADDITIVE */
  int white;               /* the colour is opaque white: no colorize */
  int grey;                /* the colour's premultiplied channels are equal (1.3's packed paths) */
  int src_has_alpha;       /* MemoryImage::AdditiveBlt asks the source */
  uint32_t ca, cr, cg, cb; /* alpha, and the channels times alpha / 255 */
  uint32_t R, G, B;        /* the colour's own channels */
  int arith;               /* SAF_BLIT_ARITH_SHIPPED or _13 */
  uint32_t top;            /* Dst::top, for the 32-bit display blends */
  int run_length;          /* plain blits take MI_NormalBlt's run-length branch (blit_common sets it) */
} BlitOp;

static void op_init(BlitOp* op, const Dst* d, int kind, int mode, uint32_t color, const saf_blit_source* src,
                    int arith) {
  op->kind = kind;
  op->top = d->top;
  op->run_length = 0;
  op->arith = arith;
  op->mode = mode;
  op->white = (color == 0xffffffffu);
  op->ca = CA(color);
  op->R = CR(color);
  op->G = CG(color);
  op->B = CB(color);
  op->cr = (op->R * op->ca) / 255;
  op->cg = (op->G * op->ca) / 255;
  op->cb = (op->B * op->ca) / 255;
  op->grey = (op->cr == op->cg && op->cg == op->cb);
  op->src_has_alpha = (src->flags & SAF_BLIT_SRC_HAS_ALPHA) != 0;
}

/* DDI_AlphaBlt.inc, 32 bits: n source pixels onto n destination pixels. */
static void span_screen32(const BlitOp* op, uint32_t* d, const uint32_t* s, int32_t n) {
  if (op->mode == SAF_BLIT_ADDITIVE) {
    /* DDI_Additive.inc: a pixel whose premultiplied colour is black is skipped */
    for (int32_t i = 0; i < n; i++) {
      uint32_t N = native32(s[i]);
      if ((N & 0xffffffu) == 0) continue;
      uint32_t D = d[i];
      uint32_t nr = (N >> 16) & 0xff, ng = (N >> 8) & 0xff, nb = N & 0xff;
      if (!op->white) {
        nr = (nr * op->cr) >> 8;
        ng = (ng * op->cg) >> 8;
        nb = (nb * op->cb) >> 8;
      }
      d[i] = op->top | min32(((D >> 16) & 0xff) + nr, 255) << 16 | min32(((D >> 8) & 0xff) + ng, 255) << 8 |
             min32((D & 0xff) + nb, 255);
    }
    return;
  }
  if (op->white) {
    for (int32_t i = 0; i < n; i++) {
      uint32_t a = s[i] >> 24;
      if (a == 255) {
        d[i] = op->top | s[i];
      } else if (a != 0) {
        uint32_t N = native32(s[i]), D = d[i], oma = 256 - a;
        d[i] = op->top |
               (N + ((((D & 0xff00ffu) * oma) >> 8) & 0xff00ffu) + ((((D & 0x00ff00u) * oma) >> 8) & 0x00ff00u));
      }
    }
    return;
  }
  for (int32_t i = 0; i < n; i++) {
    uint32_t a = s[i] >> 24;
    if (a == 0) continue;
    uint32_t N = native32(s[i]), D = d[i];
    if (a == 255 && op->ca == 255) {
      d[i] = op->top | ((((N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) + (((N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
                        (((N & 0xffu) * op->cb) >> 8 & 0xffu));
    } else {
      uint32_t oma = 256 - (a * op->ca) / 255;
      d[i] = op->top | ((((D & 0xff0000u) * oma + (N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) +
                        (((D & 0xff00u) * oma + (N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
                        (((D & 0xffu) * oma + (N & 0xffu) * op->cb) >> 8 & 0xffu));
    }
  }
}

/* DDI_AlphaBlt.inc and DDI_Additive.inc, 16 bits, 565. With SAF_BLIT_ARITH_13, plain and grey
 * colors take 1.3's OPTIMIZE_SOFTWARE_DRAWING short cuts, which blend two channels in one word
 * with 5-bit factors. The shipped framework has no short cut and blends every color with full
 * 8-bit factors, one channel at a time. */
static void span_screen16(const BlitOp* op, uint16_t* d, const uint32_t* s, int32_t n) {
  if (op->mode == SAF_BLIT_ADDITIVE) {
    for (int32_t i = 0; i < n; i++) {
      uint32_t N = native16(s[i]);
      if ((N & 0xffffffu) == 0) continue;
      uint32_t D = d[i];
      uint32_t r, g, b;
      if (op->white) {
        r = ((D & 0xf800u) + (N & 0xf800u)) >> 11;
        g = ((D & 0x07e0u) + (N & 0x07e0u)) >> 5;
        b = (D & 0x1fu) + (N & 0x1fu);
      } else {
        r = ((D & 0xf800u) >> 11) + ((((N & 0xf800u) >> 11) * op->cr) >> 8);
        g = ((D & 0x07e0u) >> 5) + ((((N & 0x07e0u) >> 5) * op->cg) >> 8);
        b = (D & 0x1fu) + (((N & 0x1fu) * op->cb) >> 8);
      }
      d[i] = (uint16_t)(min32(r, 31) << 11 | min32(g, 63) << 5 | min32(b, 31));
    }
    return;
  }
  if (op->white) {
    for (int32_t i = 0; i < n; i++) {
      uint32_t a = s[i] >> 24;
      if (a == 0) continue;
      uint32_t N = native16(s[i]);
      if (a == 255) {
        d[i] = (uint16_t)N;
      } else if (op->arith == SAF_BLIT_ARITH_13) {
        /* 1.3's 5-6-5 short cut: green and red-blue blended as one word, the factor cut to 5 bits */
        uint32_t D = d[i], oma = (256 - a) >> 3;
        uint32_t t = ((((D | D << 16) & 0x07e0f81fu) * oma) >> 5) & 0x07e0f81fu;
        d[i] = (uint16_t)(N + (t | t >> 16));
      } else {
        uint32_t D = d[i], oma = 256 - a;
        d[i] = (uint16_t)(N + (((D & 0xf800u) * oma) >> 8 & 0xf800u) + (((D & 0x07e0u) * oma) >> 8 & 0x07e0u) +
                          (((D & 0x1fu) * oma) >> 8 & 0x1fu));
      }
    }
    return;
  }
  if (op->grey && op->arith == SAF_BLIT_ARITH_13) {
    uint32_t c5 = op->cr >> 3;
    for (int32_t i = 0; i < n; i++) {
      uint32_t a = s[i] >> 24;
      if (a == 0) continue;
      uint32_t N = native16(s[i]);
      uint32_t sp = ((N & 0xffffu) | (N << 16)) & 0x07e0f81fu;
      uint32_t t;
      if (a == 255 && op->ca == 255) {
        t = ((sp * c5) >> 5) & 0x07e0f81fu;
      } else {
        uint32_t D = d[i];
        uint32_t oma = (256 - (a * op->ca) / 255) >> 3;
        t = ((((D | D << 16) & 0x07e0f81fu) * oma + sp * c5) >> 5) & 0x07e0f81fu;
      }
      d[i] = (uint16_t)(t | t >> 16);
    }
    return;
  }
  for (int32_t i = 0; i < n; i++) {
    uint32_t a = s[i] >> 24;
    if (a == 0) continue;
    uint32_t N = native16(s[i]), D = d[i];
    if (a == 255 && op->ca == 255) {
      d[i] = (uint16_t)((((N & 0xf800u) * op->cr) >> 8 & 0xf800u) + (((N & 0x07e0u) * op->cg) >> 8 & 0x07e0u) +
                        (((N & 0x1fu) * op->cb) >> 8 & 0x1fu));
    } else {
      uint32_t oma = 256 - (a * op->ca) / 255;
      d[i] = (uint16_t)((((D & 0xf800u) * oma + (N & 0xf800u) * op->cr) >> 8 & 0xf800u) +
                        (((D & 0x07e0u) * oma + (N & 0x07e0u) * op->cg) >> 8 & 0x07e0u) +
                        (((D & 0x1fu) * oma + (N & 0x1fu) * op->cb) >> 8 & 0x1fu));
    }
  }
}

/* MI_NormalBlt.inc and MI_AdditiveBlt.inc: an image with alpha as destination. The blend works
 * out the destination's new alpha and weights the source by it. With SAF_BLIT_ARITH_13, plain and
 * grey colors take 1.3's short cuts, which blend red and blue as one word; the shipped framework
 * takes the general path for every color, and the two truncate in a different order. */
static void span_image32(const BlitOp* op, uint32_t* d, const uint32_t* s, int32_t n) {
  if (op->mode == SAF_BLIT_ADDITIVE) {
    uint32_t cr = op->cr, cg = op->cg, cb = op->cb;
    for (int32_t i = 0; i < n; i++) {
      uint32_t S = s[i], D = d[i], a = S >> 24, r, g, b;
      if (op->white) {
        if (op->src_has_alpha) {
          r = ((D & 0xff0000u) + (((S & 0xff0000u) * a) >> 8)) >> 16;
          g = ((D & 0x00ff00u) + (((S & 0x00ff00u) * a) >> 8)) >> 8;
          b = (D & 0x0000ffu) + (((S & 0x0000ffu) * a) >> 8);
        } else {
          r = ((D & 0xff0000u) + (S & 0xff0000u)) >> 16;
          g = ((D & 0x00ff00u) + (S & 0x00ff00u)) >> 8;
          b = (D & 0x0000ffu) + (S & 0x0000ffu);
        }
      } else if (op->src_has_alpha) {
        r = ((D & 0xff0000u) + (((((S & 0xff0000u) * cr) >> 8) * a) >> 8)) >> 16;
        g = ((D & 0x00ff00u) + (((((S & 0x00ff00u) * cg) >> 8) * a) >> 8)) >> 8;
        b = (D & 0x0000ffu) + (((((S & 0x0000ffu) * cb) >> 8) * a) >> 8);
      } else {
        r = ((D & 0xff0000u) + (((S & 0xff0000u) * cr) >> 8)) >> 16;
        g = ((D & 0x00ff00u) + (((S & 0x00ff00u) * cg) >> 8)) >> 8;
        b = (D & 0x0000ffu) + (((S & 0x0000ffu) * cb) >> 8);
      }
      d[i] = (D & 0xff000000u) | min32(r, 255) << 16 | min32(g, 255) << 8 | min32(b, 255);
    }
    return;
  }
  if (op->run_length) {
    /* MI_NormalBlt.inc's run-length branch: the runs it steps by are runs of source pixels
     * with alpha 0, 255 or something between, so it comes to the same as deciding per pixel.
     * An opaque pixel is copied, and a translucent one blended without the destination's alpha
     * and written opaque. */
    for (int32_t i = 0; i < n; i++) {
      uint32_t S = s[i], D = d[i], a = S >> 24;
      if (a == 0) continue;
      if (a == 255) {
        d[i] = S;
        continue;
      }
      uint32_t oma = 256 - a;
      if (op->arith == SAF_BLIT_ARITH_13)
        d[i] = 0xff000000u | (((((D & 0xff00ffu) * oma) >> 8) + (((S & 0xff00ffu) * a) >> 8)) & 0xff00ffu) |
               (((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a) >> 8)) & 0x00ff00u);
      else
        d[i] = 0xff000000u | (((((D & 0x0000ffu) * oma) >> 8) + (((S & 0x0000ffu) * a) >> 8)) & 0x0000ffu) |
               (((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a) >> 8)) & 0x00ff00u) |
               (((((D & 0xff0000u) * oma) >> 8) + (((S & 0xff0000u) * a) >> 8)) & 0xff0000u);
    }
    return;
  }
  for (int32_t i = 0; i < n; i++) {
    uint32_t S = s[i], D = d[i];
    uint32_t a = S >> 24;
    if (!op->white) a = (a * op->ca) / 255;
    if (a == 0) continue;
    uint32_t dA = D >> 24;
    uint32_t nA = dA + ((255 - dA) * a) / 255;
    a = 255 * a / nA;
    uint32_t oma = 256 - a;
    uint32_t rb, g;
    if (op->white && op->arith == SAF_BLIT_ARITH_13) {
      rb = ((((D & 0xff00ffu) * oma) >> 8) + (((S & 0xff00ffu) * a) >> 8)) & 0xff00ffu;
      g = ((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a) >> 8)) & 0x00ff00u;
      d[i] = (nA << 24) | rb | g;
    } else if (op->white) {
      d[i] = (nA << 24) | (((((D & 0x0000ffu) * oma) >> 8) + (((S & 0x0000ffu) * a) >> 8)) & 0x0000ffu) |
             (((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a) >> 8)) & 0x00ff00u) |
             (((((D & 0xff0000u) * oma) >> 8) + (((S & 0xff0000u) * a) >> 8)) & 0xff0000u);
    } else if (op->R == op->G && op->G == op->B && op->arith == SAF_BLIT_ARITH_13) {
      uint32_t c = op->R;
      rb = ((((D & 0xff00ffu) * oma) >> 8) + (((((S & 0xff00ffu) * c) >> 8) & 0xff00ffu) * a >> 8)) & 0xff00ffu;
      g = ((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * c * a) >> 16)) & 0x00ff00u;
      d[i] = (nA << 24) | rb | g;
    } else {
      d[i] = (nA << 24) | (((((D & 0x0000ffu) * oma) >> 8) + (((S & 0x0000ffu) * a * op->B) >> 16)) & 0x0000ffu) |
             (((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a * op->G) >> 16)) & 0x00ff00u) |
             (((((D & 0xff0000u) * oma) >> 8) + (((((S & 0xff0000u) * a) >> 8) * op->R) >> 8)) & 0xff0000u);
    }
  }
}

/* Draws sr of the source at (x, y) in the destination; both rects are already clipped and
 * inside their images. mirror reverses each row. */
static void blit_raw(const Dst* d, const BlitOp* op, const saf_blit_source* src, saf_blit_rect sr, int32_t x,
                     int32_t y, int mirror) {
  uint32_t buf[SAF_BLIT_CHUNK];
  uint32_t rev[SAF_BLIT_CHUNK];
  for (int32_t row = 0; row < sr.h; row++) {
    for (int32_t done = 0; done < sr.w;) {
      int32_t n = sr.w - done;
      if (n > SAF_BLIT_CHUNK) n = SAF_BLIT_CHUNK;
      const uint32_t* s;
      if (!mirror) {
        s = src_span(src, sr.x + done, sr.y + row, n, buf);
      } else {
        /* destination pixels [done, done + n) from the left show source pixels counted from
         * the right */
        const uint32_t* f = src_span(src, sr.x + sr.w - done - n, sr.y + row, n, buf);
        for (int32_t i = 0; i < n; i++) rev[i] = f[n - 1 - i];
        s = rev;
      }
      int32_t dx = x + done;
      if (op->kind == SAF_BLIT_SCREEN16) span_screen16(op, row16(d, y + row) + dx, s, n);
      else if (op->kind == SAF_BLIT_SCREEN32) span_screen32(op, row32(d, y + row) + dx, s, n);
      else span_image32(op, row32(d, y + row) + dx, s, n);
      done += n;
    }
  }
}

static uint32_t image_color(const saf_blit_state* st) {
  return (st->flags & SAF_BLIT_COLORIZE) ? st->color : 0xffffffffu;
}

static int src_rect_ok(const saf_blit_source* s, const saf_blit_rect* sr) {
  return sr->x >= 0 && sr->y >= 0 && sr->w >= 0 && sr->h >= 0 && sr->x + sr->w <= s->w && sr->y + sr->h <= s->h;
}

static void blit_common(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                        int32_t y, const saf_blit_rect* src_rect, int mirror) {
  if (!st || !src_ok(src)) return;
  saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
  if (!src_rect_ok(src, &sr)) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  int ok = 1;
  x = add_ok(x, st->tx, &ok);
  y = add_ok(y, st->ty, &ok);
  if (!ok) return;
  saf_blit_rect dr = isect(rect(x, y, sr.w, sr.h), clip);
  if (empty(dr)) return;
  saf_blit_rect cs;
  if (!mirror) {
    cs = rect(sr.x + dr.x - x, sr.y + dr.y - y, dr.w, dr.h);
  } else {
    /* Graphics::DrawImageMirror: a cut on the left of the destination is a cut on the right of
     * the source */
    int32_t total = sr.w - dr.w, left = dr.x - x;
    cs = rect(sr.x + (total - left), sr.y + dr.y - y, dr.w, dr.h);
  }
  /* DDImage::BltMirror has no MemoryImage fallback: a mirrored draw onto an image with alpha
   * still takes the display arithmetic */
  int kind = (mirror && d.kind == SAF_BLIT_IMAGE32) ? SAF_BLIT_SCREEN32 : d.kind;
  BlitOp op;
  op_init(&op, &d, kind, st->draw_mode, image_color(st), src, st->arith);
  /* MemoryImage::NormalBlt checks the destination's flags: with neither set, an uncolored blit
   * takes MI_NormalBlt.inc's run-length branch */
  op.run_length = d.no_alpha && kind == SAF_BLIT_IMAGE32 && st->draw_mode == SAF_BLIT_NORMAL && op.white;
  blit_raw(&d, &op, src, cs, dr.x, dr.y, mirror);
}

void saf_blit_blit(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                   int32_t y, const saf_blit_rect* src_rect) {
  blit_common(st, dst, src, x, y, src_rect, 0);
}

void saf_blit_blit_mirror(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                          int32_t y, const saf_blit_rect* src_rect) {
  blit_common(st, dst, src, x, y, src_rect, 1);
}

void saf_blit_blit_cel(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                       int32_t y, int32_t cols, int32_t rows, int32_t cel) {
  if (!src) return;
  saf_blit_rect r = saf_blit_cel_rect(src, cols, rows, cel);
  if (empty(r)) return;
  blit_common(st, dst, src, x, y, &r, 0);
}

/* ---- stretching --------------------------------------------------------------------------- */

/* DDI_FastStretch.inc and DDI_FastStretch_Additive.inc: one destination pixel from one source
 * pixel, a 32-bit display destination. The colorized blend skips by the colorized alpha and
 * has no opaque short cut, unlike the plain blit. */
static void stretch_px32(const BlitOp* op, uint32_t* q, uint32_t S) {
  uint32_t N = native32(S), D = *q;
  if (op->mode == SAF_BLIT_ADDITIVE) {
    if (N == 0) return;
    uint32_t nr = (N >> 16) & 0xff, ng = (N >> 8) & 0xff, nb = N & 0xff;
    if (!op->white) {
      nr = (nr * op->cr) >> 8;
      ng = (ng * op->cg) >> 8;
      nb = (nb * op->cb) >> 8;
    }
    *q = op->top | min32(((D >> 16) & 0xff) + nr, 255) << 16 | min32(((D >> 8) & 0xff) + ng, 255) << 8 |
         min32((D & 0xff) + nb, 255);
    return;
  }
  if (op->white) {
    uint32_t a = N >> 24;
    if (a == 0) return;
    uint32_t oma = 256 - a;
    *q = op->top | (N + (((D & 0xff0000u) * oma) >> 8 & 0xff0000u) + (((D & 0xff00u) * oma) >> 8 & 0xff00u) +
                    (((D & 0xffu) * oma) >> 8 & 0xffu));
    return;
  }
  uint32_t a = ((N >> 24) * op->ca) / 255;
  if (a == 0) return;
  uint32_t oma = 256 - a;
  *q = op->top | ((((D & 0xff0000u) * oma + (N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) +
                  (((D & 0xff00u) * oma + (N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
                  (((D & 0xffu) * oma + (N & 0xffu) * op->cb) >> 8 & 0xffu));
}

static void stretch_px16(const BlitOp* op, uint16_t* q, uint32_t S) {
  uint32_t N = native16(S), D = *q;
  if (op->mode == SAF_BLIT_ADDITIVE) {
    if (N == 0) return;
    uint32_t r, g, b;
    if (op->white) {
      r = ((D & 0xf800u) + (N & 0xf800u)) >> 11;
      g = ((D & 0x07e0u) + (N & 0x07e0u)) >> 5;
      b = (D & 0x1fu) + (N & 0x1fu);
    } else {
      r = ((D & 0xf800u) >> 11) + ((((N & 0xf800u) >> 11) * op->cr) >> 8);
      g = ((D & 0x07e0u) >> 5) + ((((N & 0x07e0u) >> 5) * op->cg) >> 8);
      b = (D & 0x1fu) + (((N & 0x1fu) * op->cb) >> 8);
    }
    *q = (uint16_t)(min32(r, 31) << 11 | min32(g, 63) << 5 | min32(b, 31));
    return;
  }
  if (op->white) {
    uint32_t a = N >> 24;
    if (a == 0) return;
    uint32_t oma = 256 - a;
    *q = (uint16_t)(N + (((D & 0xf800u) * oma) >> 8 & 0xf800u) + (((D & 0x07e0u) * oma) >> 8 & 0x07e0u) +
                    (((D & 0x1fu) * oma) >> 8 & 0x1fu));
    return;
  }
  uint32_t a = ((N >> 24) * op->ca) / 255;
  if (a == 0) return;
  uint32_t oma = 256 - a;
  *q = (uint16_t)((((D & 0xf800u) * oma + (N & 0xf800u) * op->cr) >> 8 & 0xf800u) +
                  (((D & 0x07e0u) * oma + (N & 0x07e0u) * op->cg) >> 8 & 0x07e0u) +
                  (((D & 0x1fu) * oma + (N & 0x1fu) * op->cb) >> 8 & 0x1fu));
}

/* A pixel of the fast stretch's walk. The shipped framework steps before it reads, so its last
 * read in a row is one past the rect: the next cel, or the first pixel of the next row in
 * memory. Past the end of the source it reads the row's last pixel instead. */
static uint32_t walk_pixel(const saf_blit_source* src, int32_t x, int32_t y) {
  if (x < src->w) return src_pixel(src, x, y);
  if (y + 1 < src->h) return src_pixel(src, x - src->w, y + 1);
  return src_pixel(src, src->w - 1, y);
}

/* The nearest-pixel stretch: DDI_FastStretch.inc and DDI_FastStretch_Additive.inc. */
static void fast_stretch(const saf_blit_state* st, const Dst* d, const saf_blit_source* src, saf_blit_rect sr,
                         saf_blit_rect full, saf_blit_rect out, int mirror) {
  /* MemoryImage::StretchBltClipHelper and its mirror twin, in 16.16 with exact division where
   * 1.3 goes through doubles: the source's left edge moves by the destination's cut times the
   * scale, and each destination pixel steps the source by src / dst. */
  int64_t cut_x = mirror ? (int64_t)(full.w - out.w) - (out.x - full.x) : (int64_t)(out.x - full.x);
  int64_t cut_y = out.y - full.y;
  int64_t fx0 = (int64_t)sr.x * 65536 + floor_div(cut_x * sr.w * 65536, full.w);
  int64_t fy = (int64_t)sr.y * 65536 + floor_div(cut_y * sr.h * 65536, full.h);
  int64_t add_x = ((int64_t)sr.w * 65536) / full.w;
  int64_t add_y = ((int64_t)sr.h * 65536) / full.h;
  /* where in its step each destination pixel reads */
  if (st->sample == SAF_BLIT_SAMPLE_SHIPPED) {
    fx0 += add_x;
  } else if (st->sample != SAF_BLIT_SAMPLE_13) {
    fx0 += add_x / 2;
    fy += add_y / 2;
  }

  BlitOp op;
  op_init(&op, d, d->kind == SAF_BLIT_SCREEN16 ? SAF_BLIT_SCREEN16 : SAF_BLIT_SCREEN32, st->draw_mode,
          image_color(st), src, st->arith);
  for (int32_t row = 0; row < out.h; row++, fy += add_y) {
    int32_t sy = (int32_t)(fy >> 16);
    int64_t fx = fx0;
    for (int32_t i = 0; i < out.w; i++, fx += add_x) {
      int32_t dx = mirror ? out.x + out.w - 1 - i : out.x + i;
      uint32_t S = walk_pixel(src, (int32_t)(fx >> 16), sy);
      if (d->kind == SAF_BLIT_SCREEN16) stretch_px16(&op, row16(d, out.y + row) + dx, S);
      else stretch_px32(&op, row32(d, out.y + row) + dx, S);
    }
  }
}

/* ---- the filtered stretch ------------------------------------------------------------------ */

/* MemoryImage::SlowStretchBlt and its MI_SlowStretchBlt.inc. The framework filters into two
 * buffers it allocates: each source row resized across, then the rows resized down, four 32-bit
 * sums per pixel in the order b, g, r, a. Every step is a sum of products wrapping at 2^32, so
 * a destination pixel's sum is the same as the sum, over every source pixel that reaches it, of
 * its across factor times its down factor times the channel. That's what this works out, a row
 * of destination pixels at a time, without the buffers.
 *
 * The factors come from doubles, as in the framework; see DIFFERENCES.md. Destination pixels are
 * numbered from 1, as in the framework's buffers, which keep spare columns and rows around the
 * ones it stores. */
typedef struct Filter {
  const saf_blit_source* src;
  double sx, sy, sw, sh; /* the source rect StretchBltClipHelper worked out */
  int32_t dw, dh;        /* the destination rect, after clipping */
  int32_t sxi, syi;      /* the first source column and row read */
  int32_t swi, shi;      /* how many columns and rows are read */
  double fx, fy;         /* the shrink branch's dest / src, or the enlarge branch's step */
  double offx, offy;     /* the shrink branch's start */
  int shrink_x, shrink_y;
  int premul;            /* SAF_BLIT_FILTER_PREMUL: colour weighted by alpha while summing */
} Filter;

/* The source pixel at column x of row y, read as the framework reads its bits, as one block of
 * w * h pixels: a column past the right edge is the start of the next row. Past the end of the
 * block reads as 0. */
static uint32_t filter_pixel(const Filter* f, int32_t x, int32_t y) {
  const saf_blit_source* s = f->src;
  int64_t at = (int64_t)y * s->w + x;
  if (at < 0 || at >= (int64_t)s->w * s->h) return 0;
  return src_pixel(s, (int32_t)(at % s->w), (int32_t)(at / s->w));
}

/* Adds factor times the pixel's channels to sum[0..3] (b, g, r, a). */
static void filter_add(const Filter* f, uint32_t* sum, uint32_t factor, uint32_t p) {
  uint32_t a = p >> 24, b = p & 0xffu, g = (p >> 8) & 0xffu, r = (p >> 16) & 0xffu;
  if (f->premul) {
    b = (b * a + 127) / 255;
    g = (g * a + 127) / 255;
    r = (r * a + 127) / 255;
  }
  sum[0] += factor * b;
  sum[1] += factor * g;
  sum[2] += factor * r;
  sum[3] += factor * a;
}

/* The down factor of source row y (counted from f->syi) into destination row t, 0 when the row
 * doesn't reach it. In the enlarge branch only the two rows the code reads give a factor. */
static uint32_t filter_down(const Filter* f, int32_t y, int32_t t) {
  if (f->shrink_y) {
    double d1 = f->fy * y + f->offy;
    double d2 = d1 + f->fy;
    int32_t i1 = (int32_t)floor(d1), i2 = (int32_t)floor(d2);
    if (i1 == i2) return i1 == t ? (uint32_t)(int32_t)(256 * f->fy) : 0;
    if (i1 == t) return (uint32_t)(int32_t)(256 * (i2 - d1));
    if (i2 == t) return (uint32_t)(int32_t)(256 * (d2 - i2));
    return 0;
  }
  double s = (t - 1) * f->fy + (f->sy - (int32_t)f->sy);
  int32_t si = (int32_t)s;
  uint32_t f1 = (uint32_t)(int32_t)(256 * (1.0 - (s - si)));
  /* the last row is read twice, once for each factor */
  int32_t s2 = si == f->shi - 1 ? si : si + 1;
  return (y == si ? f1 : 0) + (y == s2 ? 256 - f1 : 0);
}

/* Adds source row y's across sums, times down, into sum for the destination columns x0 to
 * x0 + n - 1. */
static void filter_across(const Filter* f, uint32_t (*sum)[4], int32_t x0, int32_t n, int32_t y, uint32_t down) {
  int32_t row = f->syi + y;
  if (f->shrink_x) {
    for (int32_t x = 0; x < f->swi; x++) {
      double d1 = f->fx * x + f->offx;
      double d2 = d1 + f->fx;
      int32_t i1 = (int32_t)d1, i2 = (int32_t)d2;
      if (i1 + 1 < x0 || i1 >= x0 + n) continue;
      uint32_t p = filter_pixel(f, f->sxi + x, row);
      if (i1 == i2) {
        if (i1 >= x0) filter_add(f, sum[i1 - x0], down * (uint32_t)(int32_t)(257 * f->fx), p);
      } else {
        /* the second factor goes to the next column, whatever i2 is */
        if (i1 >= x0) filter_add(f, sum[i1 - x0], down * (uint32_t)(int32_t)(257 * (i2 - d1)), p);
        if (i1 + 1 < x0 + n) filter_add(f, sum[i1 + 1 - x0], down * (uint32_t)(int32_t)(257 * (d2 - i2)), p);
      }
    }
    return;
  }
  for (int32_t t = x0; t < x0 + n; t++) {
    double s = (t - 1) * f->fx + f->sx;
    int32_t si = (int32_t)s;
    uint32_t f1 = (uint32_t)(int32_t)(257 * (1.0 - (s - si)));
    filter_add(f, sum[t - x0], down * f1, filter_pixel(f, si, row));
    if (257 - f1 != 0) filter_add(f, sum[t - x0], down * (257 - f1), filter_pixel(f, si + 1, row));
  }
}

/* The framework's last loop: one destination pixel from its sums, blended into D. */
static uint32_t filter_store(const uint32_t* sum, uint32_t D, int mode) {
  int32_t b = (int32_t)(sum[0] >> 16), g = (int32_t)(sum[1] >> 16), r = (int32_t)(sum[2] >> 16),
          a = (int32_t)(sum[3] >> 16);
  if (a == 0) return D;
  if (mode == SAF_BLIT_FILTER_PREMUL) {
    /* the color was summed weighted by alpha; divide it back out */
    b = (b * 255 + a / 2) / a;
    g = (g * 255 + a / 2) / a;
    r = (r * 255 + a / 2) / a;
    if (b > 255) b = 255;
    if (g > 255) g = 255;
    if (r > 255) r = 255;
  }
  int32_t da = (int32_t)(D >> 24);
  int32_t nda = da + ((255 - da) * a) / 255;
  /* the shipped framework weights the color by its share of the new alpha; 1.3 doesn't */
  if (mode != SAF_BLIT_FILTER_13) a = 255 * a / (a + da);
  uint32_t oma = (uint32_t)(256 - a);
  return ((uint32_t)nda << 24) | ((((D & 0x0000ffu) * oma) >> 8 & 0x0000ffu) + (uint32_t)((b * a) >> 8)) |
         ((((D & 0x00ff00u) * oma) >> 8 & 0x00ff00u) + ((uint32_t)((g * a) >> 8) << 8)) |
         ((((D & 0xff0000u) * oma) >> 8 & 0xff0000u) + ((uint32_t)((r * a) >> 8) << 16));
}

/* Graphics::DrawImage with a destination rect and fast stretch off: DDImage::StretchBlt's slow
 * branch. On a display it filters into a new, empty image the size of the clipped destination
 * and blits that with the color and draw mode. An image with alpha goes to
 * MemoryImage::StretchBlt, which filters straight into it and ignores both. */
static void filtered_stretch(const saf_blit_state* st, const Dst* d, const saf_blit_source* src, saf_blit_rect sr,
                             saf_blit_rect full, saf_blit_rect out) {
  Filter f;
  f.src = src;
  f.premul = st->filter == SAF_BLIT_FILTER_PREMUL;
  f.dw = out.w;
  f.dh = out.h;
  /* StretchBltClipHelper */
  double xf = sr.w / (double)full.w, yf = sr.h / (double)full.h;
  f.sx = sr.x + (out.x - full.x) * xf;
  f.sy = sr.y + (out.y - full.y) * yf;
  f.sw = sr.w + (out.w - full.w) * xf;
  f.sh = sr.h + (out.h - full.h) * yf;
  if (!(f.sw > 0 && f.sh > 0)) return;

  f.sxi = (int32_t)floor(f.sx);
  f.syi = (int32_t)floor(f.sy);
  f.swi = (int32_t)ceil(f.sw + (f.sx - f.sxi));
  f.shi = (int32_t)ceil(f.sh + (f.sy - f.syi));
  if (f.sxi < 0) f.sxi = 0;
  if (f.syi < 0) f.syi = 0;
  if (f.sxi + f.swi > src->w) f.swi = src->w - f.sxi;
  if (f.syi + f.shi > src->h) f.shi = src->h - f.syi;
  if (f.swi <= 0 || f.shi <= 0) return;

  f.shrink_x = f.sw >= f.dw;
  f.shrink_y = f.sh >= f.dh;
  f.offx = f.offy = 0;
  if (f.shrink_x) {
    f.fx = f.dw / f.sw;
    f.offx = 1.0 + (f.sxi - f.sx) * f.fx;
  } else {
    /* 1.3 guards a destination one pixel wide; the shipped code divides by zero there, which
     * only a clipped enlarge can reach, so every mode takes 1.3's guard */
    f.fx = f.dw != 1 ? (f.sw - 1) / (f.dw - 1) : f.sw / f.dw;
  }
  if (f.shrink_y) {
    f.fy = f.dh / f.sh;
    f.offy = 1.0 + (f.syi - f.sy) * f.fy;
  } else {
    f.fy = f.dh != 1 ? (f.sh - 1) / (f.dh - 1) : f.sh / f.dh;
  }

  /* the blit of each filtered row onto a display */
  BlitOp op;
  int kind = d->kind;
  op_init(&op, d, kind, st->draw_mode, image_color(st), src, st->arith);
  uint32_t sum[SAF_BLIT_CHUNK][4];
  uint32_t px[SAF_BLIT_CHUNK];
  for (int32_t t = 1; t <= f.dh; t++) {
    for (int32_t x0 = 1; x0 <= f.dw; x0 += SAF_BLIT_CHUNK) {
      int32_t n = f.dw - x0 + 1;
      if (n > SAF_BLIT_CHUNK) n = SAF_BLIT_CHUNK;
      memset(sum, 0, sizeof(sum[0]) * (size_t)n);
      for (int32_t y = 0; y < f.shi; y++) {
        uint32_t down = filter_down(&f, y, t);
        if (down != 0) filter_across(&f, sum, x0, n, y, down);
      }
      int32_t dx = out.x + x0 - 1, dy = out.y + t - 1;
      if (kind == SAF_BLIT_IMAGE32) {
        uint32_t* q = row32(d, dy) + dx;
        for (int32_t i = 0; i < n; i++) q[i] = filter_store(sum[i], q[i], st->filter);
        continue;
      }
      for (int32_t i = 0; i < n; i++) px[i] = filter_store(sum[i], 0, st->filter);
      if (kind == SAF_BLIT_SCREEN16) span_screen16(&op, row16(d, dy) + dx, px, n);
      else span_screen32(&op, row32(d, dy) + dx, px, n);
    }
  }
}

void saf_blit_stretch(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                      const saf_blit_rect* dst_rect, const saf_blit_rect* src_rect, int mirror) {
  if (!st || !src_ok(src) || !dst_rect) return;
  saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
  if (!src_rect_ok(src, &sr) || sr.w <= 0 || sr.h <= 0 || dst_rect->w <= 0 || dst_rect->h <= 0) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  saf_blit_rect full = moved(dst_rect, st->tx, st->ty);
  if (empty(full)) return;
  saf_blit_rect out = isect(full, clip);
  if (empty(out)) return;
  /* Graphics::DrawImageMirror always takes the fast stretch */
  if (mirror || (st->flags & SAF_BLIT_FAST_STRETCH)) fast_stretch(st, &d, src, sr, full, out, mirror);
  else filtered_stretch(st, &d, src, sr, full, out);
}

/* Graphics::DrawImageBox: corners as they are, then the top and bottom edges, the sides and the
 * middle tiled, each set through a state clipped to its band. */
void saf_blit_nine_slice(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                         const saf_blit_rect* src_rect, const saf_blit_rect* dst_rect) {
  if (!st || !src_ok(src) || !dst_rect) return;
  saf_blit_rect s = src_rect ? *src_rect : src_whole(src);
  if (s.w <= 0 || s.h <= 0) return;
  saf_blit_rect d = *dst_rect;
  int32_t cw = s.w / 3, ch = s.h / 3, cx = s.x, cy = s.y;
  int32_t cmw = s.w - cw * 2, cmh = s.h - ch * 2;
  saf_blit_rect r;

  r = rect(cx, cy, cw, ch);
  saf_blit_blit(st, dst, src, d.x, d.y, &r);
  r = rect(cx + cw + cmw, cy, cw, ch);
  saf_blit_blit(st, dst, src, d.x + d.w - cw, d.y, &r);
  r = rect(cx, cy + ch + cmh, cw, ch);
  saf_blit_blit(st, dst, src, d.x, d.y + d.h - ch, &r);
  r = rect(cx + cw + cmw, cy + ch + cmh, cw, ch);
  saf_blit_blit(st, dst, src, d.x + d.w - cw, d.y + d.h - ch, &r);

  int32_t cols = (d.w - cw * 2 + cmw - 1) / cmw;
  int32_t rows = (d.h - ch * 2 + cmh - 1) / cmh;

  saf_blit_state band = *st;
  saf_blit_rect clip = rect(d.x + cw, d.y, d.w - cw * 2, d.h);
  saf_blit_clip(&band, &clip);
  for (int32_t col = 0; col < cols; col++) {
    r = rect(cx + cw, cy, cmw, ch);
    saf_blit_blit(&band, dst, src, d.x + cw + col * cmw, d.y, &r);
    r = rect(cx + cw, cy + ch + cmh, cmw, ch);
    saf_blit_blit(&band, dst, src, d.x + cw + col * cmw, d.y + d.h - ch, &r);
  }

  band = *st;
  clip = rect(d.x, d.y + ch, d.w, d.h - ch * 2);
  saf_blit_clip(&band, &clip);
  for (int32_t row = 0; row < rows; row++) {
    r = rect(cx, cy + ch, cw, cmh);
    saf_blit_blit(&band, dst, src, d.x, d.y + ch + row * cmh, &r);
    r = rect(cx + cw + cmw, cy + ch, cw, cmh);
    saf_blit_blit(&band, dst, src, d.x + d.w - cw, d.y + ch + row * cmh, &r);
  }

  band = *st;
  clip = rect(d.x + cw, d.y + ch, d.w - cw * 2, d.h - ch * 2);
  saf_blit_clip(&band, &clip);
  for (int32_t col = 0; col < cols; col++) {
    for (int32_t row = 0; row < rows; row++) {
      r = rect(cx + cw, cy + ch, cmw, cmh);
      saf_blit_blit(&band, dst, src, d.x + cw + col * cmw, d.y + ch + row * cmh, &r);
    }
  }
}

/* ---- floating point helpers ---------------------------------------------------------------- */

/* The rest of the file follows 1.3's float and double setup code, operation for operation; the
 * pragma at the top keeps the compiler from fusing its multiplies and adds. */

/* A float or double converted to int the way MSVC's code does it: truncated, with 0x80000000 for
 * anything out of range or NaN, as the x87 gives. */
static int32_t to_int(double v) {
  if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;
  return (int32_t)v;
}

/* 32-bit int arithmetic that wraps, as it does in 1.3's MSVC build. */
static int32_t wadd(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t wsub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t wmul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
static int32_t wdiv(int32_t a, int32_t b) { return b == -1 ? wsub(0, a) : a / b; }
static int32_t asr(int32_t a, int n) { return a < 0 ? (int32_t)~(~(uint32_t)a >> n) : (int32_t)((uint32_t)a >> n); }

/* MSVC 7's cosf and sinf: the double functions on the value as a float, rounded to float. */
static float cos_f(double v) { return (float)cos((double)(float)v); }
static float sin_f(double v) { return (float)sin((double)(float)v); }

/* 1.3's FRect, which holds doubles. */
typedef struct FRect {
  double x, y, w, h;
} FRect;

/* TRect<double>::Intersection. */
static FRect fisect(FRect a, FRect b) {
  double x1 = a.x > b.x ? a.x : b.x;
  double ax2 = a.x + a.w, bx2 = b.x + b.w;
  double x2 = ax2 < bx2 ? ax2 : bx2;
  double y1 = a.y > b.y ? a.y : b.y;
  double ay2 = a.y + a.h, by2 = b.y + b.h;
  double y2 = ay2 < by2 ? ay2 : by2;
  FRect r = {0, 0, 0, 0};
  if (x2 - x1 < 0 || y2 - y1 < 0) return r;
  r.x = x1;
  r.y = y1;
  r.w = x2 - x1;
  r.h = y2 - y1;
  return r;
}

/* ---- rotated blits ------------------------------------------------------------------------- */

/* MemoryImage::BltRotatedClipHelper: the bounding box of the turned source rect, in floats, cut
 * to the clip. Returns 0 when nothing is left. */
static int rot_bounds(float x, float y, int32_t sw, int32_t sh, saf_blit_rect clip, double rot, float cx, float cy,
                      FRect* out) {
  float c = cos_f(rot), s = sin_f(rot);
  float px[4], py[4];
  float min_x = 10000000, max_x = -10000000, min_y = 10000000, max_y = -10000000;
  px[0] = 0, px[1] = (float)sw, px[2] = (float)sw, px[3] = 0;
  py[0] = 0, py[1] = 0, py[2] = (float)sh, py[3] = (float)sh;
  for (int i = 0; i < 4; i++) {
    float ox = px[i] - cx;
    float oy = py[i] - cy;
    px[i] = (cx + ox * c + oy * s) + x;
    py[i] = (cy + oy * c - ox * s) + y;
    if (px[i] < min_x) min_x = px[i];
    if (px[i] > max_x) max_x = px[i];
    if (py[i] < min_y) min_y = py[i];
    if (py[i] > max_y) max_y = py[i];
  }
  FRect fc = {clip.x, clip.y, clip.w, clip.h};
  FRect box = {min_x, min_y, (double)(float)(max_x - min_x), (double)(float)(max_y - min_y)};
  *out = fisect(box, fc);
  return out->w > 0 && out->h > 0;
}

/* One rotated draw, as BltRotatedHelper.inc sets it up for DDI_BltRotated*.inc and
 * MI_BltRotated*.inc. */
typedef struct Rot {
  const saf_blit_source* src;
  int32_t sw, sh;   /* the source rect's size */
  int32_t base;     /* where row 0 of the source rect starts, as an offset into the image */
  int kind, mode, white;
  uint32_t ca, cr, cg, cb; /* the color, as each blitter prepares it */
  uint32_t top;            /* Dst::top */
} Rot;

/* The source pixel at offset i into the image, read as 1.3 reads it: rows the image's width
 * apart. 1.3 never reads past the image here; an offset outside it reads as 0. */
static uint32_t rot_read(const Rot* r, int32_t i) {
  const saf_blit_source* s = r->src;
  if (i < 0 || i >= s->w * s->h) return 0;
  return src_pixel(s, i % s->w, i / s->w);
}

static uint32_t min_u(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* Writes one destination pixel from the four source pixels around (u, v) and their weights. */
static void rot_pixel(const Rot* r, uint8_t* q, uint32_t s1, uint32_t s2, uint32_t s3, uint32_t s4, int32_t a1,
                      int32_t a2, int32_t a3, int32_t a4) {
  uint32_t A1 = (uint32_t)a1, A2 = (uint32_t)a2, A3 = (uint32_t)a3, A4 = (uint32_t)a4;
  if (r->kind == SAF_BLIT_IMAGE32) {
    uint32_t* p = (uint32_t*)(void*)q;
    uint32_t dest = *p;
    if (r->mode == SAF_BLIT_ADDITIVE) {
      /* MI_BltRotated_Additive.inc; colorized, the weights aren't scaled by the color's alpha */
      if (A1 + A2 + A3 + A4 == 0) return;
      uint32_t sr = (s1 & 0xff0000u) * A1 + (s2 & 0xff0000u) * A2 + (s3 & 0xff0000u) * A3 + (s4 & 0xff0000u) * A4;
      uint32_t sg = (s1 & 0x00ff00u) * A1 + (s2 & 0x00ff00u) * A2 + (s3 & 0x00ff00u) * A3 + (s4 & 0x00ff00u) * A4;
      uint32_t sb = (s1 & 0x0000ffu) * A1 + (s2 & 0x0000ffu) * A2 + (s3 & 0x0000ffu) * A3 + (s4 & 0x0000ffu) * A4;
      uint32_t ro, go, bo;
      if (r->white) {
        ro = min_u((sr >> 24) + ((dest & 0xff0000u) >> 16), 255);
        go = min_u((sg >> 16) + ((dest & 0x00ff00u) >> 8), 255);
        bo = min_u((sb >> 8) + (dest & 0x0000ffu), 255);
      } else {
        ro = min_u((((sr >> 24) * r->cr) >> 8) + ((dest & 0xff0000u) >> 16), 255);
        go = min_u(((sg * r->cg) >> 24) + ((dest & 0x00ff00u) >> 8), 255);
        bo = min_u(((sb * r->cb) >> 16) + (dest & 0x0000ffu), 255);
      }
      *p = (dest & 0xff000000u) | ro << 16 | go << 8 | bo;
      return;
    }
    /* MI_BltRotated.inc */
    if (!r->white) {
      A1 = (A1 * r->ca) >> 8;
      A2 = (A2 * r->ca) >> 8;
      A3 = (A3 * r->ca) >> 8;
      A4 = (A4 * r->ca) >> 8;
    }
    uint32_t a = A1 + A2 + A3 + A4;
    if (a == 0) return;
    uint32_t sr = (s1 & 0xff0000u) * A1 + (s2 & 0xff0000u) * A2 + (s3 & 0xff0000u) * A3 + (s4 & 0xff0000u) * A4;
    uint32_t sg = (s1 & 0x00ff00u) * A1 + (s2 & 0x00ff00u) * A2 + (s3 & 0x00ff00u) * A3 + (s4 & 0x00ff00u) * A4;
    uint32_t sb = (s1 & 0x0000ffu) * A1 + (s2 & 0x0000ffu) * A2 + (s3 & 0x0000ffu) * A3 + (s4 & 0x0000ffu) * A4;
    uint32_t rr, gg, bb;
    if (r->white) {
      rr = sr & 0xff000000u;
      gg = sg & 0x00ff0000u;
      bb = sb & 0x0000ff00u;
      if (a > 250) {
        *p = 0xff000000u | rr >> 8 | gg >> 8 | bb >> 8;
        return;
      }
    } else {
      /* the colorized form keeps green and blue 8 bits higher until the blend */
      rr = (r->cr * (sr >> 8)) & 0xff000000u;
      gg = ((sg & 0x00ff0000u) * r->cg) & 0xff000000u;
      bb = ((sb & 0x0000ff00u) * r->cb) & 0x00ff0000u;
      if (a > 250) {
        *p = 0xff000000u | rr >> 8 | gg >> 16 | bb >> 16;
        return;
      }
      gg >>= 8;
      bb >>= 8;
    }
    uint32_t da = dest >> 24;
    uint32_t dr = (((dest & 0xff0000u) * da) >> 8) & 0xff0000u;
    uint32_t dg = (((dest & 0x00ff00u) * da) >> 8) & 0x00ff00u;
    uint32_t db = (((dest & 0x0000ffu) * da) >> 8) & 0x0000ffu;
    uint32_t fa = 256 - (((256 - a) * (256 - da)) >> 8);
    rr = ((rr + (256 - a) * dr) / fa) & 0xff0000u;
    gg = ((gg + (256 - a) * dg) / fa) & 0x00ff00u;
    bb = ((bb + (256 - a) * db) / fa) & 0x0000ffu;
    *p = (fa - 1) << 24 | rr | gg | bb;
    return;
  }

  /* DDI_BltRotated.inc and DDI_BltRotated_Additive.inc on a display surface */
  int is16 = r->kind == SAF_BLIT_SCREEN16;
  uint32_t dest = is16 ? *(uint16_t*)(void*)q : *(uint32_t*)(void*)q;
  uint32_t rm, gm, bm, rmax, gmax, bmax;
  int rs, gs, bs, rrs, grs, brs;
  if (is16) {
    rm = 0xf800u, gm = 0x07e0u, bm = 0x001fu, rs = 11, gs = 5, bs = 0, rmax = 31, gmax = 63, bmax = 31;
    rrs = 32 - 5, grs = 24 - 6, brs = 16 - 5;
  } else {
    rm = 0xff0000u, gm = 0x00ff00u, bm = 0x0000ffu, rs = 16, gs = 8, bs = 0, rmax = 255, gmax = 255, bmax = 255;
    rrs = 32 - 8, grs = 24 - 8, brs = 16 - 8;
  }
  uint32_t out;
  if (r->mode == SAF_BLIT_ADDITIVE) {
    /* always colorized, by the color times its alpha; every pixel is written */
    uint32_t sr = (s1 & 0xff0000u) * A1 + (s2 & 0xff0000u) * A2 + (s3 & 0xff0000u) * A3 + (s4 & 0xff0000u) * A4;
    uint32_t sg = (s1 & 0x00ff00u) * A1 + (s2 & 0x00ff00u) * A2 + (s3 & 0x00ff00u) * A3 + (s4 & 0x00ff00u) * A4;
    uint32_t sb = (s1 & 0x0000ffu) * A1 + (s2 & 0x0000ffu) * A2 + (s3 & 0x0000ffu) * A3 + (s4 & 0x0000ffu) * A4;
    uint32_t ro = min_u(((dest & rm) >> rs) + (((sr >> rrs) * r->cr) >> 8), rmax);
    uint32_t go = min_u(((dest & gm) >> gs) + ((sg * r->cg) >> (grs + 8)), gmax);
    uint32_t bo = min_u(((dest & bm) >> bs) + ((sb * r->cb) >> (brs + 8)), bmax);
    out = ro << rs | go << gs | bo << bs;
  } else if (r->white && !is16) {
    /* WRITE_PIXEL_OPTIMIZED */
    uint32_t oma = 256 - (A1 + A2 + A3 + A4);
    uint32_t src_b = ((s1 & 0xff00ffu) * A1 + (s2 & 0xff00ffu) * A2 + (s3 & 0xff00ffu) * A3 + (s4 & 0xff00ffu) * A4) &
                     0xff00ff00u;
    uint32_t src_b2 =
        ((s1 & 0xff00u) * A1 + (s2 & 0xff00u) * A2 + (s3 & 0xff00u) * A3 + (s4 & 0xff00u) * A4) & 0xff0000u;
    out = ((((dest & 0xff00ffu) * oma + src_b) >> 8) & 0xff00ffu) |
          ((((dest & 0x00ff00u) * oma + src_b2) >> 8) & 0x00ff00u);
  } else if (r->white) {
    /* WRITE_PIXEL_OPTIMIZED_565 */
    uint32_t d = (dest | dest << 16) & 0x07e0f81fu;
    uint32_t oma = (256 - (A1 + A2 + A3 + A4)) >> 3;
    uint32_t src_b = ((s1 & 0xff00ffu) * A1 + (s2 & 0xff00ffu) * A2 + (s3 & 0xff00ffu) * A3 + (s4 & 0xff00ffu) * A4) &
                     0xff00ff00u;
    src_b = ((((s1 & 0xff00u) * A1 + (s2 & 0xff00u) * A2 + (s3 & 0xff00u) * A3 + (s4 & 0xff00u) * A4) & 0xff0000u) |
             src_b) >>
            8;
    uint32_t s = ((src_b & 0xfc00u) << 11) + (src_b >> 8 & 0xf800u) + (src_b >> 3 & 0x1fu);
    d = ((d * oma >> 5) & 0x07e0f81fu) + s;
    out = d | d >> 16;
  } else {
    /* the colorized WRITE_PIXEL, by the channels plus one */
    A1 = (A1 * r->ca) >> 8;
    A2 = (A2 * r->ca) >> 8;
    A3 = (A3 * r->ca) >> 8;
    A4 = (A4 * r->ca) >> 8;
    uint32_t oma = 256 - (A1 + A2 + A3 + A4);
    uint32_t sr = (s1 & 0xff0000u) * A1 + (s2 & 0xff0000u) * A2 + (s3 & 0xff0000u) * A3 + (s4 & 0xff0000u) * A4;
    uint32_t sg = (s1 & 0x00ff00u) * A1 + (s2 & 0x00ff00u) * A2 + (s3 & 0x00ff00u) * A3 + (s4 & 0x00ff00u) * A4;
    uint32_t sb = (s1 & 0x0000ffu) * A1 + (s2 & 0x0000ffu) * A2 + (s3 & 0x0000ffu) * A3 + (s4 & 0x0000ffu) * A4;
    out = ((((dest & bm) * oma) >> 8 & bm) + ((((sb >> 8) * r->cb) >> brs) << bs)) |
          ((((dest & gm) * oma) >> 8 & gm) + ((((sg >> 8) * r->cg) >> grs) << gs)) |
          ((((dest & rm) * oma) >> 8 & rm) + ((((sr >> 8) * r->cr) >> rrs) << rs));
  }
  if (is16) *(uint16_t*)(void*)q = (uint16_t)out;
  else *(uint32_t*)(void*)q = r->top | out;
}

/* BltRotatedHelper.inc: each destination row of the box, cut to the columns whose source point
 * has all four of its pixels inside the source rect, then stepped in 16.16. */
static void rot_draw(const Rot* r, const Dst* d, FRect box, float x, float y, double rot, float cx, float cy) {
  double c = cos(rot), s = sin(rot);
  int32_t cosl = to_int(c * 0x10000), sinl = to_int(s * 0x10000);
  int32_t bx = to_int(box.x), by = to_int(box.y);
  int32_t right0 = to_int(box.w - 1);
  int32_t sw = r->sw, sh = r->sh, iw = r->src->w;
  int bpp = d->kind == SAF_BLIT_SCREEN16 ? 2 : 4;
  for (int32_t row = 0; (double)row < box.h; row++) {
    float base_x = (float)bx + 0 - cx - x;
    float base_y = (float)(by + row) - cy - y;
    int32_t u = to_int((c * base_x - s * base_y + cx) * 0x10000);
    int32_t v = to_int((c * base_y + s * base_x + cy) * 0x10000);
    int32_t left = 0, right = right0;
    int32_t ui = asr(u, 16), vi = asr(v, 16);
    if (cosl <= -1) {
      if (ui < 0) continue;
      int32_t el = wdiv(wsub(wsub(wmul(sw, 0x10000), 0x27fff), u), cosl);
      if (el >= left) left = el;
      int32_t er = wdiv(wsub(0x07fff, u), cosl);
      if (er < right) right = er;
    } else if (cosl >= 1) {
      if (ui >= sw - 1) continue;
      int32_t el = wdiv(wsub(0x10000, u), cosl);
      if (el > left) left = el;
      int32_t er = wdiv(wsub(wsub(wmul(sw, 0x10000), 0x17fff), u), cosl);
      if (er < right) right = er;
    } else if (u < 0 || u >= wmul(sw - 1, 0x10000)) {
      continue;
    }
    if (sinl <= -1) {
      if (vi < 0) continue;
      int32_t el = wdiv(wsub(wsub(wmul(sh, 0x10000), 0x27fff), v), sinl);
      if (el > left) left = el;
      int32_t er = wdiv(wsub(0, v), sinl);
      if (er < right) right = er;
    } else if (sinl >= 1) {
      if (vi >= sh - 1) continue;
      int32_t el = wdiv(wsub(0x10000, v), sinl);
      if (el > left) left = el;
      int32_t er = wdiv(wsub(wsub(wmul(sh, 0x10000), 0x17fff), v), sinl);
      if (er < right) right = er;
    } else if (v < 0 || v >= wmul(sh - 1, 0x10000)) {
      continue;
    }
    if (left > right) continue;
    u = wadd(u, wmul(left, cosl));
    v = wadd(v, wmul(left, sinl));
    uint8_t* q = d->px + (ptrdiff_t)(by + row) * d->pitch + (ptrdiff_t)(bx + left) * bpp;
    for (int32_t col = left; col <= right; col++, q += bpp) {
      int32_t i = wadd(wadd(r->base, wmul(asr(v, 16), iw)), asr(u, 16));
      uint32_t uf = ((uint32_t)u & 0xfffeu) + 1, vf = ((uint32_t)v & 0xfffeu) + 1;
      uint32_t s1 = rot_read(r, i), s2 = rot_read(r, wadd(i, 1));
      uint32_t s3 = rot_read(r, wadd(i, iw)), s4 = rot_read(r, wadd(i, 1 + iw));
      int32_t a1 = (int32_t)(((s1 >> 24) * (((0x10000u - uf) * (0x10000u - vf)) >> 16)) >> 16);
      int32_t a2 = (int32_t)(((s2 >> 24) * ((uf * (0x10000u - vf)) >> 16)) >> 16);
      int32_t a3 = (int32_t)(((s3 >> 24) * (((0x10000u - uf) * vf) >> 16)) >> 16);
      int32_t a4 = (int32_t)(((s4 >> 24) * ((uf * vf) >> 16)) >> 16);
      rot_pixel(r, q, s1, s2, s3, s4, a1, a2, a3, a4);
      u = wadd(u, cosl);
      v = wadd(v, sinl);
    }
  }
}

void saf_blit_blit_rotated(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, float x,
                           float y, double rot, float cx, float cy, const saf_blit_rect* src_rect) {
  if (!st || !src_ok(src)) return;
  saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
  if (!src_rect_ok(src, &sr)) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  /* Graphics::DrawImageRotatedF adds the translation, which 1.3 keeps as floats */
  x += (float)st->tx;
  y += (float)st->ty;
  FRect box;
  if (!rot_bounds(x, y, sr.w, sr.h, clip, rot, cx, cy, &box)) return;
  /* the box is inside the clip, which is inside the destination, so every column and row the
   * helper draws is too */
  uint32_t color = image_color(st);
  Rot r;
  r.src = src;
  r.sw = sr.w;
  r.sh = sr.h;
  r.kind = d.kind;
  r.top = d.top;
  r.mode = st->draw_mode;
  r.white = color == 0xffffffffu;
  r.ca = CA(color);
  if (d.kind == SAF_BLIT_IMAGE32 && st->filter != SAF_BLIT_FILTER_PREMUL) {
    /* MemoryImage::BltRotated finds the rect's first row with the rect's width as the stride
     * where it should use the image's, so a rect not at the top of a wider image is read from
     * further up the image than it should be. Its blitters step rows by the image's width.
     * SAF_BLIT_FILTER_PREMUL, the default, uses the image's width. */
    r.base = sr.x + sr.y * sr.w;
  } else {
    r.base = sr.x + sr.y * src->w;
  }
  if (st->draw_mode == SAF_BLIT_ADDITIVE) {
    r.cr = CR(color) * r.ca / 255;
    r.cg = CG(color) * r.ca / 255;
    r.cb = CB(color) * r.ca / 255;
  } else if (d.kind == SAF_BLIT_IMAGE32 || !r.white) {
    r.cr = CR(color) + 1;
    r.cg = CG(color) + 1;
    r.cb = CB(color) + 1;
  } else {
    r.cr = r.cg = r.cb = 0;
  }
  rot_draw(&r, &d, box, x, y, rot, cx, cy);
}

/* saf_blit_blit_f with SAF_BLIT_FILTER_PREMUL at a position that isn't whole: each destination
 * pixel blends the four source pixels it overlaps, weighted by how much of it each covers, with
 * the color weighted by alpha. Pixels outside the source rect count as transparent, so the edges
 * fade out over one pixel instead of being dropped. ox and oy are the whole parts of the
 * position, translation included; wx and wy are the fractional parts in 256ths. */
static void blit_f_filtered(const saf_blit_state* st, const Dst* d, const saf_blit_source* src, saf_blit_rect sr,
                            saf_blit_rect clip, int32_t ox, int32_t oy, uint32_t wx, uint32_t wy) {
  /* the image covers sr.w + 1 columns and sr.h + 1 rows, less one each way when that fraction is 0 */
  saf_blit_rect out = isect(rect(ox, oy, sr.w + (wx != 0), sr.h + (wy != 0)), clip);
  if (empty(out)) return;
  BlitOp op;
  op_init(&op, d, d->kind, st->draw_mode, image_color(st), src, st->arith);
  /* destination column k (counted from ox) takes source column k - 1 at weight wx and column k
   * at 256 - wx; rows the same */
  const uint32_t wcol[2] = {wx, 256 - wx}, wrow[2] = {wy, 256 - wy};
  for (int32_t y = out.y; y < out.y + out.h; y++) {
    int32_t j = y - oy;
    for (int32_t x = out.x; x < out.x + out.w; x++) {
      int32_t k = x - ox;
      uint64_t sa = 0, sr8 = 0, sg = 0, sb = 0;
      for (int dy = 0; dy < 2; dy++) {
        int32_t sy = j - 1 + dy;
        if (sy < 0 || sy >= sr.h || wrow[dy] == 0) continue;
        for (int dx = 0; dx < 2; dx++) {
          int32_t sx = k - 1 + dx;
          if (sx < 0 || sx >= sr.w || wcol[dx] == 0) continue;
          uint32_t p = src_pixel(src, sr.x + sx, sr.y + sy);
          uint64_t w = (uint64_t)wcol[dx] * wrow[dy] * (p >> 24);
          sa += w;
          sr8 += w * ((p >> 16) & 0xff);
          sg += w * ((p >> 8) & 0xff);
          sb += w * (p & 0xff);
        }
      }
      uint32_t a = (uint32_t)((sa + 32768) >> 16);
      if (a == 0) continue;
      uint32_t px = a << 24 | (uint32_t)((sr8 + sa / 2) / sa) << 16 | (uint32_t)((sg + sa / 2) / sa) << 8 |
                    (uint32_t)((sb + sa / 2) / sa);
      if (d->kind == SAF_BLIT_SCREEN16) span_screen16(&op, row16(d, y) + x, &px, 1);
      else if (d->kind == SAF_BLIT_SCREEN32) span_screen32(&op, row32(d, y) + x, &px, 1);
      else span_image32(&op, row32(d, y) + x, &px, 1);
    }
  }
}

void saf_blit_blit_f(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, float x, float y,
                     const saf_blit_rect* src_rect) {
  if (st && st->filter == SAF_BLIT_FILTER_PREMUL) {
    if (!src_ok(src)) return;
    saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
    if (!src_rect_ok(src, &sr) || sr.w <= 0 || sr.h <= 0) return;
    /* anything this far out is off every destination, and a NaN fails the test too */
    if (!(fabsf(x) < 1e7f && fabsf(y) < 1e7f)) return;
    double fx = floor((double)x), fy = floor((double)y);
    uint32_t wx = (uint32_t)to_int(((double)x - fx) * 256 + 0.5), wy = (uint32_t)to_int(((double)y - fy) * 256 + 0.5);
    int32_t ox = (int32_t)fx, oy = (int32_t)fy;
    /* a fraction that rounds up to a whole pixel moves the image one pixel on */
    if (wx == 256) wx = 0, ox++;
    if (wy == 256) wy = 0, oy++;
    if (wx == 0 && wy == 0) {
      saf_blit_blit(st, dst, src, ox, oy, &sr);
      return;
    }
    Dst d;
    saf_blit_rect clip = dst_begin(st, dst, &d);
    if (empty(clip)) return;
    int ok = 1;
    int32_t px = add_ok(ox, st->tx, &ok), py = add_ok(oy, st->ty, &ok);
    if (ok) blit_f_filtered(st, &d, src, sr, clip, px, py, wx, wy);
    return;
  }
  /* DDImage::BltF and MemoryImage::BltF are BltRotated at angle 0 about (0, 0) */
  saf_blit_blit_rotated(st, dst, src, x, y, 0.0, 0.0f, 0.0f, src_rect);
}

/* ---- matrix and triangle blits ------------------------------------------------------------- */

/* 1.3 draws these with SWTri.cpp, its software triangle renderer. Its entry points never look at
 * the draw mode, so additive draws come out the same as normal ones. */

/* SWHelper::XYZStruct: a vertex before clipping. 1.3's mDiffuse is a 32-bit long. */
typedef struct Xyz {
  float x, y, u, v;
  int32_t diffuse;
} Xyz;

/* SWHelper::SWVertex: a vertex in 16.16, color channels too. */
typedef struct SwVertex {
  int32_t x, y, a, r, g, b, u, v;
} SwVertex;

/* lClip, rClip, tClip and bClip: the point where the segment from off to on crosses x = edge
 * (y = edge when vertical), with every field interpolated by how far along that point is. */
static void tri_cut(Xyz* dst, const Xyz* on, const Xyz* off, float edge, int vertical) {
  float delta = vertical ? (edge - off->y) / (on->y - off->y) : (edge - off->x) / (on->x - off->x);
  dst->x = off->x + (on->x - off->x) * delta;
  dst->y = off->y + (on->y - off->y) * delta;
  dst->u = off->u + (on->u - off->u) * delta;
  dst->v = off->v + (on->v - off->v) * delta;
  uint32_t c = 0;
  for (int sh = 24; sh >= 0; sh -= 8) {
    int32_t o = (int32_t)(((uint32_t)off->diffuse >> sh) & 0xff), n = (int32_t)(((uint32_t)on->diffuse >> sh) & 0xff);
    c |= (uint32_t)to_int((float)o + (float)(n - o) * delta) << sh;
  }
  dst->diffuse = (int32_t)c;
}

/* The pool 1.3's clipper takes cut points from; it holds 64 and starts over for each triangle. */
typedef struct TriPool {
  Xyz v[64];
  uint32_t used;
} TriPool;

/* leClip, reClip, teClip and beClip: the polygon src (a list ending in NULL) cut against one
 * edge into dst. side: 0 left, 1 right, 2 top, 3 bottom. Returns the number of points. */
static uint32_t tri_clip_edge(TriPool* pool, Xyz** src, Xyz** dst, float edge, int side) {
  Xyz** start = dst;
  for (Xyz** p = src; *p; ++p) {
    Xyz* cur = *p;
    Xyz* nex = p[1] ? p[1] : *src;
    float cv = side < 2 ? cur->x : cur->y, nv = side < 2 ? nex->x : nex->y;
    int out_c = (side & 1) ? cv > edge : cv < edge;
    int out_n = (side & 1) ? nv > edge : nv < edge;
    int vertical = side >= 2;
    if (!out_c && !out_n) {
      *dst++ = cur;
    } else if (out_c && !out_n) {
      if (pool->used >= 64) break;
      Xyz* t = &pool->v[pool->used++];
      tri_cut(t, nex, cur, edge, vertical);
      *dst++ = t;
    } else if (!out_c && out_n) {
      *dst++ = cur;
      if (pool->used >= 64) break;
      Xyz* t = &pool->v[pool->used++];
      tri_cut(t, cur, nex, edge, vertical);
      *dst++ = t;
    }
  }
  *dst = NULL;
  return (uint32_t)(dst - start);
}

/* clipShape: the triangle a, b, c cut to the clip rect's edges, left, right, top, bottom. */
static uint32_t tri_clip(TriPool* pool, Xyz* a, Xyz* b, Xyz* c, Xyz** out, float l, float r, float t, float bt) {
  Xyz* buf[64];
  Xyz* ptr[4];
  pool->used = 0;
  ptr[0] = a, ptr[1] = b, ptr[2] = c, ptr[3] = NULL;
  if (tri_clip_edge(pool, ptr, buf, l, 0) < 3) return 0;
  if (tri_clip_edge(pool, buf, out, r, 1) < 3) return 0;
  if (tri_clip_edge(pool, out, buf, t, 2) < 3) return 0;
  return tri_clip_edge(pool, buf, out, bt, 3);
}

/* What one call into the renderer needs: the variant flags SWDrawTriangle picks a function by,
 * the texture, the color and the destination. */
typedef struct Tri {
  const saf_blit_source* tex;
  uint32_t tex_pitch, tex_end; /* the texture's width, and width times height */
  int talpha, mod, glob, blend;
  uint32_t ga, gr, gg, gb; /* SWDiffuse: the color's channels */
  int is16;
  const Dst* d;
  int32_t dw, dh;
} Tri;

/* 64-bit arithmetic that wraps, as MSVC's __int64 does. */
static int64_t wmul64(int64_t a, int64_t b) { return (int64_t)((uint64_t)a * (uint64_t)b); }
static int64_t asr64(int64_t a, int n) { return a < 0 ? (int64_t)~(~(uint64_t)a >> n) : (int64_t)((uint64_t)a >> n); }
static int32_t lo32(int64_t a) { return (int32_t)(uint32_t)(uint64_t)a; }

/* SWTri.cpp's FixedFloor, which takes 0 down to -1. */
static int32_t fixed_floor(int32_t x) {
  if (x > 0) return (int32_t)((uint32_t)x & 0xffff0000u);
  return (int32_t)(((uint32_t)x & 0xffff0000u) - 0x10000u);
}

static uint32_t tex_at(const Tri* t, uint32_t pos) {
  if (pos >= t->tex_end) return 0;
  return src_pixel(t->tex, (int32_t)(pos % t->tex_pitch), (int32_t)(pos / t->tex_pitch));
}

/* SWTri_GetTexel.cpp, SWTri_TexelARGB.cpp and SWTri_Pixel888.cpp or SWTri_Pixel565.cpp: one
 * textured pixel at column x, row y of the destination. */
static void tri_pixel(const Tri* t, int32_t x, int32_t y, uint32_t u, uint32_t v, uint32_t a, uint32_t r, uint32_t g,
                      uint32_t b) {
  uint32_t tex;
  if (!t->blend) {
    tex = tex_at(t, (v >> 16) * t->tex_pitch + (u >> 16));
  } else {
    int32_t umid = (int32_t)(u - 0x8000u), vmid = (int32_t)(v - 0x8000u);
    int32_t uf0 = fixed_floor(umid), vf0 = fixed_floor(vmid);
    uint32_t pos = (uint32_t)wadd(wmul(asr(vf0, 16), (int32_t)t->tex_pitch), asr(uf0, 16));
    uint32_t t00 = tex_at(t, pos), t10 = tex_at(t, pos + 1);
    uint32_t t01 = tex_at(t, pos + t->tex_pitch), t11 = tex_at(t, pos + t->tex_pitch + 1);
    uint32_t uf = ((uint32_t)wsub(umid, uf0) & 0xfffeu) + 1, vf = ((uint32_t)wsub(vmid, vf0) & 0xfffeu) + 1;
    uint32_t a00 = ((t00 >> 24) * (((0x10000u - uf) * (0x10000u - vf)) >> 16)) >> 16;
    uint32_t a10 = ((t10 >> 24) * ((uf * (0x10000u - vf)) >> 16)) >> 16;
    uint32_t a01 = ((t01 >> 24) * (((0x10000u - uf) * vf) >> 16)) >> 16;
    uint32_t a11 = ((t11 >> 24) * ((uf * vf) >> 16)) >> 16;
    uint32_t tr = (((t00 & 0xff0000u) * a00 + (t10 & 0xff0000u) * a10 + (t01 & 0xff0000u) * a01 +
                    (t11 & 0xff0000u) * a11) >> 8) & 0xff0000u;
    uint32_t tg = (((t00 & 0x00ff00u) * a00 + (t10 & 0x00ff00u) * a10 + (t01 & 0x00ff00u) * a01 +
                    (t11 & 0x00ff00u) * a11) >> 8) & 0x00ff00u;
    uint32_t tb = (((t00 & 0x0000ffu) * a00 + (t10 & 0x0000ffu) * a10 + (t01 & 0x0000ffu) * a01 +
                    (t11 & 0x0000ffu) * a11) >> 8) & 0x0000ffu;
    tex = ((a00 + a10 + a01 + a11) << 24) | tr | tg | tb;
  }
  uint32_t alpha = t->talpha ? tex >> 24 : 0xffu;
  if (alpha <= 0x08) return;

  /* SWTri_TexelARGB.cpp */
  int32_t premult = 0;
  if (t->mod && t->glob) {
    premult = (int32_t)((t->ga * a) >> 24);
    alpha = (alpha * (uint32_t)premult) >> 8;
    tex = ((((tex & 0xff0000u) * ((t->gr * r) >> 24)) >> 8) & 0xff0000u) |
          ((((tex & 0x00ff00u) * ((t->gg * g) >> 24)) >> 8) & 0x00ff00u) |
          ((((tex & 0x0000ffu) * ((t->gb * b) >> 24)) >> 8) & 0x0000ffu);
  } else if (t->glob) {
    premult = (int32_t)t->ga;
    alpha = (alpha * (uint32_t)premult) >> 8;
    tex = ((((tex & 0xff0000u) * t->gr) >> 8) & 0xff0000u) | ((((tex & 0x00ff00u) * t->gg) >> 8) & 0x00ff00u) |
          ((((tex & 0x0000ffu) * t->gb) >> 8) & 0x0000ffu);
  } else if (t->mod) {
    premult = (int32_t)(a >> 16);
    alpha = (alpha * (uint32_t)premult) >> 8;
    tex = ((((tex & 0xff0000u) * (r >> 16)) >> 8) & 0xff0000u) | ((((tex & 0x00ff00u) * (g >> 16)) >> 8) & 0x00ff00u) |
          ((((tex & 0x0000ffu) * (b >> 16)) >> 8) & 0x0000ffu);
  }
  /* the filtered texel is already weighted by its alpha; the color's alpha is applied here */
  if (t->blend && (t->mod || t->glob)) {
    uint32_t pm = (uint32_t)premult;
    tex = ((((tex & 0xff0000u) * pm) >> 8) & 0xff0000u) | ((((tex & 0x00ff00u) * pm) >> 8) & 0x00ff00u) |
          ((((tex & 0x0000ffu) * pm) >> 8) & 0x0000ffu);
  }

  /* 1.3 never writes outside the clip rect here; the check only keeps saf_blit in bounds */
  if (x < 0 || y < 0 || x >= t->dw || y >= t->dh) return;
  int translucent = (t->glob || t->talpha || t->mod) && alpha < 0xf0;
  if (t->is16) {
    uint16_t* p = row16(t->d, y) + x;
    if (!translucent) {
      *p = (uint16_t)(((tex >> 8) & 0xf800u) | ((tex >> 5) & 0x07e0u) | ((tex >> 3) & 0x001fu));
      return;
    }
    uint32_t trb, tg;
    if (!t->blend) {
      trb = (((tex & 0xff00ffu) * alpha) >> 8) & 0xff00ffu;
      tg = (((tex & 0x00ff00u) * alpha) >> 8) & 0x00ff00u;
    } else {
      trb = tex & 0xff00ffu;
      tg = tex & 0x00ff00u;
    }
    trb = ((trb >> 8) & 0xf800u) | ((trb >> 3) & 0x001fu);
    tg = (tg >> 5) & 0x07e0u;
    uint32_t dp = *p;
    uint32_t oma = (0xffu - alpha) >> 3;
    uint32_t prb = (((dp & 0xf81fu) * oma) >> 5) & 0xf81fu;
    uint32_t pg = (((dp & 0x07e0u) * oma) >> 5) & 0x07e0u;
    *p = (uint16_t)((trb | tg) + (prb | pg));
    return;
  }
  uint32_t* p = row32(t->d, y) + x;
  if (!translucent) {
    *p = 0xff000000u | tex;
    return;
  }
  uint32_t trb, tg;
  if (!t->blend) {
    trb = (((tex & 0xff00ffu) * alpha) >> 8) & 0xff00ffu;
    tg = (((tex & 0x00ff00u) * alpha) >> 8) & 0x00ff00u;
  } else {
    trb = tex & 0xff00ffu;
    tg = tex & 0x00ff00u;
  }
  uint32_t dp = *p;
  uint32_t oma = 0xffu - alpha;
  uint32_t prb = (((dp & 0xff00ffu) * oma) >> 8) & 0xff00ffu;
  uint32_t pg = (((dp & 0x00ff00u) * oma) >> 8) & 0x00ff00u;
  *p = 0xff000000u | ((trb | tg) + (prb | pg));
}

/* The edge state SWTri_Loop.cpp steps from one scanline to the next. */
typedef struct TriEdges {
  int32_t lx, sx, ldx, sdx;
  int32_t la, lr, lg, lb, lu, lv;
  int32_t lda, ldr, ldg, ldb, ldu, ldv;
  int32_t da, dr, dg, db, du, dv;
} TriEdges;

/* SWTri_Loop.cpp: one scanline from x0 to x1 (16.16, already rounded up), then a step down. */
static void tri_span(const Tri* t, TriEdges* e, int32_t row, int32_t x0, int32_t x1) {
  int64_t sub = (int64_t)wsub(x0, e->lx);
  uint32_t a = 0, r = 0, g = 0, b = 0;
  if (t->mod) {
    a = (uint32_t)wadd(e->la, lo32(asr64(wmul64(e->da, sub), 16)));
    r = (uint32_t)wadd(e->lr, lo32(asr64(wmul64(e->dr, sub), 16)));
    g = (uint32_t)wadd(e->lg, lo32(asr64(wmul64(e->dg, sub), 16)));
    b = (uint32_t)wadd(e->lb, lo32(asr64(wmul64(e->db, sub), 16)));
  }
  uint32_t u = (uint32_t)wadd(e->lu, lo32(asr64(wmul64(e->du, sub), 16)));
  uint32_t v = (uint32_t)wadd(e->lv, lo32(asr64(wmul64(e->dv, sub), 16)));
  int32_t col = asr(x0, 16);
  for (int32_t w = asr(wsub(x1, x0), 16); w > 0; w--, col++) {
    tri_pixel(t, col, row, u, v, a, r, g, b);
    if (t->mod) {
      a += (uint32_t)e->da;
      r += (uint32_t)e->dr;
      g += (uint32_t)e->dg;
      b += (uint32_t)e->db;
    }
    u += (uint32_t)e->du;
    v += (uint32_t)e->dv;
  }
  e->lx = wadd(e->lx, e->ldx);
  e->sx = wadd(e->sx, e->sdx);
  if (t->mod) {
    e->la = wadd(e->la, e->lda);
    e->lr = wadd(e->lr, e->ldr);
    e->lg = wadd(e->lg, e->ldg);
    e->lb = wadd(e->lb, e->ldb);
  }
  e->lu = wadd(e->lu, e->ldu);
  e->lv = wadd(e->lv, e->ldv);
}

/* SWTri's (d * oneOver) >> 32, oneOver being 2^48 over a height or width in 16.16: how much d
 * changes per pixel along it. */
static int32_t tri_slope(int32_t d, int64_t one_over) { return lo32(asr64(wmul64(d, one_over), 32)); }
/* SWTri's (d * n) >> 16: a per-pixel step d over a 16.16 distance n. */
static int32_t tri_part(int32_t d, int64_t n) { return lo32(asr64(wmul64(d, n), 16)); }

/* A scanline step: how far c1 is from where the long edge has c0 at v1's height, over the
 * width there. 1.3 keeps the difference in 64 bits. */
static int32_t tri_across(int32_t c1, int32_t c0, int64_t top_h, int32_t ld, int64_t one_over_w) {
  int64_t diff = (int64_t)c1 - ((int64_t)c0 + asr64(wmul64(top_h, ld), 16));
  return lo32(asr64(wmul64(diff, one_over_w), 32));
}

/* The half of a triangle between rows y and y + n: the long edge on one side, the short edge on
 * the other, whichever is to the left of the other going first. */
static void tri_half(const Tri* t, TriEdges* e, int32_t* row, int32_t n, int long_left, int short_left) {
  if (long_left) {
    while (n-- > 0) {
      int32_t x0 = (int32_t)((uint32_t)wadd(e->lx, 0xffff) & 0xffff0000u);
      int32_t x1 = (int32_t)((uint32_t)wadd(e->sx, 0xffff) & 0xffff0000u);
      tri_span(t, e, (*row)++, x0, x1);
    }
  } else if (short_left) {
    while (n-- > 0) {
      int32_t x0 = (int32_t)((uint32_t)wadd(e->sx, 0xffff) & 0xffff0000u);
      int32_t x1 = (int32_t)((uint32_t)wadd(e->lx, 0xffff) & 0xffff0000u);
      tri_span(t, e, (*row)++, x0, x1);
    }
  }
}

/* SWTri_DrawTriangle.cpp, textured: one triangle of pv[0..2], in 16.16. */
static void tri_draw(const Tri* t, SwVertex* pv) {
  const int64_t big_one = (int64_t)1 << 48;
  SwVertex *v0 = pv, *v1 = pv + 1, *v2 = pv + 2, *tmp;
  if (v0->y > v1->y) tmp = v0, v0 = v1, v1 = tmp;
  if (v1->y > v2->y) tmp = v1, v1 = v2, v2 = tmp;
  if (v0->y > v1->y) tmp = v0, v0 = v1, v1 = tmp;

  if (t->mod && t->glob) {
    /* in place, so a fan's shared vertices are scaled again for each triangle, as in 1.3 */
    SwVertex* vs[3];
    vs[0] = v0, vs[1] = v1, vs[2] = v2;
    for (int i = 0; i < 3; i++) {
      vs[i]->a = (int32_t)(((uint32_t)vs[i]->a * t->ga) >> 8);
      vs[i]->r = (int32_t)(((uint32_t)vs[i]->r * t->gr) >> 8);
      vs[i]->g = (int32_t)(((uint32_t)vs[i]->g * t->gg) >> 8);
      vs[i]->b = (int32_t)(((uint32_t)vs[i]->b * t->gb) >> 8);
    }
  }

  int32_t y0 = asr(wadd(v0->y, 0xffff), 16);
  int32_t y2 = asr(wadd(v2->y, 0xffff), 16);
  if (y0 == y2) return;
  int32_t y1 = asr(wadd(v1->y, 0xffff), 16);

  TriEdges e;
  memset(&e, 0, sizeof(e));
  /* the divisors below are never 0 for a triangle that got this far; the checks only keep a
   * wrapped coordinate from dividing by 0 */
  if (wsub(v2->y, v0->y) == 0) return;
  int64_t one_over_h = big_one / (int64_t)wsub(v2->y, v0->y);
  e.ldx = tri_slope(wsub(v2->x, v0->x), one_over_h);
  if (t->mod) {
    e.lda = tri_slope(wsub(v2->a, v0->a), one_over_h);
    e.ldr = tri_slope(wsub(v2->r, v0->r), one_over_h);
    e.ldg = tri_slope(wsub(v2->g, v0->g), one_over_h);
    e.ldb = tri_slope(wsub(v2->b, v0->b), one_over_h);
  }
  e.ldu = tri_slope(wsub(v2->u, v0->u), one_over_h);
  e.ldv = tri_slope(wsub(v2->v, v0->v), one_over_h);

  int64_t top_h = (int64_t)wsub(v1->y, v0->y);
  int32_t mid = wadd(v0->x, lo32(asr64(wmul64(top_h, e.ldx), 16)));
  if (v1->x == mid) return;

  int64_t sub = (int64_t)wsub(wmul(y0, 0x10000), v0->y);
  e.lx = wadd(v0->x, tri_part(e.ldx, sub));
  if (t->mod) {
    e.la = wadd(v0->a, tri_part(e.lda, sub));
    e.lr = wadd(v0->r, tri_part(e.ldr, sub));
    e.lg = wadd(v0->g, tri_part(e.ldg, sub));
    e.lb = wadd(v0->b, tri_part(e.ldb, sub));
  }
  e.lu = wadd(v0->u, tri_part(e.ldu, sub));
  e.lv = wadd(v0->v, tri_part(e.ldv, sub));

  int64_t one_over_w = big_one / (int64_t)wsub(v1->x, mid);
  if (t->mod) {
    e.da = tri_across(v1->a, v0->a, top_h, e.lda, one_over_w);
    e.dr = tri_across(v1->r, v0->r, top_h, e.ldr, one_over_w);
    e.dg = tri_across(v1->g, v0->g, top_h, e.ldg, one_over_w);
    e.db = tri_across(v1->b, v0->b, top_h, e.ldb, one_over_w);
  }
  e.du = tri_across(v1->u, v0->u, top_h, e.ldu, one_over_w);
  e.dv = tri_across(v1->v, v0->v, top_h, e.ldv, one_over_w);

  int32_t row = y0;
  int32_t n = y1 - y0;
  if (n) {
    if (top_h == 0) return;
    int64_t one_over_top = big_one / top_h;
    e.sdx = tri_slope(wsub(v1->x, v0->x), one_over_top);
    e.sx = wadd(v0->x, tri_part(e.sdx, sub));
    tri_half(t, &e, &row, n, mid < v1->x, mid > v1->x);
  }

  n = y2 - y1;
  if (!n || wsub(v2->y, v1->y) == 0) return;
  int64_t one_over_bottom = big_one / (int64_t)wsub(v2->y, v1->y);
  e.sdx = tri_slope(wsub(v2->x, v1->x), one_over_bottom);
  sub = (int64_t)wsub(wmul(y1, 0x10000), v1->y);
  e.sx = wadd(v1->x, tri_part(e.sdx, sub));
  tri_half(t, &e, &row, n, mid < v1->x, mid > v1->x);
}

/* SWHelper::SWDrawShape: n vertices as a triangle strip, each triangle clipped to the clip rect
 * less its last column and row, and the clipped polygon drawn as a fan. */
static void tri_shape(const Tri* t, Xyz* verts, int n, saf_blit_rect clip, int vertex_color) {
  float cl = (float)clip.x, ct = (float)clip.y;
  float cr = (float)(clip.x + clip.w - 1), cb = (float)(clip.y + clip.h - 1);
  TriPool pool;
  int odd = 0;
  for (int k = 0; k + 3 <= n; k++, odd = !odd) {
    Xyz* clipped[64];
    uint32_t count = odd ? tri_clip(&pool, &verts[k], &verts[k + 2], &verts[k + 1], clipped, cl, cr, ct, cb)
                         : tri_clip(&pool, &verts[k], &verts[k + 1], &verts[k + 2], clipped, cl, cr, ct, cb);
    /* 1.3 would draw from vertices it never set if the clip left one or two points */
    if (count < 3) continue;
    SwVertex pv[64];
    memset(pv, 0, sizeof(pv));
    for (uint32_t i = 0; i < count; i++) {
      pv[i].x = to_int(clipped[i]->x * 65536.0f);
      pv[i].y = to_int(clipped[i]->y * 65536.0f);
      pv[i].u = to_int(clipped[i]->u * (float)t->tex->w * 65536.0f);
      pv[i].v = to_int(clipped[i]->v * (float)t->tex->h * 65536.0f);
      if (vertex_color) {
        uint32_t c = (uint32_t)clipped[i]->diffuse;
        pv[i].a = (int32_t)((c >> 8) & 0xff0000u);
        pv[i].r = (int32_t)(c & 0xff0000u);
        pv[i].g = (int32_t)((c << 8) & 0xff0000u);
        pv[i].b = (int32_t)((c << 16) & 0xff0000u);
      }
    }
    tri_draw(t, pv);
    for (uint32_t extra = 2; extra + 1 < count; extra++) {
      pv[1] = pv[extra];
      pv[2] = pv[extra + 1];
      tri_draw(t, pv);
    }
  }
}

/* Sets up t for a draw from src onto d; returns the clip, empty when there's nothing to do. */
static saf_blit_rect tri_begin(Tri* t, Dst* d, const saf_blit_state* st, const saf_blit_dest* dst,
                               const saf_blit_source* src, int vertex_color) {
  saf_blit_rect none = {0, 0, 0, 0};
  if (!st || !src_ok(src)) return none;
  saf_blit_rect clip = dst_begin(st, dst, d);
  if (empty(clip)) return none;
  uint32_t color = image_color(st);
  t->tex = src;
  t->tex_pitch = (uint32_t)src->w;
  t->tex_end = (uint32_t)src->w * (uint32_t)src->h;
  t->blend = (st->flags & SAF_BLIT_LINEAR_BLEND) != 0;
  t->talpha = (src->flags & (SAF_BLIT_SRC_HAS_ALPHA | SAF_BLIT_SRC_HAS_TRANS)) != 0 || t->blend;
  t->mod = vertex_color;
  t->glob = color != 0xffffffffu;
  t->ga = CA(color), t->gr = CR(color), t->gg = CG(color), t->gb = CB(color);
  /* DDImage::BltMatrix and BltTrianglesTex lock the surface even for an image with alpha, so
   * that is drawn as a 32-bit display (SWTri's 0x888) */
  t->is16 = d->kind == SAF_BLIT_SCREEN16;
  t->d = d;
  t->dw = dst->w;
  t->dh = dst->h;
  return clip;
}

void saf_blit_blit_matrix(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                          const saf_blit_matrix* m, float x, float y, const saf_blit_rect* src_rect) {
  if (!st || !m || !src_ok(src)) return;
  saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
  if (!src_rect_ok(src, &sr)) return;
  Tri t;
  Dst d;
  saf_blit_rect clip = tri_begin(&t, &d, st, dst, src, 0);
  if (empty(clip)) return;
  /* Graphics::DrawImageMatrix adds the translation; MemoryImage::BltMatrixHelper does the rest */
  x = x + (float)st->tx;
  y = y + (float)st->ty;
  float w2 = (float)sr.w / 2.0f, h2 = (float)sr.h / 2.0f;
  float u0 = (float)sr.x / (float)src->w, u1 = (float)(sr.x + sr.w) / (float)src->w;
  float v0 = (float)sr.y / (float)src->h, v1 = (float)(sr.y + sr.h) / (float)src->h;
  Xyz verts[4];
  verts[0].x = -w2, verts[0].y = -h2, verts[0].u = u0, verts[0].v = v0;
  verts[1].x = w2, verts[1].y = -h2, verts[1].u = u1, verts[1].v = v0;
  verts[2].x = -w2, verts[2].y = h2, verts[2].u = u0, verts[2].v = v1;
  verts[3].x = w2, verts[3].y = h2, verts[3].u = u1, verts[3].v = v1;
  for (int i = 0; i < 4; i++) {
    /* SexyMatrix3 times SexyVector3(x, y, 1) */
    float vx = m->m[0][0] * verts[i].x + m->m[0][1] * verts[i].y + m->m[0][2] * 1.0f;
    float vy = m->m[1][0] * verts[i].x + m->m[1][1] * verts[i].y + m->m[1][2] * 1.0f;
    verts[i].x = vx + x - 0.5f;
    verts[i].y = vy + y - 0.5f;
    verts[i].diffuse = -1;
  }
  tri_shape(&t, verts, 4, clip, 0);
}

void saf_blit_triangles(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                        const saf_blit_tri_vertex (*tris)[3], uint32_t n) {
  if (!st || !src_ok(src) || !tris) return;
  for (uint32_t i = 0; i < n; i++) {
    /* MemoryImage::BltTrianglesTexHelper: each triangle on its own, with vertex colors when any
     * of its three has one */
    Xyz verts[3];
    int vertex_color = 0;
    for (int j = 0; j < 3; j++) {
      verts[j].x = tris[i][j].x + (float)st->tx;
      verts[j].y = tris[i][j].y + (float)st->ty;
      verts[j].u = tris[i][j].u;
      verts[j].v = tris[i][j].v;
      verts[j].diffuse = (int32_t)tris[i][j].color;
      if (tris[i][j].color != 0) vertex_color = 1;
    }
    Tri t;
    Dst d;
    saf_blit_rect clip = tri_begin(&t, &d, st, dst, src, vertex_color);
    if (empty(clip)) return;
    tri_shape(&t, verts, 3, clip, vertex_color);
  }
}
