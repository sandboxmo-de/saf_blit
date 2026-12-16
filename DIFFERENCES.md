# Where saf_blit differs from SexyAppFramework 1.3

saf_blit is meant to give the same pixels as 1.3's software path in 2D mode. That's checked
against 1.3's own code: `tools/goldens/make_goldens.sh` builds the 1.3 drawing functions from the
user's SDK against small shims, draws the cases in `test/golden_cases.h`, and `test_saf_blit`
compares saf_blit's pixels with those. Every case that isn't marked as a known difference matches
bit for bit, on a 32-bit display, a 565 display and an image with alpha, when saf_blit is set to
1.3's modes (below).

This page lists what saf_blit does differently, either on purpose or because 1.3's behaviour
there can't be pinned down, and what it doesn't do at all. It's adapted from the Sandbox core's
`docs/2d_differences.md`, which covers the same blitter.

## Modes, and why the defaults aren't 1.3's

Three things are drawn differently by 1.3 and by the framework Insaniquarium shipped with
(PopCap's state of 2004-08, `SAF_VERSION` 0x000610 in the decomp's framework tree), and a fourth
is drawn by neither the way the user wants it. Each one is a field of `saf_blit_state`, and each
can be set to 1.3's behaviour. The user chose the defaults on 2026-12-09, and they are not 1.3's,
so a caller that wants 1.3's pixels sets all three fields to their `_13` values.

| Field | Default | Other values |
|---|---|---|
| `arith` | `SAF_BLIT_ARITH_SHIPPED` | `SAF_BLIT_ARITH_13`, `SAF_BLIT_ARITH_SHIPPED_CARRY` |
| `filter` | `SAF_BLIT_FILTER_PREMUL` | `SAF_BLIT_FILTER_SHIPPED`, `SAF_BLIT_FILTER_13` |
| `sample` | `SAF_BLIT_SAMPLE_CENTER` | `SAF_BLIT_SAMPLE_SHIPPED`, `SAF_BLIT_SAMPLE_13` |

**Arithmetic (`arith`).** Two kinds of draw round differently in the two frameworks.

- 32-bit fills (`DDImage::NormalFillRect`), and the polygons and level or upright lines drawn
  through it. The shipped framework adds each channel's mask as the round term of an opaque
  fill, so 255 stays 255, and rounds a translucent fill's color with 0x80 and its destination
  term with the mask. 1.3 has no round term for the opaque fill, so every nonzero channel comes
  out one step dark (white is drawn as 0xfefefe), and rounds the translucent one with 0x7f and
  nothing. `MemoryImage::FillRect`, the fill into an image with alpha, blends red and blue in
  one word in 1.3 and each channel on its own in the shipped framework, which truncates
  differently. The 565 fill is the same in both.
- Alpha blits. 1.3's `DDI_AlphaBlt.inc` and `MI_NormalBlt.inc` have
  `OPTIMIZE_SOFTWARE_DRAWING` short cuts that the shipped framework doesn't have. On a 565
  display, an alpha blit with no color, or with a grey one, blends green and red-blue as two
  halves of one word (mask 0x7E0F81F) with the alpha, and a grey color, cut to 5 bits. Into an
  image with alpha, the same two cases blend red and blue as one word and truncate in another
  order. The shipped framework blends every one of these through its general path, a channel at
  a time with full 8-bit factors. On a 32-bit display the short cuts give the same pixels as
  the general path, so there's nothing to choose.

`SAF_BLIT_ARITH_SHIPPED` follows the shipped framework, `SAF_BLIT_ARITH_13` follows 1.3.

