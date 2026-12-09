/* saf_blit: SexyAppFramework 1.3's software 2D drawing on plain memory. See saf_blit.h.
 *
 * This file is under the repo's zlib license (LICENSE). Its arithmetic follows PopCap's
 * SexyAppFramework 1.3, which is distributed under PopCap's own framework license; anyone
 * redistributing this file can check it against that license's terms for themselves.
 *
 * Extracted from the Sandbox core's src/graphics.c at commit 5056e67, with the source readers
 * and the cel rect from its src/image.c at the same commit. The arithmetic is unchanged; what
 * changed is the plumbing: plain destination and source structs in place of the Sandbox's
 * images, locks and graphics context.
 *
 * The pixel arithmetic is 1.3's software path, worked to give the same numbers (Graphics.cpp
 * for clipping, DDImage.cpp and its DDI_*.inc files for a display surface, MemoryImage.cpp and
 * MI_*.inc for an image with alpha). Expressions are packed the way 1.3 packs them (two
 * channels in one 32-bit word in places) because the carries between channels are part of the
 * result. Everything is 32-bit unsigned arithmetic, as 1.3's ulong is.
 *
 * Where this differs from 1.3 on purpose is listed in DIFFERENCES.md. */
#include "saf_blit.h"

#include <stddef.h>
#include <string.h>

/* The most source pixels converted in one go when a row has to be copied (mirrored, or read
 * without alpha). Wider rows are done in pieces. */
#ifndef SAF_BLIT_CHUNK
#define SAF_BLIT_CHUNK 256
#endif

/* ---- rects -------------------------------------------------------------------------------- */

/* SAF's Rect::Intersection: an empty result is (0, 0, 0, 0). */
static saf_blit_rect isect(saf_blit_rect a, saf_blit_rect b) {
  int32_t x1 = a.x > b.x ? a.x : b.x;
  int32_t y1 = a.y > b.y ? a.y : b.y;
  int32_t ax2 = a.x + a.w, bx2 = b.x + b.w, ay2 = a.y + a.h, by2 = b.y + b.h;
  int32_t x2 = ax2 < bx2 ? ax2 : bx2;
  int32_t y2 = ay2 < by2 ? ay2 : by2;
  saf_blit_rect r = {0, 0, 0, 0};
  if (x2 - x1 < 0 || y2 - y1 < 0) return r;
  r.x = x1;
  r.y = y1;
  r.w = x2 - x1;
  r.h = y2 - y1;
  return r;
}

static saf_blit_rect rect(int32_t x, int32_t y, int32_t w, int32_t h) {
  saf_blit_rect r;
  r.x = x;
  r.y = y;
  r.w = w;
  r.h = h;
  return r;
}

static saf_blit_rect dest_whole(const saf_blit_dest* d) { return d ? rect(0, 0, d->w, d->h) : rect(0, 0, 0, 0); }

/* ---- state -------------------------------------------------------------------------------- */

void saf_blit_state_init(saf_blit_state* st, const saf_blit_dest* dest) {
  if (!st) return;
  memset(st, 0, sizeof(*st));
  st->clip = dest_whole(dest);
  st->color = 0xffffffffu;
  st->draw_mode = SAF_BLIT_NORMAL;
}

void saf_blit_translate(saf_blit_state* st, int32_t dx, int32_t dy) {
  if (!st) return;
  st->tx += dx;
  st->ty += dy;
}

void saf_blit_clip(saf_blit_state* st, const saf_blit_rect* r) {
  if (!st || !r) return;
  st->clip = isect(st->clip, rect(r->x + st->tx, r->y + st->ty, r->w, r->h));
}

void saf_blit_set_clip(saf_blit_state* st, const saf_blit_dest* dest, const saf_blit_rect* r) {
  if (!st || !r) return;
  st->clip = isect(dest_whole(dest), rect(r->x + st->tx, r->y + st->ty, r->w, r->h));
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
  int kind;
} Dst;

