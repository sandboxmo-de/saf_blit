# saf_blit

A small C99 library that draws 2D the way SexyAppFramework 1.3's software path does: fills,
outlines, lines with clipping, polygon fill, blits, mirrored blits, cels, nearest-pixel and
filtered stretches, nine-slice boxes, rotated blits, blits at fractional positions, and matrix
and textured triangle draws, onto a 32-bit display, a 565 display or an image with alpha. The
output is checked bit for bit against pixels drawn by 1.3's own code, and, where the framework
Insaniquarium shipped with rounds or samples differently, against that framework's code too.

It needs nothing beyond the C library, allocates nothing and keeps no global state. The fills,
lines, ordinary blits and nearest-pixel stretches use integer arithmetic only and run on targets
without an FPU. The filtered stretch and the rotated, fractional-position, matrix and triangle
draws set up in floats and doubles (and the rotated ones call `cos` and `sin`), as 1.3 does. The header compiles as C99 and as C++.

## API

Everything is in `include/saf_blit.h`.

```c
saf_blit_dest dst = {pixels, pitch_in_bytes, w, h, SAF_BLIT_SCREEN32};
saf_blit_source spr = {argb, pitch_in_bytes, sw, sh, 0};
spr.flags = saf_blit_scan(argb, pitch_in_bytes, sw, sh);  /* 1.3's CommitBits flags */

saf_blit_state st;
saf_blit_state_init(&st, &dst);  /* clip on the whole destination, opaque white */
saf_blit_translate(&st, 10, 20);
st.color = 0xc0ff8020u;
st.flags |= SAF_BLIT_COLORIZE;

saf_blit_rect r = {0, 0, 32, 16};             /* x, y, w, h, as 1.3's Rect */
saf_blit_fill_rect(&st, &dst, &r);
saf_blit_blit(&st, &dst, &spr, 5, 5, NULL);   /* NULL: the whole source */
saf_blit_blit_cel(&st, &dst, &spr, 40, 5, 4, 1, 2);
saf_blit_stretch(&st, &dst, &spr, &r, NULL, 1);
```

The other calls are `saf_blit_draw_rect`, `saf_blit_clear_rect`, `saf_blit_line`,
`saf_blit_poly_fill`, `saf_blit_blit_mirror`, `saf_blit_nine_slice`, `saf_blit_cel_rect`,
`saf_blit_blit_rotated`, `saf_blit_blit_f`, `saf_blit_blit_matrix` and `saf_blit_triangles`,
plus `saf_blit_clip`, `saf_blit_set_clip` and `saf_blit_clear_clip` for the clip rect.

Three fields of the state pick between 1.3's behavior, the shipped framework's and saf_blit's
own where they differ. `saf_blit_state_init` sets the defaults, which aren't 1.3's:

| Field | What it decides | Default | Others |
|---|---|---|---|
| `arith` | rounding of 32-bit fills, and of 565 and image alpha blits with no color or a grey one | `SAF_BLIT_ARITH_SHIPPED` | `SAF_BLIT_ARITH_13`, `SAF_BLIT_ARITH_SHIPPED_CARRY` |
| `filter` | how the filtered stretch (fast stretch off) combines color and alpha | `SAF_BLIT_FILTER_PREMUL`, saf_blit's own | `SAF_BLIT_FILTER_SHIPPED`, `SAF_BLIT_FILTER_13` |
| `sample` | where the fast stretch reads within each step | `SAF_BLIT_SAMPLE_CENTER`, saf_blit's own | `SAF_BLIT_SAMPLE_SHIPPED`, `SAF_BLIT_SAMPLE_13` |

For 1.3's pixels, set all three to their `_13` values after `saf_blit_state_init`. The header
documents each value, and `DIFFERENCES.md` says what each framework does and why the defaults
were chosen.

