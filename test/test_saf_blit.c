/* Tests for saf_blit. Adapted from the Sandbox core's test/test_graphics.c at commit 5056e67.
 *
 * The first part checks pixels worked by hand from 1.3's formulas (DDImage.cpp,
 * DDI_AlphaBlt.inc, MI_NormalBlt.inc and friends) and the shipped framework's. The second draws
 * every case in golden_cases.h and compares it with the golden files
 * tools/goldens/make_goldens.sh writes: what 1.3's own code drew, drawn with the 1.3 modes;
 * what the shipped framework's code drew, drawn with the shipped modes; and what that code
 * drew with saf_blit's default stretches put in, drawn with the defaults. Cases marked
 * known_diff, and cases the shipped framework draws differently for reasons no mode covers,
 * are drawn and their differing pixels counted, but they don't fail the test. */
#include "saf_blit.h"
#include "golden_cases.h"
#include "golden_xform_cases.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      printf("FAILED: %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
      failures++;                                                  \
    }                                                              \
  } while (0)

/* ---- destinations and sources the tests draw with ----------------------------------------- */

#define MAX_PIXELS 8192

typedef struct Surface {
  saf_blit_dest d;
  uint32_t px32[MAX_PIXELS];
  uint16_t px16[MAX_PIXELS];
} Surface;

static void surface(Surface* s, int32_t w, int32_t h, int32_t kind, uint32_t fill) {
  s->d.w = w;
  s->d.h = h;
  s->d.kind = kind;
  if (kind == SAF_BLIT_SCREEN16) {
    s->d.pixels = s->px16;
    s->d.pitch = w * 2;
    for (int32_t i = 0; i < w * h; i++) s->px16[i] = (uint16_t)fill;
  } else {
    s->d.pixels = s->px32;
    s->d.pitch = w * 4;
    for (int32_t i = 0; i < w * h; i++) s->px32[i] = fill;
  }
}

static uint32_t at(const Surface* s, int32_t x, int32_t y) {
  return s->d.kind == SAF_BLIT_SCREEN16 ? s->px16[y * s->d.w + x] : s->px32[y * s->d.w + x];
}

static int count_not(const Surface* s, uint32_t v) {
  int n = 0;
  for (int32_t y = 0; y < s->d.h; y++)
    for (int32_t x = 0; x < s->d.w; x++) n += at(s, x, y) != v;
  return n;
}

static saf_blit_source sprite(int32_t w, int32_t h, const uint32_t* px) {
  saf_blit_source s;
  s.pixels = px;
  s.pitch = w * 4;
  s.w = w;
  s.h = h;
  s.flags = saf_blit_scan(px, s.pitch, w, h);
  return s;
}

static saf_blit_rect R(int32_t x, int32_t y, int32_t w, int32_t h) {
  saf_blit_rect r;
  r.x = x;
  r.y = y;
  r.w = w;
  r.h = h;
  return r;
}

static Surface sa, sb;

/* 1.3's arithmetic, filter and fast-stretch sampling, for checks worked from 1.3's code */
static void modes_13(saf_blit_state* st) {
  st->arith = SAF_BLIT_ARITH_13;
  st->filter = SAF_BLIT_FILTER_13;
  st->sample = SAF_BLIT_SAMPLE_13;
}

/* Whether every pixel is a grey within 3 of g, alpha aside. The filter's factors are truncated, so
 * a shrink comes out a few steps dark. */
static int all_grey(const Surface* s, uint32_t g) {
  for (int32_t y = 0; y < s->d.h; y++)
    for (int32_t x = 0; x < s->d.w; x++) {
      uint32_t p = at(s, x, y), r = (p >> 16) & 0xff;
      if (r != ((p >> 8) & 0xff) || r != (p & 0xff) || r + 3 < g || r > g + 3) return 0;
    }
  return 1;
}

/* ---- worked by hand ----------------------------------------------------------------------- */

static void test_state(void) {
  saf_blit_state st;
  surface(&sa, 10, 8, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  CHECK(st.clip.w == 10 && st.clip.h == 8 && st.color == 0xffffffffu && st.flags == 0 && st.tx == 0);
  CHECK(st.arith == SAF_BLIT_ARITH_SHIPPED && st.filter == SAF_BLIT_FILTER_PREMUL &&
        st.sample == SAF_BLIT_SAMPLE_CENTER);
  saf_blit_translate(&st, 3, 2);
  saf_blit_rect c = R(0, 0, 100, 100);
  saf_blit_clip(&st, &c);
  CHECK(st.clip.x == 3 && st.clip.y == 2 && st.clip.w == 7 && st.clip.h == 6);
  c = R(-5, -5, 8, 8);
  saf_blit_translate(&st, -2, -2);
  saf_blit_set_clip(&st, &sa.d, &c);
  CHECK(st.clip.x == 0 && st.clip.y == 0 && st.clip.w == 4 && st.clip.h == 3);
  saf_blit_clear_clip(&st, &sa.d);
  CHECK(st.clip.w == 10 && st.clip.h == 8);
  saf_blit_state_init(&st, NULL);
  CHECK(st.clip.w == 0 && st.clip.h == 0);
}

static void test_scan_and_cels(void) {
  static const uint32_t opaque[2] = {0xff000000u, 0xffffffffu};
  static const uint32_t trans[2] = {0xff000000u, 0x00ffffffu};
  static const uint32_t both[3] = {0x00000000u, 0x80000000u, 0xff000000u};
  CHECK(saf_blit_scan(opaque, 8, 2, 1) == 0);
  CHECK(saf_blit_scan(trans, 8, 2, 1) == SAF_BLIT_SRC_HAS_TRANS);
  CHECK(saf_blit_scan(both, 12, 3, 1) == (SAF_BLIT_SRC_HAS_TRANS | SAF_BLIT_SRC_HAS_ALPHA));
  saf_blit_source s = sprite(3, 1, both);
  s.w = 24;
  s.h = 8;
  saf_blit_rect r = saf_blit_cel_rect(&s, 3, 1, 2);
  CHECK(r.x == 16 && r.y == 0 && r.w == 8 && r.h == 8);
  r = saf_blit_cel_rect(&s, 3, 1, 3);
  CHECK(r.w == 0 && r.h == 0);
  r = saf_blit_cel_rect(&s, 3, 1, -1);
  CHECK(r.w == 0 && r.h == 0);
}

static void test_fills(void) {
  saf_blit_state st;
  surface(&sa, 8, 8, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_rect all = R(0, 0, 8, 8);
  /* the shipped framework rounds an opaque fill with the mask: 255 stays 255 */
  saf_blit_fill_rect(&st, &sa.d, &all);
  CHECK(at(&sa, 0, 0) == 0x00ffffffu);
  st.color = 0xffc86432u;
  saf_blit_fill_rect(&st, &sa.d, &all);
  CHECK(at(&sa, 3, 3) == 0x00c86432u);
  /* and a translucent one with 0x80, and the destination with the mask */
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0x000000ffu);
  st.color = 0x80ff0000u;
  saf_blit_rect r = R(0, 0, 4, 4);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x00800080u);
  /* 1.3 packs an opaque fill as (c * mask) >> 8 on a 32-bit display: 255 becomes 254 */
  surface(&sa, 8, 8, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  saf_blit_fill_rect(&st, &sa.d, &all);
  CHECK(at(&sa, 0, 0) == 0x00fefefeu && at(&sa, 7, 7) == 0x00fefefeu);
  st.color = 0xffc86432u;
  saf_blit_fill_rect(&st, &sa.d, &all);
  CHECK(at(&sa, 3, 3) == 0x00c76331u);
  saf_blit_clear_rect(&st, &sa.d, &all);
  CHECK(count_not(&sa, 0) == 0);
  st.color = 0x80ff0000u;
  saf_blit_fill_rect(&st, &sa.d, &all);
  CHECK(at(&sa, 1, 1) == 0x007f0000u);
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0x000000ffu);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.color = 0x80ff0000u;
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x007f007fu);
  /* additive: the colour times its alpha, added and capped */
  surface(&sa, 2, 1, SAF_BLIT_SCREEN32, 0x00102030u);
  saf_blit_state_init(&st, &sa.d);
  st.color = 0xff404040u;
  st.draw_mode = SAF_BLIT_ADDITIVE;
  sa.px32[1] = 0x00f0f0f0u;
  r = R(0, 0, 2, 1);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x00506070u && at(&sa, 1, 0) == 0x00ffffffu);
  /* alpha 0 draws nothing */
  st.color = 0x00ffffffu;
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x00506070u);

  /* translation and clip */
  surface(&sa, 8, 8, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_translate(&st, 2, 2);
  saf_blit_rect c = R(0, 0, 3, 3);
  saf_blit_clip(&st, &c);
  r = R(-5, -5, 100, 100);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(count_not(&sa, 0) == 9 && at(&sa, 2, 2) != 0 && at(&sa, 4, 4) != 0 && at(&sa, 5, 5) == 0 &&
        at(&sa, 1, 1) == 0);

  /* a clip the caller set past the destination is still bounded by it */
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  st.clip = R(-10, -10, 100, 100);
  r = R(-10, -10, 100, 100);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(count_not(&sa, 0) == 16);

  /* an outline covers w + 1 by h + 1; a 0 by 0 one fills its pixel twice */
  surface(&sa, 8, 8, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  r = R(1, 1, 3, 2);
  saf_blit_draw_rect(&st, &sa.d, &r);
  CHECK(count_not(&sa, 0) == 10 && at(&sa, 4, 3) != 0 && at(&sa, 2, 2) == 0 && at(&sa, 1, 2) != 0 &&
        at(&sa, 4, 2) != 0);
  surface(&sa, 2, 2, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.color = 0x80ff0000u;
  r = R(0, 0, 0, 0);
  saf_blit_draw_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x00be0000u && count_not(&sa, 0) == 1);

  /* an image with alpha takes MemoryImage's fill, which keeps alpha */
  surface(&sa, 2, 1, SAF_BLIT_IMAGE32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.color = 0x80ff0000u;
  r = R(0, 0, 2, 1);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0x80fe0000u);

  /* 565 */
  surface(&sa, 2, 1, SAF_BLIT_SCREEN16, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 0, 0) == 0xffffu);

  /* a kind it doesn't know draws nothing */
  surface(&sa, 2, 1, SAF_BLIT_SCREEN32, 0);
  sa.d.kind = 0;
  saf_blit_state_init(&st, &sa.d);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(sa.px32[0] == 0 && sa.px32[1] == 0);
}

