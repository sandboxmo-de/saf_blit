#!/usr/bin/env python3
"""Checks the golden files against the Sandbox core's Python references for the stretch modes.

    check_references.py <Sandbox core repo>

default_blit.bin is drawn by the shipped framework's code with extract.py's "premultiplied" and
"center" changes, since no framework draws saf_blit's default stretches. This checks those
changes, and the unchanged hosts, against two references in the Sandbox core, read from its git
history at fixed commits:

- tools/popcap_goldens/filtered_stretch.py at 31eb703, a port of the shipped filtered stretch
  with an option for the premultiplied one. Every filtered stretch into an image with alpha in
  the scenes made only of filtered stretches is redone with it, from the same starting pixels,
  and has to match shipped_blit.bin and default_blit.bin.
- sample() in tools/popcap_goldens/offset_report.py at 9ef98ba, which gives the source pixels a
  fast stretch reads with 1.3's, the shipped and center sampling. The opaque, unclipped
  stretches of "fast stretches, exact steps", drawn plain onto a 32-bit display, show those
  pixels as they are, and have to match saf13_blit.bin, shipped_blit.bin and default_blit.bin.

It prints what it compared and exits 1 if anything differs. Needs numpy.
"""
import ast
import math
import os
import re
import struct
import subprocess
import sys
import types

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
GOLDENS = os.path.join(ROOT, "testdata", "goldens")
CASES_H = os.path.join(ROOT, "test", "golden_cases.h")
FILTER_REF = ("31eb703", "tools/popcap_goldens/filtered_stretch.py")
SAMPLE_REF = ("9ef98ba", "tools/popcap_goldens/offset_report.py")

W, H = 40, 32
SCREEN32, SCREEN16, IMAGE32 = 0, 1, 2
SRC_ALPHA, SRC_OPAQUE, SRC_TRANS, SRC_PAL, SRC_STRIP, SRC_BOX = range(6)
SRC_SIZE = [(13, 11), (13, 11), (13, 11), (13, 11), (24, 8), (9, 9)]
M = 0xFFFFFFFF


def git_show(repo, ref):
    return subprocess.run(["git", "-C", repo, "show", f"{ref[0]}:{ref[1]}"], check=True,
                          capture_output=True, text=True).stdout


def load_filter(repo):
    mod = types.ModuleType("filtered_stretch")
    exec(compile(git_show(repo, FILTER_REF), FILTER_REF[1], "exec"), mod.__dict__)
    return mod


def load_sample(repo):
    """offset_report.py's sample() alone; the rest of that file needs the game's art."""
    text = git_show(repo, SAMPLE_REF)
    fn = next(n for n in ast.parse(text).body if isinstance(n, ast.FunctionDef) and n.name == "sample")
    ns = {"np": np}
    exec(compile(ast.Module(body=[fn], type_ignores=[]), SAMPLE_REF[1], "exec"), ns)
    return ns["sample"]


# ---- golden_cases.h, in Python ----------------------------------------------------------------

def ghash(a, b, c):
    h = (a * 0x9E3779B1 ^ b * 0x85EBCA77 ^ c * 0xC2B2AE3D) & M
    h ^= h >> 15
    h = h * 0x2C1B3C6D & M
    h ^= h >> 12
    h = h * 0x297A2D39 & M
    h ^= h >> 15
    return h


def mixed_alpha(h):
    k = (h >> 24) % 3
    a = 0 if k == 0 else 255 if k == 1 else 1 + (h >> 8) % 254
    return a << 24 | (h & 0xFFFFFF)


def src_pixel(src, x, y):
    h = ghash(src + 1, x, y)
    if src == SRC_OPAQUE:
        return 0xFF000000 | h
    if src == SRC_TRANS:
        return (0xFF000000 if h >> 30 else 0) | (h & 0xFFFFFF)
    if src == SRC_PAL:
        return mixed_alpha(ghash(99, h % 256, 7))
    if src == SRC_BOX:
        edge = x < 3 or x > 5 or y < 3 or y > 5
        return (0xFF000000 if edge else 0x90000000) | (h & 0xFFFFFF)
    return mixed_alpha(h)


def source(src):
    w, h = SRC_SIZE[src]
    return np.array([[src_pixel(src, x, y) for x in range(w)] for y in range(h)], np.int64)


def dst_pixels(kind):
    out = np.zeros((H, W), np.int64)
    for y in range(H):
        for x in range(W):
            h = ghash(1000 + kind, x, y)
            out[y, x] = h & 0xFFFF if kind == SCREEN16 else mixed_alpha(h) if kind == IMAGE32 else h
    return out


