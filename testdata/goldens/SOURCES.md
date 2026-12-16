# Sources

Every file here holds pixels drawn by PopCap's own SexyAppFramework code, compiled on the host by
`tools/goldens/make_goldens.sh`, for synthetic images made from a hash. No PopCap art is in them,
and no PopCap source text is in this repo: `tools/goldens/extract.py` copies the functions the
host needs out of the user's own framework sources into a git-ignored build folder at generation
time. The code that draws is `Graphics.cpp`, `Image.cpp`, `MemoryImage.cpp`, `DDImage.cpp` and
their `DDI_*.inc` and `MI_*.inc` files, plus, for the xform file, `BltRotatedHelper.inc`, the
software triangle renderer (`SWTri.cpp` and its `SWTri_*.cpp` files) and `SexyMatrix.cpp`.

All four were made on 2026-12-09, and `default_blit.bin` again on 2026-12-15 for the `capped`
change (the other three came out byte for byte the same), on arm64 macOS, with

    SANITIZE=1 tools/goldens/make_goldens.sh \
        <1.30 SDK>/source/SexyAppFramework \
        <later SAF tree>/SexyAppFramework

and the sanitized hosts wrote the same bytes.

| File | Drawn by | SHA-1 |
|---|---|---|
| `saf13_blit.bin` | 1.3 (the SDK drop) | `3862a60ce7f5ab573155765afbeb32ce4a1b9765` |
| `saf13_xform.bin` | 1.3 (the SDK drop) | `e944f6d35ae7ddad73cad0344e8a3baab2941db9` |
| `shipped_blit.bin` | the decomp's tree at `SAF_VERSION` 0x000610 | `ef71361d301180a45f397c260c6b8188368ded5f` |
| `default_blit.bin` | the same, with extract.py's `premultiplied`, `center` and `capped` changes | `120550d58fed251bda7dcb6eee565885d69b9086` |

`tools/goldens/check_references.py ~/Desktop/projects/os/sandbox` passed on the same day: the
filtered stretches into an image with alpha match the Sandbox core's `filtered_stretch.py`
(31eb703) on all 14 cases, shipped and premultiplied, and the fast stretches of "fast stretches,
exact steps" match its `offset_report.py` `sample()` (9ef98ba) in all three modes.

## saf13_blit.bin, shipped_blit.bin, default_blit.bin

The cases of `test/golden_cases.h`. Format: three little-endian words (magic "SBXG", version 2,
count), then per case three words (scene, variant, destination kind) and `GOLDEN_W * GOLDEN_H`
pixel words, row by row. A 565 pixel is the low half of its word. The cases run scene by scene,
then variant, then destination kind, in the order `golden_cases.h` lists them.

The first fourteen scenes are the Sandbox core's, and their pixels in `saf13_blit.bin` are the
same bytes as the version 1 file the Sandbox core made on 2026-12-08
(`testdata/popcap/goldens/saf13_blit.bin` there, SHA-1
`8c2d0b29eb2b05eef4e96d4d6d0b24e9e645b89f`); the last three were added here for the stretch
modes.

## saf13_xform.bin

The cases of `test/golden_xform_cases.h`: rotated blits, blits at fractional positions, and
matrix and triangle draws, on the same synthetic sources and destinations. Only 1.3 draws these
here. The host was built with `-ffp-contract=off`; DIFFERENCES.md says what an x87 build could
change. Format: as above, with the magic "SBXF" and the cases of `golden_xform_cases.h`.
