/* saf_blit.h: 2D drawing that gives the same pixels as SexyAppFramework 1.3's software path.
 *
 * Extracted from the Sandbox core's src/graphics.c at commit 5056e67 (with the source readers
 * and cel rect from its src/image.c), reshaped to work on plain memory with no image objects.
 *
 * Everything works on memory the caller owns. A drawing call reads the state and the source,
 * writes the destination's pixels and keeps nothing: there are no globals, nothing is
 * allocated. The fills, lines, blits and fast stretches use integer arithmetic only; the
 * filtered stretch and the rotated, matrix and triangle draws set up in floating point, as 1.3
 * does. Where the pixels differ from 1.3 on purpose, and what 1.3 can do that this can't, is in
 * DIFFERENCES.md.
 *
 * Destinations. 1.3 picks its arithmetic from the destination, and the caller has to make the
 * same choice through saf_blit_dest::kind:
 *   - In 1.3 every image the game loads or draws into is a DDImage. A DDImage whose pixels have
 *     neither transparent (alpha 0) nor translucent (alpha 1 to 254) pixels, which includes the
 *     screen and any image made with no alpha, is drawn into as a display surface: the source is
 *     premultiplied, and the destination's top byte isn't kept. That's SAF_BLIT_SCREEN32 for a
 *     32-bit display (0x00RRGGBB, top byte ignored) and SAF_BLIT_SCREEN16 for a 565 one.
 *     SAF_BLIT_SCREEN32_OPAQUE draws the same, writing 0xff in the top byte, for a caller that
 *     wants the pixels as 1.3's DDImage::GetBits returns them.
 *   - A DDImage with either kind of pixel (mHasTrans or mHasAlpha set by CommitBits) is drawn
 *     into with MemoryImage's arithmetic, which composites alpha: SAF_BLIT_IMAGE32, 0xAARRGGBB.
 *     1.3 works the two flags out when the image's bits are committed and can work them out
 *     again after a draw changes them; keeping the kind up to date is the caller's job.
 *   - A plain MemoryImage (not a DDImage) always takes MemoryImage's arithmetic. Its blits
 *     check its flags, so one with neither flag set is SAF_BLIT_IMAGE32_OPAQUE.
 *
 * Sources are 0xAARRGGBB rows. A palettized image is expanded through its palette by the
 * caller first; its source flags come from all 256 palette entries, used or not, which is what
 * 1.3 does (the golden PAL source checks both). 16-bit sources aren't read.
 *
 * Coordinates. Every draw call takes coordinates relative to the state's translation and clips
 * to the state's clip rect, which is in the destination's own pixels. Rects are x, y, w, h, as
 * 1.3's Rect is. A source rect that isn't inside its source draws nothing.
 */
#ifndef SAF_BLIT_H
#define SAF_BLIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct saf_blit_rect {
  int32_t x, y, w, h;
} saf_blit_rect;

/* ---- destinations ------------------------------------------------------------------------- */

enum {
  SAF_BLIT_SCREEN32 = 1, /* 32-bit display surface, 0x00RRGGBB; the top byte is ignored */
  SAF_BLIT_SCREEN16 = 2, /* 16-bit display surface, 565 */
  SAF_BLIT_IMAGE32 = 3,  /* 0xAARRGGBB with alpha composited, as MemoryImage draws */
  /* SAF_BLIT_SCREEN32's arithmetic, but every pixel a draw writes gets 0xff in its top byte.
   * 1.3's DDImage::GetBits reads a display surface back with the top byte set to 0xff, so a
   * caller that keeps a display-surface image as 0xAARRGGBB pixels gets those pixels without a
   * pass over them after each draw. The top byte is still never read. */
  SAF_BLIT_SCREEN32_OPAQUE = 4,
  /* SAF_BLIT_IMAGE32 for a MemoryImage whose mHasTrans and mHasAlpha are both clear. 1.3's
   * MemoryImage::NormalBlt checks them, and with neither set an uncolored normal blit copies
   * opaque source pixels as they are and writes translucent ones with alpha 255. Every other
   * draw is SAF_BLIT_IMAGE32's. */
  SAF_BLIT_IMAGE32_OPAQUE = 5
};