def scenes():
    """(name, [(op name, args)]) for each scene of golden_cases.h, in order."""
    text = open(CASES_H).read()
    text = text[text.index("golden_scenes[] = {"):]
    out = []
    for m in re.finditer(r'\{"([^"]+)",\s*\d+,\s*\{(.*?)\{GOLDEN_END', text, re.S):
        ops = []
        for op, args in re.findall(r"\{GOLDEN_(\w+), \{([^}]*)\}\}", m.group(2)):
            vals = [int(v) if re.match(r"-?\d+$", v.strip()) else globals()[v.strip()[len("GOLDEN_"):]]
                    for v in args.split(",")]
            ops.append((op, vals))
        out.append((m.group(1), ops))
    return out


def read_goldens(name, n_scenes):
    data = open(os.path.join(GOLDENS, name), "rb").read()
    count = struct.unpack_from("<I", data, 8)[0]
    variants = count // (n_scenes * 3)
    size = 12 + 4 * W * H
    out = {}
    for i in range(count):
        s, v, k = struct.unpack_from("<3I", data, 12 + i * size)
        out[s, v, k] = np.frombuffer(data, "<u4", W * H, 12 + i * size + 12).reshape(H, W).astype(np.int64)
    return out, variants


# ---- the checks -------------------------------------------------------------------------------

def check_filter(fs, all_scenes, goldens, premultiplied):
    """Redoes the filtered stretches into an image with alpha with the port; returns
    (cases, differing)."""
    cases = bad = 0
    for s, (name, ops) in enumerate(all_scenes):
        if not ops or any(op != "STRETCH" for op, _ in ops):
            continue
        img = dst_pixels(IMAGE32)
        for _, a in ops:
            src, dx, dy, dw, dh = a[:5]
            sw0, sh0 = SRC_SIZE[src]
            sr = a[5:9] if a[7] else [0, 0, sw0, sh0]
            # Rect::Intersection with the destination, then StretchBltClipHelper
            x0, y0 = max(dx, 0), max(dy, 0)
            x1, y1 = min(dx + dw, W), min(dy + dh, H)
            if x1 <= x0 or y1 <= y0:
                continue
            xf, yf = sr[2] / dw, sr[3] / dh
            frect = (sr[0] + (x0 - dx) * xf, sr[1] + (y0 - dy) * yf,
                     sr[2] + ((x1 - x0) - dw) * xf, sr[3] + ((y1 - y0) - dh) * yf)
            img = fs.stretch_into(img, x0, y0, x1 - x0, y1 - y0, source(src), frect, premultiplied)
        for (gs, v, k), want in goldens.items():
            if gs != s or k != IMAGE32:
                continue
            cases += 1
            diff = int((want != (img & M)).sum())
            if diff:
                bad += 1
                print(f"  {name}, variant {v}: {diff} pixels differ from the port")
    return cases, bad


def check_sample(sample, all_scenes, goldens, mode):
    """The opaque, unclipped fast stretches of "fast stretches, exact steps" against sample()."""
    cases = bad = 0
    s = next(i for i, (name, _) in enumerate(all_scenes) if name == "fast stretches, exact steps")
    want = goldens[s, 0, SCREEN32]
    for op, a in all_scenes[s][1]:
        if op not in ("STRETCH", "STRETCH_MIR") or a[0] != SRC_OPAQUE:
            continue
        src, dx, dy, dw, dh = a[:5]
        pic = sample(source(src).astype(np.uint32), tuple(a[5:9]), dw, dh, mode, op == "STRETCH_MIR")
        got = want[dy:dy + dh, dx:dx + dw] & 0xFFFFFF
        cases += 1
        diff = int((got != (pic.astype(np.int64) & 0xFFFFFF)).sum())
        if diff:
            bad += 1
            print(f"  {op} at ({dx}, {dy}), {mode}: {diff} pixels differ from sample()")
    return cases, bad


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    repo = sys.argv[1]
    fs, sample = load_filter(repo), load_sample(repo)
    all_scenes = scenes()
    failed = 0
    for name, premultiplied in [("shipped_blit.bin", False), ("default_blit.bin", True)]:
        goldens, _ = read_goldens(name, len(all_scenes))
        n, bad = check_filter(fs, all_scenes, goldens, premultiplied)
        print(f"{name}: filtered stretches into an image with alpha, against filtered_stretch.py"
              f"{' (premultiplied)' if premultiplied else ''}: {n - bad} of {n} cases match")
        failed += bad
    for name, mode in [("saf13_blit.bin", "13"), ("shipped_blit.bin", "shipped"), ("default_blit.bin", "centre")]:
        goldens, _ = read_goldens(name, len(all_scenes))
        n, bad = check_sample(sample, all_scenes, goldens, mode)
        print(f"{name}: fast stretches against sample(mode={mode!r}): {n - bad} of {n} match")
        failed += bad
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