static const uint32_t row4[4] = {0xff102030u, 0x00abcdefu, 0x80ff8040u, 0xffffffffu};

static void test_blits(void) {
  saf_blit_state st;
  saf_blit_source s = sprite(4, 1, row4);
  CHECK(s.flags == (SAF_BLIT_SRC_HAS_ALPHA | SAF_BLIT_SRC_HAS_TRANS));
  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0xff102030u && at(&sa, 1, 0) == 0x00204060u && at(&sa, 2, 0) == 0x80906050u &&
        at(&sa, 3, 0) == 0xffffffffu);

  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  st.color = 0xff808080u;
  st.flags = SAF_BLIT_COLORIZE;
  saf_blit_blit(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0x00081018u && at(&sa, 1, 0) == 0x00204060u && at(&sa, 2, 0) == 0x00504040u &&
        at(&sa, 3, 0) == 0x007f7f7fu);

  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  st.draw_mode = SAF_BLIT_ADDITIVE;
  saf_blit_blit(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0x00306090u && at(&sa, 1, 0) == 0x00204060u && at(&sa, 2, 0) == 0x00a08080u &&
        at(&sa, 3, 0) == 0x00ffffffu);

  /* mirrored, whole and clipped */
  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit_mirror(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0xffffffffu && at(&sa, 1, 0) == 0x80906050u && at(&sa, 2, 0) == 0x00204060u &&
        at(&sa, 3, 0) == 0xff102030u);
  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_rect c = R(1, 0, 2, 1);
  saf_blit_clip(&st, &c);
  saf_blit_blit_mirror(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0x00204060u && at(&sa, 1, 0) == 0x80906050u && at(&sa, 2, 0) == 0x00204060u &&
        at(&sa, 3, 0) == 0x00204060u);
  /* the same clip, not mirrored, and a source rect */
  surface(&sa, 4, 1, SAF_BLIT_SCREEN32, 0x00204060u);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_clip(&st, &c);
  saf_blit_rect sr = R(2, 0, 2, 1);
  saf_blit_blit(&st, &sa.d, &s, 0, 0, &sr);
  CHECK(at(&sa, 0, 0) == 0x00204060u && at(&sa, 1, 0) == 0xffffffffu && at(&sa, 2, 0) == 0x00204060u);
  sr = R(3, 0, 2, 1); /* past the image's edge: nothing */
  saf_blit_blit(&st, &sa.d, &s, 0, 0, &sr);
  CHECK(at(&sa, 1, 0) == 0xffffffffu);

  /* an image with alpha as the destination: MemoryImage's blend. Even an opaque source pixel
   * comes out a step darker, (c * 255) >> 8, which 1.3's source notes as a rounding TODO */
  surface(&sa, 4, 1, SAF_BLIT_IMAGE32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0xff0f1f2fu && at(&sa, 1, 0) == 0 && at(&sa, 2, 0) == 0x80fe7f3fu);

  /* 565 */
  surface(&sa, 4, 1, SAF_BLIT_SCREEN16, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit(&st, &sa.d, &s, 0, 0, NULL);
  CHECK(at(&sa, 3, 0) == 0xffffu && at(&sa, 2, 0) == 0x8204u && at(&sa, 1, 0) == 0);

  /* a display surface read as a source is opaque whatever its top byte holds */
  static const uint32_t screen[2] = {0x00112233u, 0x7f445566u};
  saf_blit_source sc = sprite(2, 1, screen);
  sc.flags = SAF_BLIT_SRC_NO_ALPHA;
  surface(&sa, 2, 1, SAF_BLIT_SCREEN32, 0x00abcdefu);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit(&st, &sa.d, &sc, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0xff112233u && at(&sa, 1, 0) == 0xff445566u);
  surface(&sa, 2, 1, SAF_BLIT_SCREEN32, 0x00abcdefu);
  saf_blit_blit_mirror(&st, &sa.d, &sc, 0, 0, NULL);
  CHECK(at(&sa, 0, 0) == 0xff445566u && at(&sa, 1, 0) == 0xff112233u);

  /* cels: the second cel of a two-cel strip */
  static const uint32_t strip[8] = {0xff000001u, 0xff000002u, 0xff000003u, 0xff000004u,
                                    0xff000005u, 0xff000006u, 0xff000007u, 0xff000008u};
  saf_blit_source stp = sprite(4, 2, strip);
  surface(&sa, 2, 2, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit_cel(&st, &sa.d, &stp, 0, 0, 2, 1, 1);
  CHECK(at(&sa, 0, 0) == 0xff000003u && at(&sa, 1, 1) == 0xff000008u);
  saf_blit_blit_cel(&st, &sa.d, &stp, 0, 0, 2, 1, 2);
  CHECK(at(&sa, 0, 0) == 0xff000003u);

  /* rows wider than one chunk, mirrored, with pitch padding */
  static uint32_t wide[2 * 600];
  for (int i = 0; i < 2 * 600; i++) wide[i] = 0xff000000u | (uint32_t)i;
  saf_blit_source ws;
  ws.pixels = wide;
  ws.pitch = 600 * 4;
  ws.w = 590;
  ws.h = 2;
  ws.flags = 0;
  surface(&sb, 590, 2, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sb.d);
  saf_blit_blit_mirror(&st, &sb.d, &ws, 0, 0, NULL);
  int ok = 1;
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 590; x++) ok &= at(&sb, x, y) == (0xff000000u | (uint32_t)(y * 600 + 589 - x));
  CHECK(ok);
}