The shipped framework's translucent 32-bit fill (`DDImage::NormalFillRect`, and the level and
upright lines `DDImage::NormalDrawLine` draws the same way) adds the color's part and the
destination's part of all three channels into one word. A channel that comes to 256 carries into
the channel above, and red into the top byte: 50% white over white turns green to 0 and adds one to
red. That happens for 645 alpha and color pairs over a 255 channel, about 0.015% of them; 1.3's
rounding never gets there. The user ruled on 2026-12-15 that the default keeps the shipped rounding
but holds each channel at 255, so `SAF_BLIT_ARITH_SHIPPED` caps, and `SAF_BLIT_ARITH_SHIPPED_CARRY`
keeps the carry bit for bit. `shipped_blit.bin` is compared under `SAF_BLIT_ARITH_SHIPPED_CARRY`,
and `default_blit.bin` is drawn with extract.py's `capped` change. The Sandbox core makes the same
split (`SBX_G_ARITH_SHIPPED` and `SBX_G_ARITH_SHIPPED_CARRY`).

**The filtered stretch (`filter`).** With fast stretch off, `Graphics::DrawImage` with a
destination rect goes through `MemoryImage::SlowStretchBlt`, which averages the pixels each
destination pixel covers when shrinking and blends between neighbors when enlarging. On a
display, `DDImage::StretchBlt` filters into a new, empty image the size of the destination and
blits that with the color and draw mode; into an image with alpha, `MemoryImage::StretchBlt`
filters straight into it and ignores both. Mirrored stretches always take the fast stretch.
Both frameworks average color and alpha separately, so a transparent pixel's color bleeds into
its opaque neighbors. They differ in how the result is stored:

- `SAF_BLIT_FILTER_13`: 1.3 stores the averaged color multiplied by the averaged alpha. The blit
  onto a display multiplies by alpha again, so alpha is applied twice and translucent edges
  come out dark.
- `SAF_BLIT_FILTER_SHIPPED`: the shipped framework stores the color weighted by its share of
  the destination's new alpha (`a = 255 * a / (a + dest alpha)`), which in the empty image is
  the color itself, so alpha is applied once. Into an image that already has opaque pixels the
  same formula gives the stretched pixels only half their weight, which is what the shipped
  framework does.
- `SAF_BLIT_FILTER_PREMUL`, the default, is saf_blit's own; no PopCap framework draws it. Each
  pixel's color is weighted by its alpha as it's read (`(c * a + 127) / 255`), the weighted
  sums are filtered exactly as the shipped framework filters, and the alpha is divided back out
  (`(c * 255 + a / 2) / a`, at most 255) before the shipped framework's store. Transparent
  pixels add no color, and alpha is applied once. Its reference is the Sandbox core's
  `tools/popcap_goldens/filtered_stretch.py` at commit 31eb703 with `premultiplied=True`.

The three share the filter, which sets up its factors in doubles, as both frameworks do
(see "Floating point" below). Two corners of the code behave differently here:

- The enlarge branch reads one pixel to the right of each source pixel it blends, and at the
  right edge of the image that's the first pixel of the next row, as in the frameworks, which
  read their bits as one block. A read past the end of the source reads 0; the frameworks read
  whatever memory follows. In both cases the pixel's weight is 0 or within a rounding error of
  it.
- 1.3 guards an enlarge one pixel wide by using src / dst as the step instead of
  (src - 1) / (dst - 1). The shipped framework divides by zero there, which only a clipped
  enlarge can reach. Every mode takes 1.3's guard.

`SAF_BLIT_FILTER_PREMUL` also changes two of 1.3's float-positioned draws, where 1.3 loses or
misreads pixels:

- `Graphics::DrawImageF` (`saf_blit_blit_f`). 1.3 draws it as a rotated blit at angle 0, whose
  bounds leave out the first and last columns and the last row, so a 3 by 3 image at a whole
  position shows two pixels. In the default mode a whole position draws exactly as
  `saf_blit_blit`, and any other position blends each destination pixel from the up to four
  source pixels it overlaps, by area and premultiplied, with pixels outside the rect counting as
  transparent. Every source pixel shows, and the edges fade over one pixel.
- `MemoryImage::BltRotated`, which `DrawImageRotated` and `DrawImageF` use for an image with
  alpha, finds the source rect's first row with the rect's width as the stride instead of the
  image's (`MemoryImage.cpp`, `aSrcBits = ... + theSrcRect.mY * theSrcRect.mWidth`). A rect
  below the top of a wider image, a glyph in a font atlas or a cel in a sprite sheet, is read
  from rows higher up, often transparent ones. The default mode reads the rect's own rows.

