/* The rotated, sub-pixel, matrix and triangle cases compared against SexyAppFramework 1.3.
 * tools/goldens/host.cpp draws them with 1.3's own code into testdata/goldens/saf13_xform.bin,
 * and test_saf_blit.c draws them with saf_blit and compares. They use the sources, variants and
 * destinations of golden_cases.h and are kept in their own file so that saf13_blit.bin doesn't
 * change when cases are added here.
 *
 * Every scene is drawn once per variant and once per destination kind, in that nesting, onto a
 * fresh destination filled from the hash, as in golden_cases.h. */
#ifndef SAF_BLIT_GOLDEN_XFORM_CASES_H
#define SAF_BLIT_GOLDEN_XFORM_CASES_H

#include "golden_cases.h"

#define GOLDEN_XFORM_MAGIC 0x46584253u /* "SBXF" read as a little-endian word */
#define GOLDEN_XFORM_VERSION 1u

/* Angles in radians, as the doubles a game would pass. */
#define GX_PI_2 1.5707963267948966
#define GX_PI 3.141592653589793
#define GX_3PI_2 4.71238898038469

enum {
  GX_END,
  GX_TRANSLATE, /* i: dx dy */
  GX_CLIP,      /* i: x y w h */
  GX_ROTATE,    /* src, i: source rect (w 0 for the whole image), f: x y cx cy, rot, form */
  GX_BLIT_F,    /* src, i: source rect (w 0 for the whole image), f: x y */
  GX_LINEAR,    /* i: on (Graphics::SetLinearBlend) */
  GX_MATRIX,    /* src, i: source rect (w 0 for the whole image), f: m00 m01 m02 m10 m11 m12 x y */
  GX_TRIS       /* src, i: first triangle in golden_tris, count */
};

/* Which of Graphics' rotated overloads GX_ROTATE calls. */
enum {
  GX_ROT_CENTER, /* DrawImageRotatedF(x, y, rot, cx, cy, rect) */
  GX_ROT_INT,    /* DrawImageRotated(int x, int y, rot, rect): the center is (w / 2, h / 2) */
  GX_ROT_FLOAT   /* DrawImageRotatedF(x, y, rot, rect): the center is (w / 2.0f, h / 2.0f) */
};

typedef struct GoldenXOp {
  uint8_t op;
  uint8_t src;
  uint8_t form;
  int32_t i[4];
  float f[8];
  double rot;
} GoldenXOp;

typedef struct GoldenTri {
  float x, y, u, v;
  uint32_t color;
} GoldenTri;

static const GoldenTri golden_tris[][3] = {
    /* 0: plain textured triangles, positions off the pixel grid */
    {{2.5f, 1.25f, 0.0f, 0.0f, 0}, {18.75f, 3.5f, 1.0f, 0.0f, 0}, {6.0f, 14.5f, 0.0f, 1.0f, 0}},
    {{21.0f, 2.0f, 0.1f, 0.2f, 0}, {37.5f, 12.25f, 0.9f, 0.3f, 0}, {24.25f, 15.75f, 0.4f, 0.95f, 0}},
    {{3.0f, 30.0f, 0.0f, 1.0f, 0}, {12.0f, 17.0f, 0.5f, 0.0f, 0}, {19.5f, 29.5f, 1.0f, 1.0f, 0}},
    {{38.0f, 18.0f, 1.0f, 0.0f, 0}, {22.0f, 30.0f, 0.0f, 1.0f, 0}, {37.0f, 30.5f, 1.0f, 1.0f, 0}},
    /* 4: with vertex colors, one of them 0 */
    {{1.0f, 1.0f, 0.0f, 0.0f, 0xffff0000u},
     {20.0f, 2.0f, 1.0f, 0.0f, 0xff00ff00u},
     {8.0f, 15.0f, 0.5f, 1.0f, 0xff0000ffu}},
    {{22.5f, 1.5f, 0.0f, 0.0f, 0x80ffffffu},
     {38.0f, 8.0f, 1.0f, 0.5f, 0xffffffffu},
     {26.0f, 16.0f, 0.2f, 1.0f, 0x20ff8040u}},
    {{2.0f, 18.0f, 0.0f, 0.0f, 0xffffffffu},
     {18.0f, 20.0f, 1.0f, 0.0f, 0},
     {10.0f, 31.0f, 0.5f, 1.0f, 0xc0c0c0c0u}},
    {{21.0f, 19.0f, 0.0f, 0.0f, 0xff8080ffu},
     {39.0f, 19.0f, 1.0f, 0.0f, 0xff8080ffu},
     {30.0f, 31.0f, 0.5f, 1.0f, 0xff8080ffu}},
    /* 8: across the clip and the destination's edges */
    {{-6.0f, -4.0f, 0.0f, 0.0f, 0}, {30.0f, 5.0f, 1.0f, 0.0f, 0}, {4.0f, 40.0f, 0.0f, 1.0f, 0}},
    {{45.0f, -3.0f, 1.0f, 0.0f, 0}, {41.0f, 36.0f, 1.0f, 1.0f, 0}, {15.0f, 20.0f, 0.0f, 0.5f, 0}},
    {{10.0f, 10.0f, 0.0f, 0.0f, 0xff40c0ffu},
     {60.0f, 12.0f, 1.0f, 0.0f, 0xffffffffu},
     {12.0f, 50.0f, 0.0f, 1.0f, 0x80ff0000u}},
    /* 11: a thin sliver and a triangle smaller than a pixel */
    {{1.0f, 5.0f, 0.0f, 0.0f, 0}, {39.0f, 6.5f, 1.0f, 0.5f, 0}, {1.5f, 7.0f, 0.0f, 1.0f, 0}},
    {{20.2f, 20.2f, 0.0f, 0.0f, 0}, {20.9f, 20.4f, 1.0f, 0.0f, 0}, {20.4f, 21.1f, 0.0f, 1.0f, 0}},
};