static void test_stretch_and_box(void) {
  saf_blit_state st;
  static const uint32_t abcd[4] = {0xff0000a0u, 0xff0000b0u, 0xff0000c0u, 0xff0000d0u};
  saf_blit_source s = sprite(4, 1, abcd);
  surface(&sa, 8, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.flags = SAF_BLIT_FAST_STRETCH;
  saf_blit_rect dr = R(0, 0, 8, 1);
  saf_blit_stretch(&st, &sa.d, &s, &dr, NULL, 0);
  uint32_t want[8] = {0xa0, 0xa0, 0xb0, 0xb0, 0xc0, 0xc0, 0xd0, 0xd0};
  for (int i = 0; i < 8; i++) CHECK(at(&sa, i, 0) == (0xff000000u | want[i]));
  saf_blit_stretch(&st, &sa.d, &s, &dr, NULL, 1);
  for (int i = 0; i < 8; i++) CHECK(at(&sa, i, 0) == (0xff000000u | want[7 - i]));
  /* clipped on the left, then mirrored and clipped on the right */
  surface(&sa, 8, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.flags = SAF_BLIT_FAST_STRETCH;
  saf_blit_rect c = R(3, 0, 5, 1);
  saf_blit_clip(&st, &c);
  saf_blit_stretch(&st, &sa.d, &s, &dr, NULL, 0);
  CHECK(at(&sa, 2, 0) == 0 && at(&sa, 3, 0) == 0xff0000b0u && at(&sa, 4, 0) == 0xff0000c0u &&
        at(&sa, 7, 0) == 0xff0000d0u);
  surface(&sa, 8, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  c = R(0, 0, 5, 1);
  saf_blit_clip(&st, &c);
  saf_blit_stretch(&st, &sa.d, &s, &dr, NULL, 1);
  CHECK(at(&sa, 0, 0) == 0xff0000d0u && at(&sa, 2, 0) == 0xff0000c0u && at(&sa, 4, 0) == 0xff0000b0u &&
        at(&sa, 5, 0) == 0);
  /* three into two: steps of 1.5 */
  saf_blit_rect src3 = R(0, 0, 3, 1);
  surface(&sa, 2, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  st.flags = SAF_BLIT_FAST_STRETCH;
  saf_blit_rect d2 = R(0, 0, 2, 1);
  saf_blit_stretch(&st, &sa.d, &s, &d2, &src3, 0);
  CHECK(at(&sa, 0, 0) == 0xff0000a0u && at(&sa, 1, 0) == 0xff0000b0u);
  /* four into three, steps of 4/3: the default reads in the middle of each step, the shipped
   * framework at its end, 1.3 at its start; mirrored, the same pixels from the right */
  surface(&sa, 3, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  st.flags = SAF_BLIT_FAST_STRETCH;
  saf_blit_rect d3 = R(0, 0, 3, 1);
  saf_blit_stretch(&st, &sa.d, &s, &d3, NULL, 0);
  CHECK(at(&sa, 0, 0) == 0xff0000a0u && at(&sa, 1, 0) == 0xff0000b0u && at(&sa, 2, 0) == 0xff0000d0u);
  saf_blit_stretch(&st, &sa.d, &s, &d3, NULL, 1);
  CHECK(at(&sa, 0, 0) == 0xff0000d0u && at(&sa, 1, 0) == 0xff0000b0u && at(&sa, 2, 0) == 0xff0000a0u);
  st.sample = SAF_BLIT_SAMPLE_SHIPPED;
  saf_blit_stretch(&st, &sa.d, &s, &d3, NULL, 0);
  CHECK(at(&sa, 0, 0) == 0xff0000b0u && at(&sa, 1, 0) == 0xff0000c0u && at(&sa, 2, 0) == 0xff0000d0u);
  st.sample = SAF_BLIT_SAMPLE_13;
  saf_blit_stretch(&st, &sa.d, &s, &d3, NULL, 0);
  CHECK(at(&sa, 0, 0) == 0xff0000a0u && at(&sa, 1, 0) == 0xff0000b0u && at(&sa, 2, 0) == 0xff0000c0u);
  /* the shipped walk's last read in a row is one past the rect: here the start of the next
   * row, and past the end of the source the row's own last pixel */
  static const uint32_t two_rows[4] = {0xff000001u, 0xff000002u, 0xff000003u, 0xff000004u};
  saf_blit_source tr = sprite(2, 2, two_rows);
  surface(&sa, 2, 2, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  st.flags = SAF_BLIT_FAST_STRETCH;
  st.sample = SAF_BLIT_SAMPLE_SHIPPED;
  saf_blit_rect d22 = R(0, 0, 2, 2);
  saf_blit_stretch(&st, &sa.d, &tr, &d22, NULL, 0);
  CHECK(at(&sa, 0, 0) == 0xff000002u && at(&sa, 1, 0) == 0xff000003u && at(&sa, 0, 1) == 0xff000004u &&
        at(&sa, 1, 1) == 0xff000004u);

  /* the filtered stretch: an opaque grey comes out grey in every mode, growing and shrinking,
   * on a display and in an empty image with alpha */
  static uint32_t grey[36];
  for (int i = 0; i < 36; i++) grey[i] = 0xff808080u;
  saf_blit_source g6 = sprite(6, 6, grey);
  for (int mode = SAF_BLIT_FILTER_PREMUL; mode <= SAF_BLIT_FILTER_13; mode++) {
    for (int k = 0; k < 2; k++) {
      for (int big = 0; big < 2; big++) {
        surface(&sa, big ? 13 : 4, big ? 9 : 5, k ? SAF_BLIT_IMAGE32 : SAF_BLIT_SCREEN32, 0);
        saf_blit_state_init(&st, &sa.d);
        st.filter = (uint8_t)mode;
        saf_blit_rect whole = R(0, 0, sa.d.w, sa.d.h);
        saf_blit_stretch(&st, &sa.d, &g6, &whole, NULL, 0);
        CHECK(all_grey(&sa, 0x80));
      }
    }
  }

  /* nine-slice: a 3 by 3 source into 5 by 4 */
  uint32_t nine[9];
  for (int i = 0; i < 9; i++) nine[i] = 0xff000000u | (uint32_t)(i + 1);
  saf_blit_source box = sprite(3, 3, nine);
  surface(&sa, 5, 4, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_rect bd = R(0, 0, 5, 4);
  saf_blit_nine_slice(&st, &sa.d, &box, NULL, &bd);
  static const uint32_t expect[4][5] = {{1, 2, 2, 2, 3}, {4, 5, 5, 5, 6}, {4, 5, 5, 5, 6}, {7, 8, 8, 8, 9}};
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 5; x++) CHECK(at(&sa, x, y) == (0xff000000u | expect[y][x]));
}

static void test_lines_and_polys(void) {
  saf_blit_state st;
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_line(&st, &sa.d, 0, 0, 4, 2);
  CHECK(count_not(&sa, 0) == 5 && at(&sa, 0, 0) == 0x00fefefeu && at(&sa, 1, 0) && at(&sa, 2, 1) && at(&sa, 3, 1) &&
        at(&sa, 4, 2));
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_rect c = R(0, 0, 4, 4);
  saf_blit_clip(&st, &c);
  saf_blit_line(&st, &sa.d, -2, -2, 5, 5);
  CHECK(count_not(&sa, 0) == 4 && at(&sa, 0, 0) && at(&sa, 1, 1) && at(&sa, 2, 2) && at(&sa, 3, 3));
  /* reversed ends draw the same pixels */
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_line(&st, &sa.d, 4, 2, 0, 0);
  CHECK(count_not(&sa, 0) == 5 && at(&sa, 2, 1) && at(&sa, 4, 2));
  /* translucent sloped pixel */
  surface(&sa, 3, 2, SAF_BLIT_SCREEN32, 0x000000ffu);
  saf_blit_state_init(&st, &sa.d);
  st.color = 0x80ff0000u;
  saf_blit_line(&st, &sa.d, 0, 0, 2, 1);
  CHECK(at(&sa, 0, 0) == 0x007f007fu);
  /* level line: a fill */
  surface(&sa, 6, 1, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  saf_blit_line(&st, &sa.d, 4, 0, 1, 0);
  CHECK(count_not(&sa, 0) == 4 && at(&sa, 1, 0) == 0x00fefefeu && at(&sa, 4, 0) && !at(&sa, 5, 0));

  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  static const int32_t square[8] = {1, 1, 4, 1, 4, 4, 1, 4};
  saf_blit_poly_fill(&st, &sa.d, square, 4, 1);
  CHECK(count_not(&sa, 0) == 9 && at(&sa, 1, 1) && at(&sa, 3, 3) && !at(&sa, 4, 4));
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  static const int32_t tri[6] = {0, 0, 4, 0, 0, 4};
  saf_blit_poly_fill(&st, &sa.d, tri, 3, 1);
  CHECK(count_not(&sa, 0) == 10 && at(&sa, 3, 0) && !at(&sa, 4, 0) && at(&sa, 2, 1) && !at(&sa, 3, 1) &&
        at(&sa, 0, 3) && !at(&sa, 1, 3));
}

/* Every line from a spread of ends stays inside the clip. The first is one that stepped along a
 * row past the clip's right edge, and past the end of the image. Ported from the Sandbox core's
 * test_line_clip. */
static void test_line_clip(void) {
  saf_blit_rect clip = {13, 20, 51, 2};
  int outside = 0, inside = 0;
  uint32_t seed = 7;
  for (int i = 0; i < 4000; i++) {
    int32_t a[4] = {36, 22, 113, 21};
    if (i) {
      for (int k = 0; k < 4; k++) seed = seed * 1103515245u + 12345u, a[k] = (int32_t)((seed >> 16) % 200) - 60;
      clip.x = i % 13, clip.y = i % 21, clip.w = 1 + i % 51, clip.h = 1 + i % 27;
    }
    /* a 64 by 48 image at the start of a buffer twice its size, so a write past its end lands in
     * pixels the check can see */
    surface(&sa, 64, 96, SAF_BLIT_IMAGE32, 0);
    sa.d.h = 48;
    saf_blit_state st;
    saf_blit_state_init(&st, &sa.d);
    saf_blit_set_clip(&st, &sa.d, &clip);
    st.color = 0xffffffffu;
    saf_blit_line(&st, &sa.d, a[0], a[1], a[2], a[3]);
    for (int y = 0; y < 96; y++) {
      for (int x = 0; x < 64; x++) {
        if (!sa.px32[y * 64 + x]) continue;
        int in = x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h && y < 48;
        if (in) inside++;
        else outside++;
      }
    }
  }
  CHECK(outside == 0 && inside > 1000);
}

/* Rects and translations near the ends of the int32 range draw nothing outside the destination. */
static void test_extreme_coords(void) {
  static const int32_t v[] = {INT32_MIN, INT32_MIN + 5, -100000, -5, 0, 5, 100000, INT32_MAX - 5, INT32_MAX};
  saf_blit_source s = sprite(4, 1, row4);
  int outside = 0;
  for (int i = 0; i < 9; i++) {
    for (int j = 0; j < 9; j++) {
      surface(&sa, 16, 32, SAF_BLIT_IMAGE32, 0);
      sa.d.h = 16;
      saf_blit_state st;
      saf_blit_state_init(&st, &sa.d);
      st.color = 0xffffffffu;
      saf_blit_rect r = {v[i], v[j], INT32_MAX, INT32_MAX};
      saf_blit_fill_rect(&st, &sa.d, &r);
      saf_blit_line(&st, &sa.d, v[i], v[j], v[j], v[i]);
      st.tx = v[i];
      st.ty = v[j];
      saf_blit_rect r2 = {INT32_MAX - 3, INT32_MAX - 3, 100, 100};
      saf_blit_fill_rect(&st, &sa.d, &r2);
      saf_blit_blit(&st, &sa.d, &s, INT32_MAX - 2, INT32_MIN + 2, NULL);
      for (int k = 16 * 16; k < 16 * 32; k++) outside += sa.px32[k] != 0;
    }
  }
  CHECK(outside == 0);
}

static void test_rotated(void) {
  saf_blit_state st;
  /* At angle 0 on whole pixels each pixel reads one source pixel at a weight of 254. 1.3's
   * bounds on the source point leave out the first and last columns and the last row, so a 3
   * by 3 source draws two pixels. */
  static const uint32_t px[9] = {0xff102030u, 0xff405060u, 0xff708090u, 0xffa0b0c0u, 0xffd0e0f0u,
                                 0xff010203u, 0xff040506u, 0xff070809u, 0xff0a0b0cu};
  saf_blit_source s = sprite(3, 3, px);
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  modes_13(&st);
  saf_blit_blit_f(&st, &sa.d, &s, 1.0f, 1.0f, NULL);
  CHECK(count_not(&sa, 0) == 2 && at(&sa, 2, 1) == 0x003f4f5fu && at(&sa, 2, 2) == 0x00cedeeeu);

  /* With the default modes a whole-number position draws every pixel, as saf_blit_blit does. */
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0);
  surface(&sb, 4, 4, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit_f(&st, &sa.d, &s, 1.0f, 1.0f, NULL);
  saf_blit_blit(&st, &sb.d, &s, 1, 1, NULL);
  CHECK(count_not(&sa, 0) == 9 && memcmp(sa.px32, sb.px32, 16 * sizeof sa.px32[0]) == 0);

  /* A rect below the top of a wider image, into an image with alpha. 1.3 finds its first row with
   * the rect's width as the stride and reads transparent pixels above it, so nothing draws; the
   * default reads the rect. */
  {
    uint32_t big[8 * 8];
    for (int i = 0; i < 64; i++) big[i] = 0;
    for (int yy = 2; yy < 5; yy++)
      for (int xx = 2; xx < 5; xx++) big[yy * 8 + xx] = 0xffff0000u;
    saf_blit_source sbig = sprite(8, 8, big);
    saf_blit_rect r = R(2, 2, 3, 3);
    surface(&sa, 8, 8, SAF_BLIT_IMAGE32, 0);
    saf_blit_state_init(&st, &sa.d);
    modes_13(&st);
    saf_blit_blit_f(&st, &sa.d, &sbig, 1.0f, 1.0f, &r);
    CHECK(count_not(&sa, 0) == 0);
    surface(&sa, 8, 8, SAF_BLIT_IMAGE32, 0);
    saf_blit_state_init(&st, &sa.d);
    saf_blit_blit_f(&st, &sa.d, &sbig, 1.0f, 1.0f, &r);
    surface(&sb, 8, 8, SAF_BLIT_IMAGE32, 0);
    saf_blit_blit(&st, &sb.d, &sbig, 1, 1, &r);
    CHECK(count_not(&sa, 0) == 9 && memcmp(sa.px32, sb.px32, 64 * sizeof sa.px32[0]) == 0);
    /* the rotated draw reads the same rows by default */
    surface(&sa, 8, 8, SAF_BLIT_IMAGE32, 0);
    saf_blit_blit_rotated(&st, &sa.d, &sbig, 2.0f, 2.0f, 0.3, 1.5f, 1.5f, &r);
    int red = 0;
    for (int i = 0; i < 64; i++) red += (sa.px32[i] & 0x00ff0000u) != 0;
    CHECK(red > 0);
  }

  /* Half a pixel across: an opaque 2 by 1 white sprite covers three columns, the outer two at
   * half alpha and the middle one fully, all three the same color. */
  {
    static const uint32_t two[2] = {0xffffffffu, 0xffffffffu};
    saf_blit_source s2 = sprite(2, 1, two);
    surface(&sa, 6, 3, SAF_BLIT_IMAGE32, 0);
    saf_blit_state_init(&st, &sa.d);
    saf_blit_blit_f(&st, &sa.d, &s2, 1.5f, 1.0f, NULL);
    CHECK(count_not(&sa, 0) == 3);
    CHECK((at(&sa, 1, 1) >> 24) == 128 && (at(&sa, 2, 1) >> 24) == 255 && (at(&sa, 3, 1) >> 24) == 128);
    CHECK((at(&sa, 1, 1) & 0xffffffu) == (at(&sa, 2, 1) & 0xffffffu) &&
          (at(&sa, 3, 1) & 0xffffffu) == (at(&sa, 2, 1) & 0xffffffu));
    /* the translation applies, and the clip holds; the clip is given in translated coordinates,
     * so it ends at x = 3 on the destination */
    surface(&sa, 6, 3, SAF_BLIT_IMAGE32, 0);
    saf_blit_translate(&st, 1, 0);
    saf_blit_rect c = R(0, 0, 2, 3);
    saf_blit_clip(&st, &c);
    saf_blit_blit_f(&st, &sa.d, &s2, 0.5f, 1.0f, NULL);
    CHECK(count_not(&sa, 0) == 2 && (at(&sa, 1, 1) >> 24) == 128 && (at(&sa, 2, 1) >> 24) == 255);
  }
  /* bad input draws nothing */
  surface(&sa, 4, 4, SAF_BLIT_SCREEN32, 0);
  saf_blit_blit_rotated(&st, &sa.d, NULL, 0, 0, 0.5, 1, 1, NULL);
  saf_blit_rect outside = R(2, 2, 2, 2);
  saf_blit_blit_rotated(&st, &sa.d, &s, 0, 0, 0.5, 1, 1, &outside);
  saf_blit_blit_rotated(&st, &sa.d, &s, 0, 0, 0.0 / 0.0, 1, 1, NULL);
  saf_blit_blit_f(&st, &sa.d, &s, 1e30f, -1e30f, NULL);
  CHECK(count_not(&sa, 0) == 0);
}

static void test_matrix_and_triangles(void) {
  saf_blit_state st;
  static const uint32_t px[9] = {0xff000001u, 0xff000002u, 0xff000003u, 0xff000004u, 0xff000005u,
                                 0xff000006u, 0xff000007u, 0xff000008u, 0xff000009u};
  saf_blit_source s = sprite(3, 3, px);
  /* The identity centered on (2.5, 2.5) puts the corners at 0.5 and 3.5 once BltMatrixHelper
   * takes off its half pixel, so pixels 1 to 3 each way sample texel centers: a plain copy. */
  saf_blit_matrix id = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_blit_matrix(&st, &sa.d, &s, &id, 2.5f, 2.5f, NULL);
  CHECK(count_not(&sa, 0) == 9 && at(&sa, 1, 1) == 0xff000001u && at(&sa, 3, 1) == 0xff000003u &&
        at(&sa, 3, 3) == 0xff000009u);
  /* additive draws the same, as 1.3's triangle code has no additive mode */
  surface(&sb, 6, 6, SAF_BLIT_SCREEN32, 0);
  st.draw_mode = SAF_BLIT_ADDITIVE;
  saf_blit_blit_matrix(&st, &sb.d, &s, &id, 2.5f, 2.5f, NULL);
  CHECK(memcmp(sa.px32, sb.px32, 36 * 4) == 0);
  /* the clip's last column and row are never drawn */
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sa.d);
  saf_blit_rect c = R(0, 0, 3, 3);
  saf_blit_clip(&st, &c);
  saf_blit_blit_matrix(&st, &sa.d, &s, &id, 2.5f, 2.5f, NULL);
  CHECK(count_not(&sa, 0) == 1 && at(&sa, 1, 1) == 0xff000001u);
  /* the same copy as two triangles */
  saf_blit_tri_vertex tris[2][3] = {{{0.5f, 0.5f, 0, 0, 0}, {3.5f, 0.5f, 1, 0, 0}, {0.5f, 3.5f, 0, 1, 0}},
                                    {{3.5f, 0.5f, 1, 0, 0}, {3.5f, 3.5f, 1, 1, 0}, {0.5f, 3.5f, 0, 1, 0}}};
  surface(&sb, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_state_init(&st, &sb.d);
  saf_blit_triangles(&st, &sb.d, &s, (const saf_blit_tri_vertex(*)[3])tris, 2);
  CHECK(count_not(&sb, 0) == 9 && at(&sb, 2, 2) == 0xff000005u);
  /* bad input draws nothing */
  surface(&sa, 6, 6, SAF_BLIT_SCREEN32, 0);
  saf_blit_blit_matrix(&st, &sa.d, &s, NULL, 2.5f, 2.5f, NULL);
  saf_blit_blit_matrix(&st, &sa.d, NULL, &id, 2.5f, 2.5f, NULL);
  saf_blit_triangles(&st, &sa.d, &s, NULL, 2);
  saf_blit_triangles(NULL, &sa.d, &s, (const saf_blit_tri_vertex(*)[3])tris, 2);
  CHECK(count_not(&sa, 0) == 0);
}

/* SAF_BLIT_SCREEN32_OPAQUE draws as a 32-bit display and writes 0xff in the top byte. The
 * goldens check every draw against SAF_BLIT_SCREEN32 (opaque_matches); these are the clear,
 * which no golden scene has, and a fill, a line and a blit by hand. */
static void test_opaque(void) {
  saf_blit_state st;
  surface(&sa, 8, 8, SAF_BLIT_SCREEN32_OPAQUE, 0xff102030u);
  saf_blit_state_init(&st, &sa.d);
  st.color = 0xffff0000u;
  saf_blit_rect r = R(1, 1, 3, 3);
  saf_blit_fill_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 2, 2) == 0xffff0000u && at(&sa, 0, 0) == 0xff102030u);
  st.color = 0x8000ff00u;
  saf_blit_line(&st, &sa.d, 0, 7, 7, 0);
  CHECK(at(&sa, 6, 1) >> 24 == 0xffu && (at(&sa, 6, 1) & 0xff00u) != 0);
  st.color = 0xffffffffu;
  saf_blit_source src = sprite(4, 1, row4);
  saf_blit_blit(&st, &sa.d, &src, 0, 6, NULL);
  CHECK(at(&sa, 0, 6) == 0xff102030u && at(&sa, 2, 6) >> 24 == 0xffu && at(&sa, 3, 6) == 0xffffffffu);
  saf_blit_clear_rect(&st, &sa.d, &r);
  CHECK(at(&sa, 2, 2) == 0xff000000u);
  CHECK(count_not(&sa, 0) == 64);
  for (int32_t i = 0; i < 64; i++) CHECK(sa.px32[i] >> 24 == 0xffu);
}

/* SAF_BLIT_IMAGE32_OPAQUE: an uncolored normal blit copies opaque pixels and writes translucent
 * ones opaque (MI_NormalBlt.inc's run-length branch); anything else is SAF_BLIT_IMAGE32's. */
static void test_image_opaque(void) {
  saf_blit_state st;
  saf_blit_source src = sprite(4, 1, row4);
  for (int arith13 = 0; arith13 < 2; arith13++) {
    surface(&sa, 4, 1, SAF_BLIT_IMAGE32_OPAQUE, 0xff404040u);
    saf_blit_state_init(&st, &sa.d);
    if (arith13) modes_13(&st);
    saf_blit_blit(&st, &sa.d, &src, 0, 0, NULL);
    CHECK(at(&sa, 0, 0) == 0xff102030u);
    CHECK(at(&sa, 1, 0) == 0xff404040u);
    CHECK(at(&sa, 2, 0) == 0xff9f6040u);
    CHECK(at(&sa, 3, 0) == 0xffffffffu);
  }
  /* colored, additive and mirrored blits and fills draw as into SAF_BLIT_IMAGE32 */
  for (int c = 0; c < 4; c++) {
    surface(&sa, 4, 1, SAF_BLIT_IMAGE32_OPAQUE, 0xff404040u);
    surface(&sb, 4, 1, SAF_BLIT_IMAGE32, 0xff404040u);
    saf_blit_state_init(&st, &sa.d);
    modes_13(&st);
    if (c == 0) {
      st.flags = SAF_BLIT_COLORIZE;
      st.color = 0xc0ff8080u;
    }
    if (c == 1) st.draw_mode = SAF_BLIT_ADDITIVE;
    saf_blit_rect r = R(0, 0, 3, 1);
    for (int k = 0; k < 2; k++) {
      Surface* t = k ? &sb : &sa;
      if (c == 2) saf_blit_blit_mirror(&st, &t->d, &src, 0, 0, NULL);
      else if (c == 3) saf_blit_fill_rect(&st, &t->d, &r);
      else saf_blit_blit(&st, &t->d, &src, 0, 0, NULL);
    }
    for (int32_t x = 0; x < 4; x++) CHECK(at(&sa, x, 0) == at(&sb, x, 0));
  }
}

/* ---- against the goldens ------------------------------------------------------------------ */

#define SRC_MAX_PIXELS (24 * 11)

static uint32_t golden_pixels[GOLDEN_SOURCES][SRC_MAX_PIXELS];

/* The golden sources. The PAL source is expanded through its palette, and its flags come from
 * the whole palette, as 1.3's CommitBits judges a palettized image. */
static void golden_sources(saf_blit_source* out) {
  static uint32_t palette[256];
  for (uint32_t i = 0; i < 256; i++) palette[i] = golden_palette(i);
  for (int src = 0; src < GOLDEN_SOURCES; src++) {
    int32_t w = golden_src_size[src][0], h = golden_src_size[src][1];
    for (int32_t y = 0; y < h; y++)
      for (int32_t x = 0; x < w; x++) {
        uint32_t v = golden_src_pixel(src, x, y);
        golden_pixels[src][y * w + x] = src == GOLDEN_SRC_PAL ? palette[v] : v;
      }
    out[src].pixels = golden_pixels[src];
    out[src].pitch = w * 4;
    out[src].w = w;
    out[src].h = h;
    out[src].flags = src == GOLDEN_SRC_PAL ? saf_blit_scan(palette, 256 * 4, 256, 1)
                                           : saf_blit_scan(golden_pixels[src], w * 4, w, h);
  }
}

static const int32_t golden_kind[GOLDEN_KINDS] = {SAF_BLIT_SCREEN32, SAF_BLIT_SCREEN16, SAF_BLIT_IMAGE32};

static void golden_dest(Surface* s, int k) {
  surface(s, GOLDEN_W, GOLDEN_H, golden_kind[k], 0);
  for (int32_t y = 0; y < GOLDEN_H; y++)
    for (int32_t x = 0; x < GOLDEN_W; x++) {
      uint32_t v = golden_dst_pixel(k, x, y);
      if (k == GOLDEN_SCREEN16) s->px16[y * GOLDEN_W + x] = (uint16_t)v;
      else s->px32[y * GOLDEN_W + x] = v;
    }
}

static void golden_draw(saf_blit_state* st, const saf_blit_dest* d, const GoldenScene* scene,
                        const saf_blit_source* sources) {
  for (const GoldenOp* op = scene->ops; op->op != GOLDEN_END; op++) {
    const int32_t* a = op->a;
    saf_blit_rect r = R(a[0], a[1], a[2], a[3]);
    switch (op->op) {
      case GOLDEN_TRANSLATE: saf_blit_translate(st, a[0], a[1]); break;
      case GOLDEN_CLIP: saf_blit_clip(st, &r); break;
      case GOLDEN_FAST:
        if (a[0]) st->flags |= SAF_BLIT_FAST_STRETCH;
        else st->flags &= (uint8_t)~SAF_BLIT_FAST_STRETCH;
        break;
      case GOLDEN_FILL: saf_blit_fill_rect(st, d, &r); break;
      case GOLDEN_RECT: saf_blit_draw_rect(st, d, &r); break;
      case GOLDEN_LINE: saf_blit_line(st, d, a[0], a[1], a[2], a[3]); break;
      case GOLDEN_POLY: saf_blit_poly_fill(st, d, &golden_points[a[2]][0], (uint32_t)a[0], a[1] != 0); break;
      case GOLDEN_BLIT:
      case GOLDEN_MIRROR: {
        saf_blit_rect src = R(a[3], a[4], a[5], a[6]);
        const saf_blit_rect* sp = a[5] ? &src : NULL;
        if (op->op == GOLDEN_BLIT) saf_blit_blit(st, d, &sources[a[0]], a[1], a[2], sp);
        else saf_blit_blit_mirror(st, d, &sources[a[0]], a[1], a[2], sp);
        break;
      }
      case GOLDEN_CEL: {
        /* the strip is the only source with cels: three across */
        int32_t cols = a[0] == GOLDEN_SRC_STRIP ? 3 : 1;
        saf_blit_blit_cel(st, d, &sources[a[0]], a[1], a[2], cols, 1, a[3]);
        break;
      }
      case GOLDEN_STRETCH:
      case GOLDEN_STRETCH_MIR: {
        saf_blit_rect dst = R(a[1], a[2], a[3], a[4]);
        saf_blit_rect src = R(a[5], a[6], a[7], a[8]);
        saf_blit_stretch(st, d, &sources[a[0]], &dst, a[7] ? &src : NULL, op->op == GOLDEN_STRETCH_MIR);
        break;
      }
      case GOLDEN_BOX: {
        saf_blit_rect dst = R(a[1], a[2], a[3], a[4]);
        saf_blit_rect src = R(0, 0, sources[a[0]].w, sources[a[0]].h);
        saf_blit_nine_slice(st, d, &sources[a[0]], &src, &dst);
        break;
      }
      default: break;
    }
  }
}

static saf_blit_rect xop_rect(const saf_blit_source* src, const int32_t* i) {
  return i[2] ? R(i[0], i[1], i[2], i[3]) : R(0, 0, src->w, src->h);
}

static void golden_xform_draw(saf_blit_state* st, const saf_blit_dest* d, const GoldenXScene* scene,
                              const saf_blit_source* sources) {
  for (const GoldenXOp* op = scene->ops; op->op != GX_END; op++) {
    const int32_t* i = op->i;
    const float* f = op->f;
    const saf_blit_source* src = &sources[op->src];
    saf_blit_rect r = xop_rect(src, i);
    const saf_blit_rect* rp = i[2] ? &r : NULL;
    switch (op->op) {
      case GX_TRANSLATE: saf_blit_translate(st, i[0], i[1]); break;
      case GX_CLIP: {
        saf_blit_rect c = R(i[0], i[1], i[2], i[3]);
        saf_blit_clip(st, &c);
        break;
      }
      case GX_LINEAR:
        if (i[0]) st->flags |= SAF_BLIT_LINEAR_BLEND;
        else st->flags &= (uint8_t)~SAF_BLIT_LINEAR_BLEND;
        break;
      case GX_ROTATE:
        /* the center each of Graphics' overloads picks */
        if (op->form == GX_ROT_CENTER)
          saf_blit_blit_rotated(st, d, src, f[0], f[1], op->rot, f[2], f[3], rp);
        else if (op->form == GX_ROT_INT)
          saf_blit_blit_rotated(st, d, src, (float)(int32_t)f[0], (float)(int32_t)f[1], op->rot, (float)(r.w / 2),
                                (float)(r.h / 2), rp);
        else
          saf_blit_blit_rotated(st, d, src, f[0], f[1], op->rot, (float)r.w / 2.0f, (float)r.h / 2.0f, rp);
        break;
      case GX_BLIT_F: saf_blit_blit_f(st, d, src, f[0], f[1], rp); break;
      case GX_MATRIX: {
        saf_blit_matrix m = {{{f[0], f[1], f[2]}, {f[3], f[4], f[5]}, {0, 0, 1}}};
        saf_blit_blit_matrix(st, d, src, &m, f[6], f[7], rp);
        break;
      }
      case GX_TRIS: {
        saf_blit_tri_vertex tv[16][3];
        for (int t = 0; t < i[1]; t++)
          for (int c = 0; c < 3; c++) {
            const GoldenTri* gt = &golden_tris[i[0] + t][c];
            tv[t][c].x = gt->x;
            tv[t][c].y = gt->y;
            tv[t][c].u = gt->u;
            tv[t][c].v = gt->v;
            tv[t][c].color = gt->color;
          }
        saf_blit_triangles(st, d, src, (const saf_blit_tri_vertex(*)[3])tv, (uint32_t)i[1]);
        break;
      }
      default: break;
    }
  }
}

static uint32_t get32(const uint8_t* p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint8_t file[2u << 20];

/* A golden file and the modes saf_blit draws its cases with. */
typedef struct GoldenSet {
  const char* path;
  const char* drawn_by; /* for messages: who drew the file */
  int xform;            /* the blit cases (0) or the rotated, matrix and triangle ones (1) */
  uint8_t arith, filter, sample;
  int shipped_code;     /* drawn by the shipped framework's code */
} GoldenSet;

/* Why the shipped framework draws a case differently from every mode saf_blit has, or NULL.
 * It has no MemoryImage line code, so sloped lines into an image with alpha are drawn as on a
 * display, and its additive 32-bit line steps two rows at a time when it's steep. */
static const char* shipped_outside_modes(const GoldenScene* scene, int v, int k) {
  int lines = 0;
  for (const GoldenOp* op = scene->ops; op->op != GOLDEN_END; op++) lines |= op->op == GOLDEN_LINE;
  if (!lines) return NULL;
  if (k == GOLDEN_IMAGE32) return "lines into an image with alpha";
  if (k == GOLDEN_SCREEN32 && golden_variants[v].additive) return "steep additive lines";
  return NULL;
}

/* Why saf_blit's default modes draw an xform case differently from 1.3 on purpose, or NULL.
 * With SAF_BLIT_FILTER_PREMUL a sub-pixel blit draws every source pixel, and a rotated rect into
 * an image with alpha is read from the image's own rows. */
static const char* default_outside_13(const GoldenSet* set, const char* name, int k) {
  if (!set->xform || set->filter != SAF_BLIT_FILTER_PREMUL) return NULL;
  if (strncmp(name, "sub-pixel blits", 15) == 0) return "the default sub-pixel blit";
  if (strcmp(name, "rotated source rects") == 0 && k == GOLDEN_IMAGE32) return "the default rotated rect stride";
  return NULL;
}

/* The case just drawn into sa as a 32-bit display, drawn again as SAF_BLIT_SCREEN32_OPAQUE onto
 * the same pixels with their top bytes set: the colors have to come out the same as in sa, and
 * every top byte 0xff. */
static void opaque_matches(const GoldenSet* set, const char* name, int v, const saf_blit_state* st0, int xform,
                           int s, const saf_blit_source* sources) {
  golden_dest(&sb, GOLDEN_SCREEN32);
  sb.d.kind = SAF_BLIT_SCREEN32_OPAQUE;
  for (int32_t i = 0; i < GOLDEN_W * GOLDEN_H; i++) sb.px32[i] |= 0xff000000u;
  saf_blit_state st = *st0;
  if (xform) golden_xform_draw(&st, &sb.d, &golden_xform_scenes[s], sources);
  else golden_draw(&st, &sb.d, &golden_scenes[s], sources);
  int bad = 0;
  for (int32_t i = 0; i < GOLDEN_W * GOLDEN_H; i++) {
    uint32_t want = (sa.px32[i] & 0xffffffu) | 0xff000000u, got = sb.px32[i];
    if (want == got) continue;
    if (bad++ < 3)
      printf("FAILED opaque \"%s\" (%s), variant %d: (%d,%d) is %08x, the 32-bit display has %08x\n", name,
             set->drawn_by, v, (int)(i % GOLDEN_W), (int)(i / GOLDEN_W), (unsigned)got, (unsigned)sa.px32[i]);
  }
  if (bad) failures++;
}

/* One golden file. */
static void test_goldens(const GoldenSet* set) {
  const char* path = set->path;
  int xform = set->xform;
  FILE* f = fopen(path, "rb");
  if (!f) {
    printf("FAILED: can't open %s (tools/goldens/make_goldens.sh makes it)\n", path);
    failures++;
    return;
  }
  size_t size = fread(file, 1, sizeof(file), f);
  fclose(f);
  const size_t case_bytes = 12 + 4u * GOLDEN_W * GOLDEN_H;
  int scenes = xform ? GOLDEN_XFORM_SCENES : GOLDEN_SCENES;
  uint32_t count = (uint32_t)(scenes * GOLDEN_VARIANTS * GOLDEN_KINDS);
  if (size < 12 || get32(file) != (xform ? GOLDEN_XFORM_MAGIC : GOLDEN_MAGIC) ||
      get32(file + 4) != (xform ? GOLDEN_XFORM_VERSION : GOLDEN_VERSION) || get32(file + 8) != count ||
      size != 12 + count * case_bytes) {
    printf("FAILED: %s doesn't match its cases header; run make_goldens.sh again\n", path);
    failures++;
    return;
  }
  static const char* const kinds[GOLDEN_KINDS] = {"32-bit display", "565 display", "image with alpha"};
  saf_blit_source sources[GOLDEN_SOURCES];
  const uint8_t* p = file + 12;
  int compared = 0, differing = 0, known = 0;
  for (int s = 0; s < scenes; s++) {
    const char* name = xform ? golden_xform_scenes[s].name : golden_scenes[s].name;
    int scene_known = xform ? 0 : golden_scenes[s].known_diff;
    int known_pixels = 0, known_cases = 0, known_seen = 0;
    const char* why = NULL;
    const char* why2 = NULL;
    for (int v = 0; v < GOLDEN_VARIANTS; v++) {
      for (int k = 0; k < GOLDEN_KINDS; k++, p += case_bytes) {
        const char* outside = !xform && set->shipped_code ? shipped_outside_modes(&golden_scenes[s], v, k)
                                                          : default_outside_13(set, name, k);
        int known_diff = scene_known || outside;
        if (outside && !why) why = outside;
        else if (outside && outside != why) why2 = outside;
        if (get32(p) != (uint32_t)s || get32(p + 4) != (uint32_t)v || get32(p + 8) != (uint32_t)k) {
          printf("FAILED: %s holds the cases out of order\n", path);
          failures++;
          return;
        }
        golden_sources(sources);
        golden_dest(&sa, k);
        saf_blit_state st;
        saf_blit_state_init(&st, &sa.d);
        saf_blit_state st0;
        st.color = golden_variants[v].color;
        st.draw_mode = golden_variants[v].additive ? SAF_BLIT_ADDITIVE : SAF_BLIT_NORMAL;
        st.flags = golden_variants[v].colorize ? SAF_BLIT_COLORIZE : 0;
        st.arith = set->arith;
        st.filter = set->filter;
        st.sample = set->sample;
        st0 = st;
        if (xform) golden_xform_draw(&st, &sa.d, &golden_xform_scenes[s], sources);
        else golden_draw(&st, &sa.d, &golden_scenes[s], sources);
        int bad = 0;
        for (int32_t y = 0; y < GOLDEN_H; y++) {
          for (int32_t x = 0; x < GOLDEN_W; x++) {
            uint32_t want = get32(p + 12 + 4u * (uint32_t)(y * GOLDEN_W + x)), got = at(&sa, x, y);
            if (want == got) continue;
            if (bad++ < 3 && !known_diff)
              printf("FAILED golden \"%s\", variant %d, %s: (%d,%d) is %08x, %s drew %08x\n", name, v, kinds[k],
                     (int)x, (int)y, (unsigned)got, set->drawn_by, (unsigned)want);
          }
        }
        if (k == GOLDEN_SCREEN32) opaque_matches(set, name, v, &st0, xform, s, sources);
        if (known_diff) {
          known++;
          known_seen++;
          known_pixels += bad;
          known_cases += bad != 0;
          continue;
        }
        compared++;
        if (bad) {
          differing++;
          failures++;
          if (bad > 3) printf("  ... %d pixels differ in all\n", bad);
        }
      }
    }
    if (known_seen)
      printf("  %s: known difference \"%s\"%s%s%s%s%s: %d pixels differ, in %d of %d cases\n", set->drawn_by, name,
             why ? " (" : "", why ? why : "", why2 ? ", " : "", why2 ? why2 : "", why ? ")" : "", known_pixels,
             known_cases, known_seen);
  }
  printf("%s, %s: %d cases compared, %d differ; %d known-difference cases not compared\n", set->drawn_by,
         xform ? "xform" : "blit", compared, differing, known);
}

static const GoldenSet golden_sets[] = {
    {SAF_BLIT_GOLDEN_DIR "/saf13_blit.bin", "1.3", 0, SAF_BLIT_ARITH_13, SAF_BLIT_FILTER_13, SAF_BLIT_SAMPLE_13, 0},
    {SAF_BLIT_GOLDEN_DIR "/saf13_xform.bin", "1.3", 1, SAF_BLIT_ARITH_13, SAF_BLIT_FILTER_13, SAF_BLIT_SAMPLE_13, 0},
    {SAF_BLIT_GOLDEN_DIR "/shipped_blit.bin", "the shipped framework", 0, SAF_BLIT_ARITH_SHIPPED_CARRY,
     SAF_BLIT_FILTER_SHIPPED, SAF_BLIT_SAMPLE_SHIPPED, 1},
    {SAF_BLIT_GOLDEN_DIR "/default_blit.bin", "the defaults' reference", 0, SAF_BLIT_ARITH_SHIPPED,
     SAF_BLIT_FILTER_PREMUL, SAF_BLIT_SAMPLE_CENTER, 1},
    /* the rotated, matrix and triangle draws don't depend on the modes, except as
     * default_outside_13 says */
    {SAF_BLIT_GOLDEN_DIR "/saf13_xform.bin", "1.3, with the default modes", 1, SAF_BLIT_ARITH_SHIPPED,
     SAF_BLIT_FILTER_PREMUL, SAF_BLIT_SAMPLE_CENTER, 0},
};

int main(void) {
  test_state();
  test_scan_and_cels();
  test_fills();
  test_blits();
  test_stretch_and_box();
  test_lines_and_polys();
  test_line_clip();
  test_extreme_coords();
  test_rotated();
  test_matrix_and_triangles();
  test_opaque();
  test_image_opaque();
  for (size_t i = 0; i < sizeof golden_sets / sizeof golden_sets[0]; i++) test_goldens(&golden_sets[i]);
  if (failures) printf("%d checks failed\n", failures);
  else printf("saf_blit: all checks passed\n");
  return failures ? 1 : 0;
}