/* Fills d and returns the clip bounded by the destination, or an empty rect when there's
 * nothing to draw into. */
static saf_blit_rect dst_begin(const saf_blit_state* st, const saf_blit_dest* dest, Dst* d) {
  saf_blit_rect none = {0, 0, 0, 0};
  if (!st || !dest || !dest->pixels || dest->w <= 0 || dest->h <= 0) return none;
  if (dest->kind != SAF_BLIT_SCREEN32 && dest->kind != SAF_BLIT_SCREEN16 && dest->kind != SAF_BLIT_IMAGE32)
    return none;
  d->px = (uint8_t*)dest->pixels;
  d->pitch = dest->pitch;
  d->kind = dest->kind;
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
 * draw as normal ones, as MemoryImage::FillRect has no additive case. */
static void fill_raw(const Dst* d, saf_blit_rect r, uint32_t c, int mode) {
  if (r.w <= 0 || r.h <= 0) return;
  uint32_t A = CA(c), R = CR(c), G = CG(c), B = CB(c);
  if (d->kind == SAF_BLIT_SCREEN32) {
    if (mode == SAF_BLIT_ADDITIVE) {
      uint32_t rc = (R * A) / 255, gc = (G * A) / 255, bc = (B * A) / 255;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          p[i] = min32(((D >> 16) & 0xff) + rc, 255) << 16 | min32(((D >> 8) & 0xff) + gc, 255) << 8 |
                 min32((D & 0xff) + bc, 255);
        }
      }
    } else if (A == 255) {
      uint32_t v = ((R * 0xff0000u) >> 8 & 0xff0000u) | ((G * 0xff00u) >> 8 & 0xff00u) | ((B * 0xffu) >> 8 & 0xffu);
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) p[i] = v;
      }
    } else {
      uint32_t src = ((((R * A + 0x7f) >> 8) * 0xff0000u + 0xff0000u) >> 8 & 0xff0000u) +
                     ((((G * A + 0x7f) >> 8) * 0xff00u + 0xff00u) >> 8 & 0xff00u) +
                     ((((B * A + 0x7f) >> 8) * 0xffu + 0xffu) >> 8 & 0xffu);
      uint32_t oma = 256 - A;
      for (int32_t y = r.y; y < r.y + r.h; y++) {
        uint32_t* p = row32(d, y) + r.x;
        for (int32_t i = 0; i < r.w; i++) {
          uint32_t D = p[i];
          p[i] = src + (((D & 0xff0000u) * oma) >> 8 & 0xff0000u) + (((D & 0xff00u) * oma) >> 8 & 0xff00u) +
                 (((D & 0xffu) * oma) >> 8 & 0xffu);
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
        p[i] = (nA << 24) | ((((D & 0xff00ffu) * oma + (c & 0xff00ffu) * na) >> 8) & 0xff00ffu) |
               ((((D & 0x00ff00u) * oma + (c & 0x00ff00u) * na) >> 8) & 0x00ff00u);
      }
    }
  }
}

void saf_blit_fill_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r) {
  if (!st || !r || CA(st->color) == 0) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  fill_raw(&d, isect(rect(r->x + st->tx, r->y + st->ty, r->w, r->h), clip), st->color, st->draw_mode);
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
  saf_blit_rect dr = isect(rect(r->x + st->tx, r->y + st->ty, r->w, r->h), clip);
  for (int32_t y = dr.y; y < dr.y + dr.h; y++) {
    if (d.kind == SAF_BLIT_SCREEN16) memset(row16(&d, y) + dr.x, 0, (size_t)dr.w * 2);
    else memset(row32(&d, y) + dr.x, 0, (size_t)dr.w * 4);
  }
}

/* ---- lines -------------------------------------------------------------------------------- */

/* One pixel of a sloped line. 1.3 packs the colour with half a step of rounding for lines
 * (the mask shifted right one), unlike fills. */
