/* The drawing cases compared against SexyAppFramework. tools/goldens/host.cpp draws them with
 * 1.3's own code and with the shipped framework's, and writes the pixels to the files in
 * testdata/goldens; test_saf_blit.c draws them with saf_blit and compares. This header is plain C so that both can include it,
 * and everything in it is made up: synthetic images from a hash, and a list of draw calls.
 *
 * Copied from the Sandbox core's test/golden_cases.h at commit 5056e67, which is the version
 * its src/graphics.c at that commit is checked against. The hash, the sources and the first
 * fourteen scenes are the same; the scenes after them were added here, for the stretch modes,
 * and the file version went to 2 with them.
 *
 * Every scene is drawn once per variant (the colour, draw mode and colorize setting) and once
 * per destination kind, in that nesting, onto a fresh destination filled from the hash. */
#ifndef SAF_BLIT_GOLDEN_CASES_H
#define SAF_BLIT_GOLDEN_CASES_H

#include <stdint.h>

#define GOLDEN_W 40
#define GOLDEN_H 32
#define GOLDEN_MAGIC 0x47584253u /* "SBXG" read as a little-endian word */
#define GOLDEN_VERSION 2u

/* Destinations, in the order the 1.3 DDImage code tells them apart. */
enum {
  GOLDEN_SCREEN32, /* a 32-bit display surface, no alpha flags */
  GOLDEN_SCREEN16, /* a 565 display surface */
  GOLDEN_IMAGE32,  /* an image with alpha: MemoryImage arithmetic */
  GOLDEN_KINDS
};

/* Sources. */
enum {
  GOLDEN_SRC_ALPHA,  /* 13 by 11, every alpha class */
  GOLDEN_SRC_OPAQUE, /* 13 by 11, alpha 255 throughout */
  GOLDEN_SRC_TRANS,  /* 13 by 11, alpha 0 or 255 */
  GOLDEN_SRC_PAL,    /* 13 by 11, 8-bit indices into a palette with every alpha class */
  GOLDEN_SRC_STRIP,  /* 24 by 8, three cels across */
  GOLDEN_SRC_BOX,    /* 9 by 9, for the nine-slice */
  GOLDEN_SOURCES
};

static const int32_t golden_src_size[GOLDEN_SOURCES][2] = {{13, 11}, {13, 11}, {13, 11},
                                                           {13, 11}, {24, 8},  {9, 9}};

static inline uint32_t golden_hash(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9e3779b1u ^ b * 0x85ebca77u ^ c * 0xc2b2ae3du;
  h ^= h >> 15;
  h *= 0x2c1b3c6du;
  h ^= h >> 12;
  h *= 0x297a2d39u;
  h ^= h >> 15;
  return h;
}

/* An ARGB colour whose alpha falls in each class about a third of the time. */
static inline uint32_t golden_mixed_alpha(uint32_t h) {
  uint32_t a;
  switch ((h >> 24) % 3) {
    case 0: a = 0; break;
    case 1: a = 255; break;
    default: a = 1 + (h >> 8) % 254; break;
  }
  return a << 24 | (h & 0xffffffu);
}

static inline uint32_t golden_palette(uint32_t i) { return golden_mixed_alpha(golden_hash(99, i, 7)); }

/* The ARGB pixel at (x, y) of a source. For GOLDEN_SRC_PAL it's the palette index instead. */
static inline uint32_t golden_src_pixel(int src, int32_t x, int32_t y) {
  uint32_t h = golden_hash((uint32_t)src + 1, (uint32_t)x, (uint32_t)y);
  switch (src) {
    case GOLDEN_SRC_OPAQUE: return 0xff000000u | h;
    case GOLDEN_SRC_TRANS: return (h >> 30 ? 0xff000000u : 0) | (h & 0xffffffu);
    case GOLDEN_SRC_PAL: return h % 256;
    case GOLDEN_SRC_BOX: {
      /* a frame of opaque border with a translucent middle, so the slices show */
      int edge = x < 3 || x > 5 || y < 3 || y > 5;
      return edge ? (0xff000000u | (h & 0xffffffu)) : (0x90000000u | (h & 0xffffffu));
    }
    default: return golden_mixed_alpha(h);
  }
}

/* The destination's starting pixel. Display surfaces get random top bytes too, since 1.3's
 * display arithmetic has to ignore them. A 565 pixel is the low 16 bits. */