The 1.3 and shipped filter modes keep 1.3's draws. The test compares 1.3's xform goldens with the
default modes too, and counts the "sub-pixel blits" scenes and the image-with-alpha cases of
"rotated source rects" as known differences there.

In Insaniquarium the filtered stretch shows in one place, going by the decomp's sources: the 40
by 40 pet icons built at load (`WinFishApp.cpp`), each a 60 by 60 grid sprite shrunk with fast
stretch off, which `PetDialog` shows. Its other stretches set fast stretch to
`!Is3DAccelerated()`, so in software mode they're nearest-pixel.

**Where the fast stretch samples (`sample`).** Both frameworks walk the source in 16.16 fixed
point from the source rect's left and top edges, stepping by source size * 0x10000 /
destination size (`DDI_FastStretch.inc`).

- `SAF_BLIT_SAMPLE_13`: 1.3 reads, then steps, so destination pixel x reads source pixel
  (x * step) >> 16, and the same down the rows.
- `SAF_BLIT_SAMPLE_SHIPPED`: the shipped framework steps, then reads, along a row, so it reads
  ((x + 1) * step) >> 16; rows read as 1.3's do. When the step divides the source width exactly,
  the last read in each row is one past the source rect: the next cel, or the first pixel of the
  next row of the image, which saf_blit reads too. On the image's last row that read would be
  past the end of the source, where the framework reads whatever memory follows; saf_blit reads
  that row's last pixel instead.
- `SAF_BLIT_SAMPLE_CENTER`, the default, reads (x * step + step / 2) >> 16 along both axes,
  the middle of each step, which is where a GPU's nearest filtering reads. Neither framework
  does this. Its reference is `sample()` in the Sandbox core's
  `tools/popcap_goldens/offset_report.py` at commit 9ef98ba.

A mirrored stretch reads the same source pixels and writes them from the destination's right
edge.

**How the modes are checked.** `testdata/goldens/saf13_blit.bin` is drawn by 1.3's code and is
compared with saf_blit in the three `_13` modes. `shipped_blit.bin` is drawn by the shipped
framework's code (the decomp's tree under `SAF_VERSION` 0x000610) and is compared in the three
shipped modes. `default_blit.bin` is drawn by the same shipped code with two small changes
`extract.py` makes to its copy, one for the premultiplied filter and one for center sampling,
and is compared in the default modes. `tools/goldens/check_references.py` checks those two
changes, and the plain hosts, against the Sandbox core's Python references named above.

The shipped framework also draws three other things differently, which no mode reproduces; the
test counts their pixels without failing on them:

- It has no `MemoryImage` line code, so a sloped line into an image with alpha is drawn as on a
  display, without compositing alpha.
- Its additive line on a 32-bit display steps two rows at a time when the line is steep.
- Its rotated blits and `DrawImageF` come from different code (`DDI_BltRotated.inc`,
  `MI_BltRotated.inc` and their helper), with the same kind of 565 short cut missing. saf_blit
  draws them with 1.3's arithmetic in every mode, and the shipped framework's aren't compared:
  its golden host draws only the blit cases.

## Arithmetic

**Clipped lines and polygon edges use exact fractions.** 1.3 clips lines
(`Graphics::DrawLineClipHelper`) and steps polygon edges (`Graphics::PolyFill`) in doubles.
saf_blit does the same calculations with exact integer fractions. The two only disagree when the
exact value lands on a whole number or a pixel centre: the double can come out a hair short, so
1.3 truncates to the pixel before. The result is one pixel at an edge. It shows up more for
polygons than for lines because PolyFill adds `dx` to each edge once per scanline and the
rounding builds up; in the golden cases, three of six small polygons had such a pixel.

The user chose this on 2026-12-02. Exact fractions give the same answer on every compiler, CPU
and byte order without floating point, while 1.3's own answer at these points depends on the x87
precision mode, which Direct3D lowers unless asked not to. The golden scenes "polygon edges on
pixel centres" and "clipped line on a whole number" keep examples of both; the test draws them
and reports how many pixels differ, but doesn't fail on them.

