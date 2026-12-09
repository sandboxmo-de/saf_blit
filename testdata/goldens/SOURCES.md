# Sources

## saf13_blit.bin

The pixels SexyAppFramework 1.3's own drawing code draws for the cases in
`test/golden_cases.h`, on synthetic images made from a hash. No PopCap art is in it, and no
PopCap source text is in this repo: the code that drew it is the SDK's `Graphics.cpp`,
`Image.cpp`, `MemoryImage.cpp`, `DDImage.cpp` and their `DDI_*.inc` and `MI_*.inc` files, which
`tools/goldens/extract.py` copies out of the user's own SDK into a git-ignored build folder at
generation time.

This copy came from the Sandbox core (`testdata/popcap/goldens/saf13_blit.bin`, where it's
untracked), made there on 2026-12-08 by its `tools/popcap_goldens/make_goldens.sh` from the
1.3 SDK drop at

    <1.30 SDK>/source/SexyAppFramework

It was regenerated here on 2026-12-09 with

    tools/goldens/make_goldens.sh <1.30 SDK>/source/SexyAppFramework

and came out byte-identical (SHA-1 `8c2d0b29eb2b05eef4e96d4d6d0b24e9e645b89f`).

Format: three little-endian words (magic "SBXG", version, count), then per case three words
(scene, variant, destination kind) and `GOLDEN_W * GOLDEN_H` pixel words, row by row. A 565
pixel is the low half of its word. The cases run scene by scene, then variant, then
destination kind, in the order `golden_cases.h` lists them.
