# Where saf_blit differs from SexyAppFramework 1.3

saf_blit is meant to give the same pixels as 1.3's software path in 2D mode. That's checked
against 1.3's own code: `tools/goldens/make_goldens.sh` builds the 1.3 drawing functions from the
user's SDK against small shims, draws the cases in `test/golden_cases.h`, and `test_saf_blit`
compares saf_blit's pixels with those. Every case that isn't marked as a known difference matches
bit for bit, on a 32-bit display, a 565 display and an image with alpha.

This page lists what saf_blit does differently, either on purpose or because 1.3's behaviour
there can't be pinned down, and what it doesn't do at all. It's adapted from the Sandbox core's
`docs/2d_differences.md`, which covers the same blitter.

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

**The filtered stretch is drawn nearest.** With fast stretch off, 1.3 stretches a plain (not
mirrored) image through `MemoryImage::SlowStretchBlt`, which filters, into a temporary image, and
the colour gets applied twice. saf_blit draws every stretch with the nearest-pixel stepping of
1.3's fast stretch and applies the colour once, so `SAF_BLIT_FAST_STRETCH` doesn't change what's
drawn. Mirrored stretches in 1.3 always take the fast path, so those match. The golden scene
"filtered stretches" keeps the case.

In Insaniquarium this shows in one place, going by the decomp's sources: the 40 by 40 pet icons
built at load (`WinFishApp.cpp`), each a 60 by 60 grid sprite shrunk with fast stretch off, which
`PetDialog` shows. Its other stretches set fast stretch to `!Is3DAccelerated()`, so in software
mode they take the nearest path and match.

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
  the host with the same define). The goldens checked in here are from the 1.3 SDK drop only.