The caller picks the destination kind, and has to pick it the way 1.3 did. In 1.3 every image is
a DDImage, and a DDImage with neither transparent nor translucent pixels (the screen, and any
image created without alpha) is drawn into as a display surface: `SAF_BLIT_SCREEN32` or
`SAF_BLIT_SCREEN16`. One with either kind of pixel is drawn into with MemoryImage's arithmetic,
which composites alpha: `SAF_BLIT_IMAGE32`. A display surface's top byte is junk, and 1.3 reads it
back as 0xff; `SAF_BLIT_SCREEN32_OPAQUE` draws as `SAF_BLIT_SCREEN32` and writes 0xff there, for
a caller that keeps such an image as ARGB pixels. A plain MemoryImage, which isn't a DDImage, is
always drawn into with MemoryImage's arithmetic; its blits check its flags, and one with neither
set is `SAF_BLIT_IMAGE32_OPAQUE`. The header comment has the details, and
`DIFFERENCES.md` lists where the pixels deliberately differ from 1.3 and what isn't covered
(anti-aliased lines, text, 16-bit sources).

## Building and testing

    cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build

The library and the test build with `-Wall -Wextra -Werror`, and the build also compiles the
header alone as C99 and as C++98. `-DSAF_BLIT_SANITIZE=ON` builds everything with ASan and UBSan.

## The goldens

`test/golden_cases.h` describes a set of scenes on synthetic images made from a hash. Each scene
is drawn in seven variants (color, draw mode, colorize) on all three destination kinds.
`test_saf_blit` draws every case with saf_blit and compares it with four golden files in
`testdata/goldens/`:

- `saf13_blit.bin`, what 1.3 drew, compared with saf_blit in the three `_13` modes;
- `saf13_xform.bin`, what 1.3 drew for the rotated, fractional-position, matrix and triangle
  draws of `test/golden_xform_cases.h`, which the modes don't affect;
- `shipped_blit.bin`, what the framework Insaniquarium shipped with drew, compared in the three
  shipped modes;
- `default_blit.bin`, what that framework drew with saf_blit's premultiplied filter and center
  sampling put into its copy of the code, compared in the default modes.

Cases marked `known_diff` are the deliberate differences, and a few cases the shipped framework
draws differently for reasons no mode covers are listed in the test; it prints their differing
pixel counts and doesn't fail on them.

The goldens are made from the user's own copy of the 1.3 SDK and the decomp's framework tree:

    tools/goldens/make_goldens.sh <SDK>/source/SexyAppFramework <framework tree>/SexyAppFramework

`extract.py` copies the drawing functions out of each into `local/goldens-build/`, which git
ignores, `host.cpp` is compiled against them and the stand-in headers in `tools/goldens/shim/`,
and its output replaces the golden files. `SANITIZE=1` also builds sanitized hosts and checks they
write the same bytes. No PopCap source text is in this repo, only the pixels.
`tools/goldens/check_references.py` checks the default and shipped stretches against the Sandbox
core's Python references. `testdata/goldens/SOURCES.md` records where the current files came from.

## Where it came from

The drawing code is the Sandbox core's `src/graphics.c` at commit 5056e67 (with a few helpers
from its `src/image.c`), moved from the Sandbox's image and graphics-context types onto plain
structs. The pixel arithmetic is unchanged. The rotated, fractional-position, matrix and
triangle draws were written here, from 1.3's `BltRotatedHelper.inc` and the blitters that
include it, and from its software triangle renderer, `SWTri.cpp`. The filtered stretch and the
shipped framework's arithmetic were written here too, from `MemoryImage::SlowStretchBlt` and
its `MI_SlowStretchBlt.inc` and from the decomp's framework tree. The test cases and the golden
tools are the Sandbox's, cut down to the blit goldens; each file's header comment says which
Sandbox file and commit it came from.

## License

MIT; see `LICENSE`. The code was extracted from the Sandbox core's blitter, by the same authors. Its pixel arithmetic reproduces PopCap's SexyAppFramework 1.3, which has its own license from
PopCap; `src/saf_blit.c` says so at its top. The files in `testdata/goldens/` hold what PopCap's own code
drew for made-up test images; they contain no PopCap art or source text.