typedef struct LinePen {
  int kind, mode;
  uint32_t A, src, oma, rc, gc, bc;
} LinePen;

static void pen_init(LinePen* p, int kind, uint32_t c, int mode) {
  uint32_t A = CA(c), R = CR(c), G = CG(c), B = CB(c);
  p->kind = kind;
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
    uint32_t top = (kind == SAF_BLIT_IMAGE32) ? 0xff000000u : 0;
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

static void pen_plot(const LinePen* p, const Dst* d, int32_t x, int32_t y) {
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
  uint32_t top = (p->kind == SAF_BLIT_IMAGE32) ? 0xff000000u : 0;
  if (p->mode == SAF_BLIT_ADDITIVE) {
    *q = top | min32(((D >> 16) & 0xff) + p->rc, 255) << 16 | min32(((D >> 8) & 0xff) + p->gc, 255) << 8 |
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
 * but short of the edge stays where it is. */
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
  x0 += st->tx;
  x1 += st->tx;
  y0 += st->ty;
  y1 += st->ty;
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
    fill_raw(&d, box, st->color, st->draw_mode);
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
  pen_init(&pen, d.kind, st->color, st->draw_mode);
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
      if (xl <= xr) fill_raw(&d, rect((int32_t)xl, y, (int32_t)(xr - xl + 1), 1), st->color, st->draw_mode);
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
} BlitOp;

static void op_init(BlitOp* op, int kind, int mode, uint32_t color, const saf_blit_source* src) {
  op->kind = kind;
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
      d[i] = min32(((D >> 16) & 0xff) + nr, 255) << 16 | min32(((D >> 8) & 0xff) + ng, 255) << 8 |
             min32((D & 0xff) + nb, 255);
    }
    return;
  }
  if (op->white) {
    for (int32_t i = 0; i < n; i++) {
      uint32_t a = s[i] >> 24;
      if (a == 255) {
        d[i] = s[i];
      } else if (a != 0) {
        uint32_t N = native32(s[i]), D = d[i], oma = 256 - a;
        d[i] = N + ((((D & 0xff00ffu) * oma) >> 8) & 0xff00ffu) + ((((D & 0x00ff00u) * oma) >> 8) & 0x00ff00u);
      }
    }
    return;
  }
  for (int32_t i = 0; i < n; i++) {
    uint32_t a = s[i] >> 24;
    if (a == 0) continue;
    uint32_t N = native32(s[i]), D = d[i];
    if (a == 255 && op->ca == 255) {
      d[i] = (((N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) + (((N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
             (((N & 0xffu) * op->cb) >> 8 & 0xffu);
    } else {
      uint32_t oma = 256 - (a * op->ca) / 255;
      d[i] = (((D & 0xff0000u) * oma + (N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) +
             (((D & 0xff00u) * oma + (N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
             (((D & 0xffu) * oma + (N & 0xffu) * op->cb) >> 8 & 0xffu);
    }
  }
}

/* DDI_AlphaBlt.inc and DDI_Additive.inc, 16 bits, 565. */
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
      } else {
        uint32_t D = d[i], oma = (256 - a) >> 3;
        uint32_t t = ((((D | D << 16) & 0x07e0f81fu) * oma) >> 5) & 0x07e0f81fu;
        d[i] = (uint16_t)(N + (t | t >> 16));
      }
    }
    return;
  }
  if (op->grey) {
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

/* MI_NormalBlt.inc's general path and MI_AdditiveBlt.inc: an image with alpha as destination.
 * The blend works out the destination's new alpha and weights the source by it. */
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
    if (op->white) {
      rb = ((((D & 0xff00ffu) * oma) >> 8) + (((S & 0xff00ffu) * a) >> 8)) & 0xff00ffu;
      g = ((((D & 0x00ff00u) * oma) >> 8) + (((S & 0x00ff00u) * a) >> 8)) & 0x00ff00u;
      d[i] = (nA << 24) | rb | g;
    } else if (op->R == op->G && op->G == op->B) {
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
  x += st->tx;
  y += st->ty;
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
  op_init(&op, kind, st->draw_mode, image_color(st), src);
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
    *q = min32(((D >> 16) & 0xff) + nr, 255) << 16 | min32(((D >> 8) & 0xff) + ng, 255) << 8 | min32((D & 0xff) + nb, 255);
    return;
  }
  if (op->white) {
    uint32_t a = N >> 24;
    if (a == 0) return;
    uint32_t oma = 256 - a;
    *q = N + (((D & 0xff0000u) * oma) >> 8 & 0xff0000u) + (((D & 0xff00u) * oma) >> 8 & 0xff00u) +
         (((D & 0xffu) * oma) >> 8 & 0xffu);
    return;
  }
  uint32_t a = ((N >> 24) * op->ca) / 255;
  if (a == 0) return;
  uint32_t oma = 256 - a;
  *q = (((D & 0xff0000u) * oma + (N & 0xff0000u) * op->cr) >> 8 & 0xff0000u) +
       (((D & 0xff00u) * oma + (N & 0xff00u) * op->cg) >> 8 & 0xff00u) +
       (((D & 0xffu) * oma + (N & 0xffu) * op->cb) >> 8 & 0xffu);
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

void saf_blit_stretch(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                      const saf_blit_rect* dst_rect, const saf_blit_rect* src_rect, int mirror) {
  if (!st || !src_ok(src) || !dst_rect) return;
  saf_blit_rect sr = src_rect ? *src_rect : src_whole(src);
  if (!src_rect_ok(src, &sr) || sr.w <= 0 || sr.h <= 0 || dst_rect->w <= 0 || dst_rect->h <= 0) return;
  Dst d;
  saf_blit_rect clip = dst_begin(st, dst, &d);
  if (empty(clip)) return;
  saf_blit_rect full = rect(dst_rect->x + st->tx, dst_rect->y + st->ty, dst_rect->w, dst_rect->h);
  saf_blit_rect out = isect(full, clip);
  if (empty(out)) return;

  /* MemoryImage::StretchBltClipHelper and its mirror twin, in 16.16 with exact division where
   * 1.3 goes through doubles: the source's left edge moves by the destination's cut times the
   * scale, and each destination pixel steps the source by src / dst. */
  int64_t cut_x = mirror ? (int64_t)(full.w - out.w) - (out.x - full.x) : (int64_t)(out.x - full.x);
  int64_t cut_y = out.y - full.y;
  int64_t fx0 = (int64_t)sr.x * 65536 + floor_div(cut_x * sr.w * 65536, full.w);
  int64_t fy = (int64_t)sr.y * 65536 + floor_div(cut_y * sr.h * 65536, full.h);
  int64_t add_x = ((int64_t)sr.w * 65536) / full.w;
  int64_t add_y = ((int64_t)sr.h * 65536) / full.h;

  BlitOp op;
  op_init(&op, d.kind == SAF_BLIT_SCREEN16 ? SAF_BLIT_SCREEN16 : SAF_BLIT_SCREEN32, st->draw_mode, image_color(st),
          src);
  for (int32_t row = 0; row < out.h; row++, fy += add_y) {
    int32_t sy = (int32_t)(fy >> 16);
    int64_t fx = fx0;
    for (int32_t i = 0; i < out.w; i++, fx += add_x) {
      int32_t dx = mirror ? out.x + out.w - 1 - i : out.x + i;
      uint32_t S = src_pixel(src, (int32_t)(fx >> 16), sy);
      if (d.kind == SAF_BLIT_SCREEN16) stretch_px16(&op, row16(&d, out.y + row) + dx, S);
      else stretch_px32(&op, row32(&d, out.y + row) + dx, S);
    }
  }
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