typedef struct saf_blit_dest {
  void* pixels;  /* row 0; uint32_t pixels, or uint16_t for SAF_BLIT_SCREEN16 */
  int32_t pitch; /* bytes from one row to the next; may be negative */
  int32_t w, h;
  int32_t kind;  /* one of the kinds above; anything else draws nothing */
} saf_blit_dest;

/* ---- sources ------------------------------------------------------------------------------ */

#define SAF_BLIT_SRC_HAS_TRANS 0x1u /* some pixel has alpha 0 (1.3's mHasTrans) */
#define SAF_BLIT_SRC_HAS_ALPHA 0x2u /* some pixel has alpha 1 to 254 (1.3's mHasAlpha) */
/* The top byte is ignored and read as 255. That's how 1.3 reads a display surface as a source,
 * so a SAF_BLIT_SCREEN32 destination can be drawn from by passing its pixels with this flag. */
#define SAF_BLIT_SRC_NO_ALPHA 0x4u

typedef struct saf_blit_source {
  const uint32_t* pixels; /* row 0, 0xAARRGGBB */
  int32_t pitch;          /* bytes from one row to the next; may be negative */
  int32_t w, h;
  uint32_t flags;         /* SAF_BLIT_SRC_*; saf_blit_scan works out the first two */
} saf_blit_source;

/* SAF_BLIT_SRC_HAS_TRANS and SAF_BLIT_SRC_HAS_ALPHA for w by h pixels, as 1.3's CommitBits
 * sets them. For a palettized image, scan the 256-entry palette as one row of 256 pixels. Only
 * additive draws into SAF_BLIT_IMAGE32 read the flags, but they should be right regardless. */
uint32_t saf_blit_scan(const uint32_t* pixels, int32_t pitch, int32_t w, int32_t h);

/* The source rect of cel number cel in a grid of cols by rows cels, as Graphics::DrawImageCel
 * works it out: column cel % cols and row cel / cols, each cel w / cols by h / rows. A cel
 * outside the grid gives an empty rect (0, 0, 0, 0). cols or rows below 1 count as 1. */
saf_blit_rect saf_blit_cel_rect(const saf_blit_source* src, int32_t cols, int32_t rows, int32_t cel);

/* ---- draw state --------------------------------------------------------------------------- */

enum {
  SAF_BLIT_NORMAL = 0,  /* source over destination */
  SAF_BLIT_ADDITIVE = 1 /* source, scaled by its alpha, added to the destination */
};

#define SAF_BLIT_COLORIZE 0x1u     /* image draws are multiplied by the colour, alpha included */
#define SAF_BLIT_FAST_STRETCH 0x2u /* 1.3's SetFastStretch: stretches nearest-pixel, unfiltered */
#define SAF_BLIT_LINEAR_BLEND 0x4u /* 1.3's SetLinearBlend: matrix and triangle draws filter */

/* Arithmetic, for saf_blit_state::arith. Where 1.3 and the framework Insaniquarium shipped
 * with (PopCap's state of 2004-08) round differently, this picks which one to follow:
 *   - 32-bit fills, and the polygons and level or upright lines drawn as fills. The shipped
 *     framework adds each channel's mask as a round term to an opaque fill (so 255 stays 255)
 *     and rounds a translucent one with 0x80. 1.3 has no round term for an opaque fill, which
 *     makes every nonzero channel one step dark, and rounds a translucent one with 0x7f. An
 *     image with alpha takes MemoryImage::FillRect, which truncates differently in the two.
 *     The shipped translucent fill also adds all three channels into one word, so a channel
 *     that comes to 256 (about 0.015% of alpha and color pairs) carries into the channel above.
 *     SAF_BLIT_ARITH_SHIPPED holds each channel at 255 instead; SAF_BLIT_ARITH_SHIPPED_CARRY
 *     keeps the carry, bit for bit.
 *   - Alpha blits onto a 565 display without a color or with a grey one, and blits of either
 *     kind into an image with alpha. 1.3 takes OPTIMIZE_SOFTWARE_DRAWING short cuts there (two
 *     channels blended in one word, the 565 factors cut to 5 bits); the shipped framework blends
 *     with full 8-bit factors one channel at a time.
 * Nothing else depends on it. */