static inline uint32_t golden_dst_pixel(int kind, int32_t x, int32_t y) {
  uint32_t h = golden_hash(1000u + (uint32_t)kind, (uint32_t)x, (uint32_t)y);
  if (kind == GOLDEN_SCREEN16) return h & 0xffffu;
  if (kind == GOLDEN_IMAGE32) return golden_mixed_alpha(h);
  return h;
}

/* Draw state for a pass over a scene. */
typedef struct GoldenVariant {
  uint32_t color; /* ARGB */
  uint8_t additive;
  uint8_t colorize;
} GoldenVariant;

static const GoldenVariant golden_variants[] = {
    {0xffffffffu, 0, 0}, /* plain */
    {0xff808080u, 0, 1}, /* colorized grey */
    {0xc0ff8020u, 0, 1}, /* colorized, translucent and not grey */
    {0x80ffffffu, 0, 1}, /* colorized translucent white */
    {0xffffffffu, 1, 0}, /* additive */
    {0xff4080c0u, 1, 1}, /* additive colorized */
    {0x60204080u, 0, 0}, /* translucent colour for fills and lines; images plain */
};
#define GOLDEN_VARIANTS ((int)(sizeof golden_variants / sizeof golden_variants[0]))

enum {
  GOLDEN_END,
  GOLDEN_TRANSLATE,   /* dx dy */
  GOLDEN_CLIP,        /* x y w h */
  GOLDEN_FAST,        /* on: fast stretch */
  GOLDEN_FILL,        /* x y w h */
  GOLDEN_RECT,        /* x y w h */
  GOLDEN_LINE,        /* x0 y0 x1 y1 */
  GOLDEN_POLY,        /* n convex, then n points from golden_points starting at a[2] */
  GOLDEN_BLIT,        /* src x y, then a source rect sx sy sw sh, or sw 0 for the whole image */
  GOLDEN_MIRROR,      /* as GOLDEN_BLIT */
  GOLDEN_CEL,         /* src x y cel */
  GOLDEN_STRETCH,     /* src dx dy dw dh sx sy sw sh: sw 0 for the whole image */
  GOLDEN_STRETCH_MIR, /* as GOLDEN_STRETCH */
  GOLDEN_BOX          /* src dx dy dw dh */
};

typedef struct GoldenOp {
  uint8_t op;
  int32_t a[9];
} GoldenOp;

static const int32_t golden_points[][2] = {
    /* 0: a triangle with uneven slopes */
    {3, 2}, {31, 9}, {11, 28},
    /* 3: a quad leaning right */
    {20, 3}, {37, 6}, {34, 29}, {17, 22},
    /* 7: a five-pointed star, not convex; two of its spans start or end on a pixel centre
     * that 1.3's accumulated doubles land just past */
    {20, 1}, {25, 27}, {3, 11}, {37, 11}, {14, 27},
    /* 12: a triangle partly off the destination; at y = 1 its right edge crosses x = 1.5
     * exactly, where 1.3's accumulated double lands just short */
    {-8, 4}, {30, -6}, {12, 40},
    /* 15: a triangle partly off the destination, with no edge on a pixel centre */
    {-9, 5}, {31, -7}, {13, 41},
    /* 18: a five-pointed star with no edge on a pixel centre */
    {20, 2}, {27, 28}, {4, 11}, {36, 12}, {12, 27},
};

typedef struct GoldenScene {
  const char* name;
  /* saf_blit draws this one differently from 1.3 on purpose; see DIFFERENCES.md. The host
   * still writes it, and the test counts the differing pixels without failing. */
  uint8_t known_diff;
  GoldenOp ops[16];
} GoldenScene;