**Lines longer than 2^20 pixels in x or y aren't drawn.** That keeps the exact arithmetic inside
64 bits.

## Floating point

**The rotated, matrix and triangle draws round like SSE2, not like the x87.**
`DDImage::BltRotated`, `MemoryImage::BltRotated` and `BltRotatedClipHelper` set up their stepping
in floats and doubles, and `DrawImageF` goes through the same code. `BltMatrixHelper` transforms
the corners in floats, and the triangle renderer (`SWTri.cpp`) clips in floats before it turns
the points into 16.16. saf_blit does the same operations in the same order, with every float
result rounded to float, every double result to double, and no fused multiply-adds. That's
what SSE2 and ARM do, and it's how the golden host runs here (arm64,
`-ffp-contract=off`), so the golden cases match. 1.3 itself was built by MSVC 7 for the x87,
which can differ in three ways:

- The x87 keeps intermediate results in its registers at the precision control's setting and
  rounds a float to 24 bits only when it's stored to memory, which the optimizer decides. With
  the default 53-bit setting, the double arithmetic comes out the same as here; the float
  arithmetic can come out more precise. The floats are the corner positions in
  `BltRotatedClipHelper`, which set the box of destination pixels visited, and the row offsets
  `aBaseX` and `aBaseY` in `BltRotatedHelper.inc`. For positions and centers with few
  fractional bits (whole numbers, halves, quarters) these are exact either way. Otherwise the
  box can come out a pixel larger or smaller along an edge, or a sample point can move by one
  step of 1/65536 pixel, which changes a filter weight's low bits and now and then a pixel.
  The matrix and triangle draws do all their setup in floats: the matrix product, the cut
  points where a triangle crosses the clip rect, and `u * width * 65536`. With x87 precision
  these can land a 16.16 step away, which moves an edge pixel or a texel choice when the value
  sits on a boundary.
- Direct3D sets the precision control to 24 bits when it starts up, unless the game asks it not
  to, and then the double arithmetic is rounded to float precision as well. A game in software
  mode that never started Direct3D keeps 53 bits.
- `cos` and `sin` come from the platform's C library here and from MSVC's runtime in 1.3. MSVC
  7's `cosf` and `sinf` are `(float)cos((double)x)` and `(float)sin((double)x)`, and saf_blit
  and the golden host compute them that way. A last-place difference in `cos` or `sin` changes
  the 16.16 steps only when a value lands within a rounding error of a step boundary.

The filtered stretch works out its factors in doubles too: the source rect after clipping
(`StretchBltClipHelper`), the scale, and each source pixel's place in the destination, which
`(int)` truncates. With the default 53-bit precision these match the x87's; with Direct3D's 24-bit
setting a factor can come out a step different when it sits on a boundary.

Telling how often any of this changes a pixel would take goldens drawn by an x87 build of the
same code, which this repo doesn't have.

## Paths saf_blit doesn't have

**Hardware and 3D drawing.** 1.3 hands some blits to DirectDraw (a colour-keyed blit of a DDImage
source that has a surface and no alpha) and, in 3D mode, most drawing to Direct3D. saf_blit is
the software path only. For the DirectDraw colour-key blit the software path gives the same
pixels for images whose only transparency is alpha 0; the Direct3D results aren't reproduced.

**Volatile images.** `DDI_NormalBlt_Volatile.inc`, 1.3's path for images marked volatile, isn't
reproduced.

**`mFirstPixelTrans`.** 1.3 can treat a DDImage's first pixel colour as a colour key. saf_blit
has no such switch; a caller that needs it sets those pixels' alpha to 0 first.

**`PolyFill`'s convex short cut.** In 1.3 `convex` only matters for the Direct3D path. saf_blit
fills every polygon with the scanline fill, and takes at most 64 points.

