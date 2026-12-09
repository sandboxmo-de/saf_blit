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

**Not covered at all:** rotated, matrix and triangle blits (`BltRotated`, `BltMatrix`,
`BltTrianglesTex`, and `BltF`'s sub-pixel placement), anti-aliased lines (`DrawLineAA`), text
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

## Notes on the golden host

These aren't differences in saf_blit, but they decide what "1.3's pixels" means in the goldens.

- The host is built with `-fwrapv`. 1.3's 565 blend overflows a signed `int`, which MSVC wraps;
  without wrapping, an optimizing compiler gives different pixels.
- `Graphics::PFDelete` shifts its edge list with an overlapping `memcpy`. MSVC's forward copy
  makes that work, and the shim maps it to `memmove`.
- `gOptimizeSoftwareDrawing` is on, as 1.3 sets it for any display whose blue mask is below
  green and green below red.
- `extract.py` also takes a version-guarded framework tree with `-D SAF_VERSION=...` (compile
  the host with the same define). The goldens checked in here are from the 1.3 SDK drop only.