typedef struct GoldenXScene {
  const char* name;
  GoldenXOp ops[16];
} GoldenXScene;

/* 0.5 radians, as floats */
#define GX_C05 0.87758255f
#define GX_S05 0.47942555f

static const GoldenXScene golden_xform_scenes[] = {
    {"rotated, quarter turns",
     {{GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {2, 2}, 0.0},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {22, 2}, GX_PI_2},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {2, 18}, GX_PI},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {22, 18}, GX_3PI_2},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"rotated, small and large angles",
     {{GX_ROTATE, GOLDEN_SRC_OPAQUE, GX_ROT_FLOAT, {0}, {3, 3}, 0.05},
      {GX_ROTATE, GOLDEN_SRC_TRANS, GX_ROT_FLOAT, {0}, {20, 4}, -0.3},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {4, 17}, 2.5},
      {GX_ROTATE, GOLDEN_SRC_PAL, GX_ROT_FLOAT, {0}, {22, 18}, -2.0},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {13, 9}, 7.0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"rotated, other centers and whole numbers",
     {{GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_INT, {0}, {3, 2}, 0.9},
      {GX_ROTATE, GOLDEN_SRC_OPAQUE, GX_ROT_INT, {0}, {24, 16}, -GX_PI_2},
      {GX_ROTATE, GOLDEN_SRC_TRANS, GX_ROT_CENTER, {0}, {18.5f, 3.25f, 0, 0}, 0.6},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_CENTER, {0}, {8.75f, 17.5f, 13, 0}, -1.3},
      {GX_ROTATE, GOLDEN_SRC_PAL, GX_ROT_CENTER, {0}, {26.4f, 20.6f, 3.5f, 9.25f}, 3.9},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"rotated, clipped",
     {{GX_TRANSLATE, 0, 0, {3, 2}, {0}, 0},
      {GX_CLIP, 0, 0, {4, 3, 25, 20}, {0}, 0},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {-2, -3}, 0.3},
      {GX_ROTATE, GOLDEN_SRC_OPAQUE, GX_ROT_FLOAT, {0}, {20.5f, 14.25f}, -0.8},
      {GX_ROTATE, GOLDEN_SRC_TRANS, GX_ROT_FLOAT, {0}, {10, 8}, GX_PI},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {0}, {-12, -9}, 1.2},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"rotated source rects",
     {{GX_ROTATE, GOLDEN_SRC_STRIP, GX_ROT_FLOAT, {8, 2, 8, 5}, {4, 4}, 0.7},
      {GX_ROTATE, GOLDEN_SRC_ALPHA, GX_ROT_FLOAT, {3, 2, 7, 6}, {22, 3}, -1.1},
      {GX_ROTATE, GOLDEN_SRC_BOX, GX_ROT_FLOAT, {0}, {6, 19}, 0.4},
      {GX_ROTATE, GOLDEN_SRC_STRIP, GX_ROT_INT, {0, 1, 24, 6}, {14, 20}, 2.2},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"sub-pixel blits",
     {{GX_BLIT_F, GOLDEN_SRC_ALPHA, 0, {0}, {2.25f, 3.5f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_OPAQUE, 0, {0}, {20.75f, 1.125f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_TRANS, 0, {0}, {5.5f, 18.0f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_PAL, 0, {0}, {22, 17}, 0},
      {GX_BLIT_F, GOLDEN_SRC_ALPHA, 0, {3, 2, 7, 6}, {14.6f, 12.3f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_ALPHA, 0, {0}, {-3.4f, 25.6f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_STRIP, 0, {8, 2, 8, 5}, {31.9f, 24.1f}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"sub-pixel blits, translated and clipped",
     {{GX_TRANSLATE, 0, 0, {5, 4}, {0}, 0},
      {GX_CLIP, 0, 0, {3, 3, 20, 15}, {0}, 0},
      {GX_BLIT_F, GOLDEN_SRC_ALPHA, 0, {0}, {-2.5f, -1.75f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_OPAQUE, 0, {0}, {13.25f, 9.5f}, 0},
      {GX_BLIT_F, GOLDEN_SRC_TRANS, 0, {0}, {6.0f, 6.0f}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"matrices",
     {{GX_MATRIX, GOLDEN_SRC_ALPHA, 0, {0}, {1, 0, 0, 0, 1, 0, 9, 8}, 0},
      {GX_MATRIX, GOLDEN_SRC_OPAQUE, 0, {0}, {1.5f, 0, 0, 0, 0.75f, 0, 29.5f, 7.25f}, 0},
      {GX_MATRIX, GOLDEN_SRC_TRANS, 0, {0}, {GX_C05, -GX_S05, 0, GX_S05, GX_C05, 0, 10.5f, 23}, 0},
      {GX_MATRIX, GOLDEN_SRC_PAL, 0, {0}, {1, 0.4f, 2, -0.2f, 1, -1, 30, 24}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"matrices, filtered",
     {{GX_LINEAR, 0, 0, {1}, {0}, 0},
      {GX_MATRIX, GOLDEN_SRC_ALPHA, 0, {0}, {1, 0, 0, 0, 1, 0, 9, 8}, 0},
      {GX_MATRIX, GOLDEN_SRC_OPAQUE, 0, {0}, {1.5f, 0, 0, 0, 0.75f, 0, 29.5f, 7.25f}, 0},
      {GX_MATRIX, GOLDEN_SRC_TRANS, 0, {0}, {GX_C05, -GX_S05, 0, GX_S05, GX_C05, 0, 10.5f, 23}, 0},
      {GX_MATRIX, GOLDEN_SRC_PAL, 0, {0}, {1, 0.4f, 2, -0.2f, 1, -1, 30, 24}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"matrices, clipped and from source rects",
     {{GX_TRANSLATE, 0, 0, {2, 3}, {0}, 0},
      {GX_CLIP, 0, 0, {4, 2, 26, 22}, {0}, 0},
      {GX_MATRIX, GOLDEN_SRC_ALPHA, 0, {0}, {3, 0, 0, 0, 2.5f, 0, 14, 11}, 0},
      {GX_MATRIX, GOLDEN_SRC_STRIP, 0, {8, 2, 8, 5}, {-1, 0, 0, 0, 1, 0, 26, 20}, 0},
      {GX_LINEAR, 0, 0, {1}, {0}, 0},
      {GX_MATRIX, GOLDEN_SRC_BOX, 0, {2, 2, 5, 5}, {0, 2, 0, -2, 0, 0, 5, 18}, 0},
      {GX_MATRIX, GOLDEN_SRC_ALPHA, 0, {3, 2, 7, 6}, {GX_C05, GX_S05, 0, -GX_S05, GX_C05, 0, 30, 3}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"triangles",
     {{GX_TRIS, GOLDEN_SRC_ALPHA, 0, {0, 1}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_OPAQUE, 0, {1, 1}, {0}, 0},
      {GX_LINEAR, 0, 0, {1}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_TRANS, 0, {2, 1}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_PAL, 0, {3, 1}, {0}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"triangles with vertex colors",
     {{GX_TRIS, GOLDEN_SRC_OPAQUE, 0, {4, 2}, {0}, 0},
      {GX_LINEAR, 0, 0, {1}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_ALPHA, 0, {6, 2}, {0}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
    {"triangles, clipped",
     {{GX_TRANSLATE, 0, 0, {1, -1}, {0}, 0},
      {GX_CLIP, 0, 0, {2, 3, 30, 24}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_ALPHA, 0, {8, 2}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_OPAQUE, 0, {10, 1}, {0}, 0},
      {GX_LINEAR, 0, 0, {1}, {0}, 0},
      {GX_TRIS, GOLDEN_SRC_TRANS, 0, {11, 2}, {0}, 0},
      {GX_END, 0, 0, {0}, {0}, 0}}},
};
#define GOLDEN_XFORM_SCENES ((int)(sizeof golden_xform_scenes / sizeof golden_xform_scenes[0]))

#endif