enum {
  SAF_BLIT_ARITH_SHIPPED = 0,      /* the shipped framework's rounding, each channel held at 255; the default */
  SAF_BLIT_ARITH_13 = 1,           /* 1.3's */
  SAF_BLIT_ARITH_SHIPPED_CARRY = 2 /* the shipped framework's, its fill's carry between channels included */
};

/* The filtered stretch, for saf_blit_state::filter: a stretch with SAF_BLIT_FAST_STRETCH off
 * that isn't mirrored. All three filter the way MemoryImage::SlowStretchBlt does, averaging the
 * pixels each destination pixel covers when shrinking and blending between neighbors when
 * enlarging; they differ in how alpha and color are combined.
 *   - SAF_BLIT_FILTER_PREMUL weights each pixel's color by its alpha while averaging and divides
 *     the alpha back out when it stores the result, so transparent pixels add no color and alpha
 *     is applied once. No PopCap framework does this; it's saf_blit's own, and the default.
 *     It also changes saf_blit_blit_f and saf_blit_blit_rotated; see those.
 *   - SAF_BLIT_FILTER_SHIPPED is the shipped framework's: color and alpha are averaged on their
 *     own, so color bleeds in from transparent pixels at the edges, and alpha is applied once.
 *   - SAF_BLIT_FILTER_13 is 1.3's: the same averages, but the stored color is multiplied by the
 *     alpha, so on a display, where the blit multiplies by alpha again, it's applied twice.
 * On a display the result is blitted with the color and draw mode, as 1.3 blits the temporary
 * image it filters into. On a SAF_BLIT_IMAGE32 destination it's blended straight into the
 * image, and the color and draw mode are ignored, as MemoryImage::StretchBlt ignores them. */
enum {
  SAF_BLIT_FILTER_PREMUL = 0,  /* premultiplied while averaging; the default */
  SAF_BLIT_FILTER_SHIPPED = 1, /* the shipped framework's */
  SAF_BLIT_FILTER_13 = 2       /* 1.3's */
};

/* Where the fast (nearest-pixel) stretch samples, for saf_blit_state::sample. Both frameworks
 * walk the source in 16.16 steps of src / dst from the source rect's left and top edges.
 *   - SAF_BLIT_SAMPLE_CENTER reads at the middle of each step along both axes, which is where a
 *     GPU's nearest filtering reads. Neither framework does this; it's the default.
 *   - SAF_BLIT_SAMPLE_SHIPPED steps before it reads along a row, so every pixel reads one step
 *     to the right of 1.3's and the last one in a row reads one pixel past the source rect: the
 *     next cel, or the first pixel of the next row. Rows read where 1.3's do.
 *   - SAF_BLIT_SAMPLE_13 reads at the start of each step along both axes.
 * A mirrored stretch walks the same source pixels from the destination's right edge. */
enum {
  SAF_BLIT_SAMPLE_CENTER = 0,  /* the middle of each step; the default */
  SAF_BLIT_SAMPLE_SHIPPED = 1, /* the shipped framework's */
  SAF_BLIT_SAMPLE_13 = 2       /* 1.3's */
};

typedef struct saf_blit_state {
  int32_t tx, ty;     /* translation, added to every coordinate a draw call takes */
  saf_blit_rect clip; /* in the destination's pixels */
  uint32_t color;     /* 0xAARRGGBB; fills and lines always use it, images with COLORIZE */
  uint8_t draw_mode;  /* SAF_BLIT_NORMAL or SAF_BLIT_ADDITIVE */
  uint8_t flags;      /* SAF_BLIT_COLORIZE, SAF_BLIT_FAST_STRETCH, SAF_BLIT_LINEAR_BLEND */
  uint8_t arith;      /* SAF_BLIT_ARITH_* */
  uint8_t filter;     /* SAF_BLIT_FILTER_* */
  uint8_t sample;     /* SAF_BLIT_SAMPLE_* */
  uint8_t reserved[3];
} saf_blit_state;