**The triangle renderer's other pixel formats.** `SWTri.cpp` has writers for four destination
formats. A DDImage destination locks its surface and gets the 32-bit display one (0x888) or the
565 one, which is what saf_blit has, an image with alpha included: like `DDImage::BltMirror`,
`DDImage::BltMatrix` and `BltTrianglesTex` don't fall back to MemoryImage's arithmetic, and the
alpha of the pixels drawn becomes 255. The 0x8888 writer, which blends alpha, is only reached
with a plain MemoryImage as the destination, and the 555 one with a 555 display; neither is
reproduced. Its untextured variants can't be reached from `Graphics` and aren't reproduced either.

**Not covered at all:** anti-aliased lines (`DrawLineAA`), text
(`ImageFont`, `Graphics::WriteString`), and 16-bit or palettized sources. A palettized image can
be drawn by expanding it through its palette first, with its flags taken from the whole palette,
which is what the golden PAL source does.

## Image state

**The destination kind is the caller's.** 1.3 decides per draw whether a DDImage is drawn into as
a display or with MemoryImage's arithmetic, from its transparent and translucent flags, and can
recompute those flags when the image's bits change, which can move a destination from one to the
other part way through its life. saf_blit takes the kind from `saf_blit_dest::kind` and never
looks at the pixels to decide.

**Unreachable MemoryImage paths.** 1.3's run-length blit for a plain MemoryImage destination with
no alpha flags isn't reproduced, because in 1.3 such a destination is a DDImage and is drawn as a
display surface (`SAF_BLIT_SCREEN32`).

## Bad input

1.3 asserts in debug builds and reads out of bounds in release builds; saf_blit checks instead.

- A source rect that isn't inside its source draws nothing.
- A line or polygon whose colour has alpha 0 draws nothing. 1.3's MemoryImage line divides by
  the resulting alpha.
- A cel number outside the grid draws nothing.
- A clip rect larger than the destination is cut to the destination.
- A rotated blit reads a source pixel outside the image as 0. 1.3's own bounds keep its reads
  inside the image, so this doesn't change any pixel 1.3 draws.
- Positions too large for an int convert to 0x80000000, as MSVC's conversion does, instead of
  being undefined.
- A matrix or triangle draw never writes outside the destination. 1.3's clipping keeps it
  inside the clip rect in every case seen, so this is only a guard. A triangle the clip cuts
  down to one or two points draws nothing; 1.3 would go on to read vertices it never set.
- A sloped line leaves out pixels outside the clip. 1.3's DrawLineClipHelper clips in x and then
  finds the y end again on the whole line, which can put that end back outside the clip in x. A
  shallow line ending just below the clip's last row then steps along a row past the clip's
  right edge, and past the end of the image. The pixels 1.3 draws inside the clip are the same.
  A level or upright line's fill is cut to the clip for the same reason.
- Coordinates and translations near the ends of the int32 range draw nothing where the sum
  would overflow, and a rect's far edge is worked out in 64 bits. 1.3 adds them in 32 bits and
  can wrap into the other end of the range.

## Notes on the golden host

These aren't differences in saf_blit, but they decide what "1.3's pixels" means in the goldens.

- The host is built with `-fwrapv`. 1.3's 565 blend overflows a signed `int`, which MSVC wraps;
  without wrapping, an optimizing compiler gives different pixels.
- `Graphics::PFDelete` shifts its edge list with an overlapping `memcpy`. MSVC's forward copy
  makes that work, and the shim maps it to `memmove`.
- `gOptimizeSoftwareDrawing` is on, as 1.3 sets it for any display whose blue mask is below
  green and green below red.
- The host is built with `-ffp-contract=off`, and its shim defines `cosf` and `sinf` the way
  MSVC 7's `math.h` does; see "Floating point" above.
- `extract.py` also takes a version-guarded framework tree with `-D SAF_VERSION=...` (compile
  the host with the same define). `make_goldens.sh` builds the shipped framework's host that
  way, from the decomp's tree at 0x000610, with the defines the Sandbox core's
  `docs/2d_differences.md` gives at commit 31eb703.
- The filtered stretch's enlarge branch fills two columns past the destination's width, and
  reading for them goes past the end of the source image. Those columns are never stored. The
  sanitized hosts (`SANITIZE=1`) build `SlowStretchBlt` without ASan checks for that reason
  (`tools/goldens/sanitize_ignore.txt`).