static const GoldenScene golden_scenes[] = {
    {"fills",
     0,
     {{GOLDEN_FILL, {3, 4, 20, 9}},
      {GOLDEN_FILL, {-5, 20, 15, 30}},
      {GOLDEN_RECT, {10, 2, 12, 7}},
      {GOLDEN_RECT, {30, 25, 0, 0}},
      {GOLDEN_RECT, {25, 15, 20, 30}},
      {GOLDEN_END, {0}}}},
    {"lines",
     0,
     {{GOLDEN_LINE, {0, 0, 39, 31}},
      {GOLDEN_LINE, {39, 0, 0, 31}},
      {GOLDEN_LINE, {5, 30, 35, 2}},
      {GOLDEN_LINE, {2, 2, 2, 20}},
      {GOLDEN_LINE, {1, 15, 38, 15}},
      {GOLDEN_LINE, {20, 5, 23, 28}},
      {GOLDEN_LINE, {7, 7, 8, 9}},
      {GOLDEN_LINE, {33, 20, 12, 26}},
      {GOLDEN_LINE, {30, 2, 30, 2}},
      {GOLDEN_END, {0}}}},
    {"clipped lines",
     0,
     {{GOLDEN_LINE, {-10, 5, 50, 12}},
      {GOLDEN_LINE, {20, -5, 23, 40}},
      {GOLDEN_LINE, {-20, -20, 60, 50}},
      {GOLDEN_LINE, {45, 3, -6, 29}},
      {GOLDEN_LINE, {-5, 31, 10, 31}},
      {GOLDEN_END, {0}}}},
    {"polygons",
     0,
     {{GOLDEN_POLY, {3, 1, 0}}, {GOLDEN_POLY, {4, 1, 3}}, {GOLDEN_POLY, {5, 0, 18}}, {GOLDEN_POLY, {3, 1, 15}}, {GOLDEN_END, {0}}}},
    {"polygon edges on pixel centres", 1, {{GOLDEN_POLY, {3, 1, 12}}, {GOLDEN_POLY, {5, 0, 7}}, {GOLDEN_END, {0}}}},
    {"blits",
     0,
     {{GOLDEN_BLIT, {GOLDEN_SRC_ALPHA, 2, 3, 0, 0, 0, 0}},
      {GOLDEN_BLIT, {GOLDEN_SRC_OPAQUE, 20, 1, 0, 0, 0, 0}},
      {GOLDEN_BLIT, {GOLDEN_SRC_TRANS, 5, 18, 0, 0, 0, 0}},
      {GOLDEN_BLIT, {GOLDEN_SRC_PAL, 22, 17, 0, 0, 0, 0}},
      {GOLDEN_BLIT, {GOLDEN_SRC_ALPHA, 14, 12, 3, 2, 7, 6}},
      {GOLDEN_BLIT, {GOLDEN_SRC_ALPHA, -4, -3, 0, 0, 0, 0}},
      {GOLDEN_BLIT, {GOLDEN_SRC_PAL, 33, 27, 0, 0, 0, 0}},
      {GOLDEN_END, {0}}}},
    {"mirrored blits",
     0,
     {{GOLDEN_MIRROR, {GOLDEN_SRC_ALPHA, 2, 3, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_OPAQUE, 20, 1, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_TRANS, 5, 18, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_PAL, 22, 17, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_ALPHA, 14, 12, 3, 2, 7, 6}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_ALPHA, -4, -3, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_PAL, 33, 27, 0, 0, 0, 0}},
      {GOLDEN_END, {0}}}},
    {"cels",
     0,
     {{GOLDEN_CEL, {GOLDEN_SRC_STRIP, 1, 1, 0}},
      {GOLDEN_CEL, {GOLDEN_SRC_STRIP, 12, 5, 1}},
      {GOLDEN_CEL, {GOLDEN_SRC_STRIP, 24, 20, 2}},
      {GOLDEN_CEL, {GOLDEN_SRC_STRIP, 36, 28, 1}},
      {GOLDEN_END, {0}}}},
    {"fast stretches",
     0,
     {{GOLDEN_FAST, {1}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_ALPHA, 1, 1, 30, 20, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_PAL, 25, 12, 6, 5, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_TRANS, -7, 15, 25, 20, 2, 1, 9, 7}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_ALPHA, 18, 4, 27, 33, 0, 0, 0, 0}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_OPAQUE, -5, -2, 17, 9, 1, 1, 10, 8}},
      {GOLDEN_END, {0}}}},
    {"mirrored stretches, fast off",
     0,
     {{GOLDEN_STRETCH_MIR, {GOLDEN_SRC_ALPHA, 18, 4, 27, 33, 0, 0, 0, 0}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_PAL, -5, -2, 17, 9, 1, 1, 10, 8}},
      {GOLDEN_END, {0}}}},
    {"filtered stretches",
     0,
     {{GOLDEN_STRETCH, {GOLDEN_SRC_ALPHA, 1, 1, 30, 20, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_OPAQUE, 25, 12, 6, 5, 0, 0, 0, 0}},
      {GOLDEN_END, {0}}}},
    {"nine-slice",
     0,
     {{GOLDEN_FAST, {1}},
      {GOLDEN_BOX, {GOLDEN_SRC_BOX, 2, 2, 30, 25}},
      {GOLDEN_BOX, {GOLDEN_SRC_BOX, 30, 20, 7, 5}},
      {GOLDEN_END, {0}}}},
    {"translated and clipped",
     0,
     {{GOLDEN_TRANSLATE, {5, 4}},
      {GOLDEN_CLIP, {3, 3, 20, 15}},
      {GOLDEN_FAST, {1}},
      {GOLDEN_FILL, {0, 0, 10, 30}},
      {GOLDEN_BLIT, {GOLDEN_SRC_ALPHA, 12, 0, 0, 0, 0, 0}},
      {GOLDEN_MIRROR, {GOLDEN_SRC_TRANS, -2, 10, 0, 0, 0, 0}},
      {GOLDEN_LINE, {-3, -2, 30, 25}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_OPAQUE, 15, 8, 20, 12, 0, 0, 0, 0}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_ALPHA, -4, 1, 16, 9, 0, 0, 0, 0}},
      {GOLDEN_CEL, {GOLDEN_SRC_STRIP, 9, 12, 2}},
      {GOLDEN_POLY, {3, 1, 0}},
      {GOLDEN_END, {0}}}},
    /* translucent, so 1.3's error term starts from the fraction of x: exactly 13 for this line,
     * which 1.3's doubles make 12.999... */
    {"clipped line on a whole number",
     1,
     {{GOLDEN_TRANSLATE, {5, 4}}, {GOLDEN_CLIP, {3, 3, 20, 15}}, {GOLDEN_LINE, {-3, -3, 30, 25}}, {GOLDEN_END, {0}}}},
    /* clipped, so the filter starts from a fractional source rect; one axis shrinking and the
     * other growing; and a cel whose enlarge reads the column past it */
    {"filtered stretches, clipped",
     0,
     {{GOLDEN_STRETCH, {GOLDEN_SRC_TRANS, -7, 15, 25, 20, 2, 1, 9, 7}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_PAL, 22, 3, 8, 26, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_STRIP, 30, -4, 14, 7, 8, 0, 8, 8}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_ALPHA, 3, 24, 5, 3, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_BOX, 14, 26, 9, 9, 0, 0, 0, 0}},
      {GOLDEN_END, {0}}}},
    {"translated and clipped, filtered",
     0,
     {{GOLDEN_TRANSLATE, {5, 4}},
      {GOLDEN_CLIP, {3, 3, 20, 15}},
      {GOLDEN_FILL, {0, 0, 10, 30}},
      {GOLDEN_BLIT, {GOLDEN_SRC_ALPHA, 12, 0, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_OPAQUE, 15, 8, 20, 12, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_ALPHA, -4, 1, 16, 9, 0, 0, 0, 0}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_ALPHA, 6, 9, 9, 7, 0, 0, 0, 0}},
      {GOLDEN_END, {0}}}},
    /* Steps that divide the source width exactly, where the shipped walk's last read in a row is
     * one past the rect: in the first and third the next cel, in the second the next row. The
     * first three are opaque and unclipped, so they show the source pixels each one reads. */
    {"fast stretches, exact steps",
     0,
     {{GOLDEN_FAST, {1}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_OPAQUE, 1, 1, 12, 10, 0, 0, 6, 5}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_OPAQUE, 1, 14, 26, 10, 0, 0, 13, 5}},
      {GOLDEN_STRETCH_MIR, {GOLDEN_SRC_OPAQUE, 15, 1, 12, 10, 0, 0, 6, 5}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_ALPHA, 28, 12, 11, 19, 0, 0, 0, 0}},
      {GOLDEN_STRETCH, {GOLDEN_SRC_STRIP, 30, 1, 8, 4, 8, 0, 8, 8}},
      {GOLDEN_END, {0}}}},
};
#define GOLDEN_SCENES ((int)(sizeof golden_scenes / sizeof golden_scenes[0]))

#endif