/* The state a new 1.3 Graphics has: no translation, the clip on the whole destination, opaque
 * white, normal mode, no flags; and the default modes, SAF_BLIT_ARITH_SHIPPED,
 * SAF_BLIT_FILTER_PREMUL and SAF_BLIT_SAMPLE_CENTER, which aren't 1.3's. For 1.3's pixels set
 * all three to their _13 values. dest NULL gives an empty clip. */
void saf_blit_state_init(saf_blit_state* st, const saf_blit_dest* dest);

void saf_blit_translate(saf_blit_state* st, int32_t dx, int32_t dy);
/* Graphics::ClipRect: narrows the clip to r, translated first. */
void saf_blit_clip(saf_blit_state* st, const saf_blit_rect* r);
/* Graphics::SetClipRect: the clip becomes r, translated, then bounded by the destination. */
void saf_blit_set_clip(saf_blit_state* st, const saf_blit_dest* dest, const saf_blit_rect* r);
/* Graphics::ClearClipRect: the clip back to the whole destination. */
void saf_blit_clear_clip(saf_blit_state* st, const saf_blit_dest* dest);

/* ---- fills and lines ---------------------------------------------------------------------- */

/* A colour with alpha 0 draws nothing in all of these. */

void saf_blit_fill_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r);
/* Graphics::DrawRect: an outline one pixel wide with its right and bottom edges at x + w and
 * y + h, so it covers w + 1 by h + 1 pixels; drawn as four fills. */
void saf_blit_draw_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r);
/* Sets the pixels to 0, whatever the colour and mode. */
void saf_blit_clear_rect(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_rect* r);
/* Graphics::DrawLine: one pixel wide, both ends drawn. A level or upright line is a fill. Lines
 * spanning more than 2^20 pixels in x or y draw nothing. */
void saf_blit_line(const saf_blit_state* st, const saf_blit_dest* dst, int32_t x0, int32_t y0, int32_t x1,
                   int32_t y1);
/* Graphics::PolyFill: n points, xy holding 2 * n coordinates. convex is accepted for 1.3's
 * signature; the software path fills every polygon the same way. Fewer than 3 or more than
 * SAF_BLIT_POLY_MAX_POINTS points draws nothing. */
#define SAF_BLIT_POLY_MAX_POINTS 64
void saf_blit_poly_fill(const saf_blit_state* st, const saf_blit_dest* dst, const int32_t* xy, uint32_t n,
                        int convex);

/* ---- images ------------------------------------------------------------------------------- */

/* For these, src_rect is a rect of the source's pixels, or NULL for the whole source. */

/* Graphics::DrawImage: src_rect with its top-left at (x, y). */
void saf_blit_blit(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                   int32_t y, const saf_blit_rect* src_rect);
/* Graphics::DrawImageMirror: the same, flipped left to right. Like 1.3's DDImage::BltMirror, it
 * uses the display arithmetic even on a SAF_BLIT_IMAGE32 destination. */
void saf_blit_blit_mirror(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                          int32_t y, const saf_blit_rect* src_rect);
/* Graphics::DrawImageCel: cel number cel of a cols by rows grid (see saf_blit_cel_rect). A cel
 * outside the grid draws nothing. */
void saf_blit_blit_cel(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, int32_t x,
                       int32_t y, int32_t cols, int32_t rows, int32_t cel);
/* Graphics::DrawImage and DrawImageMirror with a destination rect: src_rect scaled to fill
 * dst_rect, flipped left to right when mirror isn't 0. With SAF_BLIT_FAST_STRETCH set, and
 * always when mirrored, it's 1.3's fast stretch: nearest pixel, sampled as st->sample says, with
 * the display arithmetic on every destination kind. Otherwise it's the filtered stretch, as
 * st->filter says; that one sets up its filter in doubles, as 1.3 does. */
void saf_blit_stretch(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                      const saf_blit_rect* dst_rect, const saf_blit_rect* src_rect, int mirror);
/* Graphics::DrawImageBox: src_rect split in thirds each way, the corners drawn as they are and
 * the edges and middle tiled to fill dst_rect. */
void saf_blit_nine_slice(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                         const saf_blit_rect* src_rect, const saf_blit_rect* dst_rect);

/* ---- rotated, sub-pixel, matrix and triangle draws ---------------------------------------- */

/* These follow 1.3's floating point setup, so unlike the calls above they use float and double
 * arithmetic and the C library's cos and sin. They give 1.3's pixels when float and double
 * operations round to their own precision at every step (SSE2, ARM and most other targets) and
 * the compiler doesn't fuse multiplies and adds; DIFFERENCES.md says where an x87 build of 1.3
 * can come out differently. */

/* Graphics::DrawImageRotatedF: src_rect drawn with its top-left at (x, y), turned by rot radians
 * about (cx, cy), measured from that top-left. A positive angle turns counter-clockwise on the
 * screen. Every pixel is filtered from the four nearest source pixels, and is drawn only where
 * 1.3's bounds put all four inside the source rect, which leaves out the rect's outermost
 * pixels on some sides even at angle 0. 1.3's other overloads pick the center:
 * DrawImageRotated(x, y, rot, rect) uses (w / 2, h / 2) in whole numbers, and
 * DrawImageRotatedF(x, y, rot, rect) uses (w / 2.0f, h / 2.0f), w and h being the source
 * rect's (or the image's when there's no rect). A SAF_BLIT_IMAGE32 destination takes
 * MemoryImage::BltRotated's arithmetic, the others DDImage's. MemoryImage::BltRotated finds a
 * source rect's first row with the rect's width as the stride, so a rect below the top of a
 * wider image reads the wrong rows; with SAF_BLIT_FILTER_PREMUL, the default, it uses the
 * image's width. */
void saf_blit_blit_rotated(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, float x,
                           float y, double rot, float cx, float cy, const saf_blit_rect* src_rect);
/* Graphics::DrawImageF: src_rect with its top-left at (x, y), which needn't be whole numbers.
 * In 1.3 this is the rotated draw at angle 0, filtered the same way, which leaves out the first
 * and last columns and the last row, and which into a SAF_BLIT_IMAGE32 destination reads a rect
 * that isn't at the top of the image from the wrong rows. With SAF_BLIT_FILTER_PREMUL, the
 * default, a whole-number position draws exactly as saf_blit_blit does, and any other position
 * blends each destination pixel from the source pixels it overlaps, premultiplied, with the
 * pixels outside the rect counting as transparent, so every source pixel shows. The other
 * filter modes keep 1.3's draw. */
void saf_blit_blit_f(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src, float x, float y,
                     const saf_blit_rect* src_rect);

/* SexyMatrix3: row-major, m[0][2] and m[1][2] being the translation. */
typedef struct saf_blit_matrix {
  float m[3][3];
} saf_blit_matrix;

/* Graphics::DrawImageMatrix: src_rect, centered on the origin, transformed by m and then moved
 * by (x, y) plus the translation. 1.3's software triangle code draws it, which has no additive
 * mode: SAF_BLIT_ADDITIVE draws the same as SAF_BLIT_NORMAL. SAF_BLIT_LINEAR_BLEND filters.
 * Like DDImage::BltMatrix, a SAF_BLIT_IMAGE32 destination is drawn as a 32-bit display and its
 * alpha becomes 255 where drawn. The clip rect's last column and last row are never drawn,
 * as in 1.3. */
void saf_blit_blit_matrix(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                          const saf_blit_matrix* m, float x, float y, const saf_blit_rect* src_rect);

/* TriVertex: a position, texture coordinates from 0 to 1 across the whole source, and an
 * ARGB color, 0 meaning none. */
typedef struct saf_blit_tri_vertex {
  float x, y, u, v;
  uint32_t color;
} saf_blit_tri_vertex;

/* Graphics::DrawTrianglesTex: n triangles textured from src, moved by the translation. When any
 * vertex of a triangle has a color, the colors are blended across it and multiply the texture
 * (a vertex with color 0 counts as transparent black). Draw mode, filtering and the
 * destination kinds are as for saf_blit_blit_matrix. */
void saf_blit_triangles(const saf_blit_state* st, const saf_blit_dest* dst, const saf_blit_source* src,
                        const saf_blit_tri_vertex (*tris)[3], uint32_t n);

#ifdef __cplusplus
}
#endif

#endif
