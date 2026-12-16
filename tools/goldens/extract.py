#!/usr/bin/env python3
"""Copies the SexyAppFramework functions the golden host needs out of a framework source folder
into a build folder outside the repo's tracked files, so host.cpp can compile them against its
shims.

    extract.py [-D NAME=VALUE | -U NAME ...] [--change NAME ...] <SexyAppFramework dir> <build dir>

The folder is the 1.3 SDK drop, or a version-guarded tree, in which case -D SAF_VERSION=0x000610
(say) picks one version: every file is run through unifdef with the given -D and -U options
before anything is taken from it.

--change applies one of the changes in CHANGES to the copied files, for goldens of saf_blit's own
modes, which no framework draws: "premultiplied" makes the filtered stretch weight color by alpha
while it averages, "center" makes the fast stretch sample the middle of each step, and "capped"
holds each channel of the translucent 32-bit fill at 255 instead of carrying into the next. Each
change is written for the shipped framework's text (SAF_VERSION 0x000610) and stops the script
if that text isn't there.

Nothing here is PopCap's: this script only knows the names of the functions to take. What it
writes goes in the build folder, which git ignores.

Adapted from the Sandbox core's tools/popcap_goldens/extract.py at commit c3e29f6, without the
font code its text goldens take.
"""
import os
import re
import subprocess
import sys

# (file, the text a definition starts with). Overloads are told apart by their parameters. A
# leading ? marks a function that only some versions have; it's taken when it's there.
FUNCTIONS = [
    ("Graphics.cpp", "?void GraphicsState::CopyStateFrom("),
    ("Graphics.cpp", "Graphics::Graphics(const Graphics& theGraphics)"),
    ("Graphics.cpp", "Graphics::Graphics(Image* theDestImage)"),
    ("Graphics.cpp", "Graphics::~Graphics()"),
    ("Graphics.cpp", "?void Graphics::PushState()"),
    ("Graphics.cpp", "?void Graphics::PopState()"),
    ("Graphics.cpp", "void Graphics::SetColor("),
    ("Graphics.cpp", "void Graphics::SetDrawMode("),
    ("Graphics.cpp", "void Graphics::SetColorizeImages("),
    ("Graphics.cpp", "void Graphics::SetFastStretch("),
    ("Graphics.cpp", "void Graphics::FillRect(const Rect& theRect)"),
    ("Graphics.cpp", "void Graphics::DrawRect(const Rect& theRect)"),
    ("Graphics.cpp", "void Graphics::FillRect(int theX"),
    ("Graphics.cpp", "void Graphics::DrawRect(int theX"),
    ("Graphics.cpp", "int Graphics::PFCompareInd("),
    ("Graphics.cpp", "int Graphics::PFCompareActive("),
    ("Graphics.cpp", "void Graphics::PFDelete("),
    ("Graphics.cpp", "void Graphics::PFInsert("),
    ("Graphics.cpp", "void Graphics::PolyFill("),
    ("Graphics.cpp", "?bool Graphics::DrawLineClipHelper("),
    ("Graphics.cpp", "void Graphics::DrawLine("),
    ("Graphics.cpp", "void Graphics::DrawImage(Sexy::Image* theImage, int theX, int theY)"),
    ("Graphics.cpp", "void Graphics::DrawImage(Image* theImage, int theX, int theY, const Rect& theSrcRect)"),
    ("Graphics.cpp", "void Graphics::DrawImageMirror(Image* theImage, int theX, int theY, const Rect& theSrcRect, bool mirror)"),
    ("Graphics.cpp", "void Graphics::DrawImageMirror(Image* theImage, const Rect& theDestRect, const Rect& theSrcRect, bool mirror)"),
    ("Graphics.cpp", "void Graphics::DrawImage(Image* theImage, const Rect& theDestRect, const Rect& theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::ClearClipRect()"),
    ("Graphics.cpp", "?void Graphics::SetClipRect(int theX"),
    ("Graphics.cpp", "void Graphics::ClipRect(int theX"),
    ("Graphics.cpp", "void Graphics::Translate(int theTransX"),
    ("Graphics.cpp", "void Graphics::DrawImageBox(const Rect& theSrc"),
    ("Graphics.cpp", "void Graphics::DrawImageCel(Image* theImageStrip, int theX, int theY, int theCel)"),
    ("Graphics.cpp", "void Graphics::DrawImageCel(Image* theImageStrip, int theX, int theY, int theCelCol, int theCelRow)"),
    ("Graphics.cpp", "?void Graphics::SetLinearBlend("),
    ("Graphics.cpp", "?void Graphics::DrawImageF(Image* theImage, float theX, float theY)"),
    ("Graphics.cpp", "?void Graphics::DrawImageF(Image* theImage, float theX, float theY, const Rect& theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::DrawImageRotated(Image* theImage, int theX, int theY, double theRot, const Rect *theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::DrawImageRotatedF(Image* theImage, float theX, float theY, double theRot, const Rect *theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::DrawImageRotated(Image* theImage, int theX, int theY, double theRot, int theRotCenterX, int theRotCenterY, const Rect *theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::DrawImageRotatedF(Image* theImage, float theX, float theY, double theRot, float theRotCenterX, float theRotCenterY, const Rect *theSrcRect)"),
    # the shipped framework's form of the one above, with a whole-number center
    ("Graphics.cpp", "?void Graphics::DrawImageRotatedF(Image* theImage, float theX, float theY, double theRot, int theRotCenterX, int theRotCenterY, const Rect *theSrcRect)"),
    ("Graphics.cpp", "?void Graphics::DrawImageMatrix(Image* theImage, const SexyMatrix3 &theMatrix, float x, float y)"),
    ("Graphics.cpp", "?void Graphics::DrawImageMatrix(Image* theImage, const SexyMatrix3 &theMatrix, const Rect &theSrcRect, float x, float y)"),
    ("Graphics.cpp", "?void Graphics::DrawTriangleTex("),
    ("Graphics.cpp", "?void Graphics::DrawTrianglesTex("),
    ("MemoryImage.cpp", "?MemoryImage::MemoryImage(SexyAppBase* theApp)"),
    ("MemoryImage.cpp", "?MemoryImage::MemoryImage(SexyApp* theApp)"),
    ("MemoryImage.cpp", "MemoryImage::~MemoryImage()"),
    ("MemoryImage.cpp", "?void MemoryImage::Init()"),
    ("MemoryImage.cpp", "void MemoryImage::SetImageMode("),
    ("MemoryImage.cpp", "void MemoryImage::SetVolatile("),
    ("MemoryImage.cpp", "void MemoryImage::DeleteNativeData()"),
    ("MemoryImage.cpp", "void MemoryImage::SetBits("),
    ("MemoryImage.cpp", "void MemoryImage::Create("),
    ("MemoryImage.cpp", "ulong* MemoryImage::GetBits()"),
    ("MemoryImage.cpp", "void MemoryImage::BitsChanged()"),
    ("MemoryImage.cpp", "void MemoryImage::CommitBits()"),
    ("MemoryImage.cpp", "void* MemoryImage::GetNativeAlphaData("),
    ("MemoryImage.cpp", "uchar* MemoryImage::GetRLAlphaData()"),
    ("MemoryImage.cpp", "uchar* MemoryImage::GetRLAdditiveData("),
    ("MemoryImage.cpp", "void MemoryImage::FillRect("),
    ("MemoryImage.cpp", "void MemoryImage::AdditiveBlt("),
    ("MemoryImage.cpp", "void MemoryImage::NormalBlt("),
    ("MemoryImage.cpp", "void MemoryImage::Blt("),
    ("MemoryImage.cpp", "?void MemoryImage::NormalDrawLine("),
    ("MemoryImage.cpp", "?void MemoryImage::AdditiveDrawLine("),
    ("MemoryImage.cpp", "?void MemoryImage::DrawLine("),
    ("MemoryImage.cpp", "bool MemoryImage::StretchBltClipHelper("),
    ("MemoryImage.cpp", "bool MemoryImage::StretchBltMirrorClipHelper("),
    ("MemoryImage.cpp", "void MemoryImage::SlowStretchBlt("),
    ("MemoryImage.cpp", "void MemoryImage::FastStretchBlt("),
    ("MemoryImage.cpp", "void MemoryImage::StretchBlt("),
    ("MemoryImage.cpp", "?void MemoryImage::BltF("),
    ("MemoryImage.cpp", "?bool MemoryImage::BltRotatedClipHelper("),
    ("MemoryImage.cpp", "?void MemoryImage::BltRotated("),
    ("MemoryImage.cpp", "?void MemoryImage::BltMatrixHelper("),
    ("MemoryImage.cpp", "?void MemoryImage::BltMatrix("),
    ("MemoryImage.cpp", "?void MemoryImage::BltTrianglesTexHelper("),
    ("MemoryImage.cpp", "?void MemoryImage::BltTrianglesTex("),
    ("DDImage.cpp", "DDImage::DDImage(DDInterface* theDDInterface)"),
    ("DDImage.cpp", "?void DDImage::Init()"),
    ("DDImage.cpp", "?bool DDImage::Check3D(DDImage"),
    ("DDImage.cpp", "?bool __fastcall DDImage::Check3D(DDImage"),
    ("DDImage.cpp", "?bool DDImage::Check3D(Image"),
    ("DDImage.cpp", "void DDImage::CommitBits()"),
    ("DDImage.cpp", "void DDImage::FillRect("),
    ("DDImage.cpp", "void DDImage::NormalFillRect("),
    ("DDImage.cpp", "void DDImage::AdditiveFillRect("),
    ("DDImage.cpp", "void DDImage::NormalDrawLine("),
    ("DDImage.cpp", "void DDImage::AdditiveDrawLine("),
    ("DDImage.cpp", "void DDImage::DrawLine("),
    ("DDImage.cpp", "void DDImage::NormalBlt("),
    ("DDImage.cpp", "void DDImage::NormalBltMirror("),
    ("DDImage.cpp", "void DDImage::AdditiveBlt("),
    ("DDImage.cpp", "void DDImage::AdditiveBltMirror("),
    ("DDImage.cpp", "void DDImage::Blt("),
    ("DDImage.cpp", "void DDImage::BltMirror("),
    ("DDImage.cpp", "void DDImage::StretchBlt("),
    ("DDImage.cpp", "void DDImage::StretchBltMirror("),
    ("DDImage.cpp", "?void DDImage::BltF("),
    ("DDImage.cpp", "?void DDImage::BltRotated("),
    ("DDImage.cpp", "?void DDImage::BltMatrix("),
    ("DDImage.cpp", "?void DDImage::BltTrianglesTex("),
]

# Files taken whole. They need only Common.h and ddraw.h, which the host shims, and the
# blitters' .inc files, which the extracted functions include.
HEADERS = ["Rect.h", "Point.h", "Color.h", "Color.cpp", "Image.h", "Image.cpp", "MemoryImage.h",
           "DDImage.h", "Graphics.h", "NativeDisplay.h", "NativeDisplay.cpp", "TriVertex.h"]
INC_PREFIXES = ("DDI_", "MI_")
# The rotated blits' shared loop, and the software triangle renderer the matrix and triangle
# draws use, with the matrix and vector classes they need. Taken whole when the tree has them.
OPTIONAL_FILES = ["BltRotatedHelper.inc", "SexyMatrix.h", "SexyMatrix.cpp", "SexyVector.h", "SWTri.h"]
SWTRI_PREFIX = "SWTri"


def for_this_host(name, lines):
    """The triangle renderer's files, made to compile with clang on a 64-bit machine: its 32-bit
    pixels are spelled unsigned long and its vertex color long, which are 64 bits here, and
    one branch holds an MSVC inline assembler no-op."""
    if not name.startswith(SWTRI_PREFIX):
        return lines
    out = []
    for line in lines:
        line = re.sub(r"\bunsigned long\b", "unsigned int", line)
        line = re.sub(r"\blong(\s+mDiffuse)", r"int\1", line)
        line = line.replace("_asm nop;", ";")
        out.append(line)
    return out


# The color the filtered stretch reads is premultiplied as it's read, and the alpha is divided
# back out before the last loop stores it. host.cpp defines the two helpers.
PREMULTIPLIED = [
    ("MI_SlowStretchBlt.inc", r"= READ_COLOR\((s1|s\+\+|s)\);", r"= GoldenPremultiply(READ_COLOR(\1));", 4),
    ("MI_SlowStretchBlt.inc", r"(\n([ \t]*)int a = \(\*p\+\+\) >> 16;\r?\n)",
     r"\1\2GoldenDivideOut(b, g, r, a);\n", 1),
]
# The shipped walk steps before it reads, so it starts half a step back to read the middle of
# each step; the rows start half a step on.
CENTER = [
    (name, pattern, repl, count)
    for name in ("DDI_FastStretch.inc", "DDI_FastStretch_Additive.inc")
    for pattern, repl, count in [
        (r"int aFPSrcX = theSrcRect\.mX \* 0x10000;",
         "int aFPSrcX = (int) (theSrcRect.mX * 0x10000) - anAddX + anAddX / 2;", 4),
        (r"(int anAddY = \(theSrcRect\.mHeight \* 0x10000\) / theDestRect\.mHeight;)",
         r"\1 aFPSrcY += anAddY / 2;", 1),
    ]
]
# The translucent 32-bit fill, and the level or upright line drawn the same way in
# DDImage::NormalDrawLine, add the color's and the destination's parts of each channel and
# holds the sum at the channel's mask, instead of adding all three into one word, where a
# channel at 256 carries into the next. host.cpp defines the helper.
# The fill is one of the gathered functions, so this edits saf_extracted.inc, which main writes
# after the copied files; change() runs it there.
CAPPED = [
    ("saf_extracted.inc",
     r"(ulong dest = \*aDestPixels;\s*\*\(aDestPixels\+\+\) = )src \+\s*"
     r"(\(\(\(\(\(dest & aRMask\)[^\n]*?) \+\s*"
     r"(\(\(\(\(\(dest & aGMask\)[^\n]*?) \+\s*"
     r"(\(\(\(\(\(dest & aBMask\)[^\n]*?);",
     r"\1GoldenCappedSum(src, \2, \3, \4, aRMask, aGMask, aBMask);", 2),
]
CHANGES = {"premultiplied": PREMULTIPLIED, "center": CENTER, "capped": CAPPED}


def change(build, edits):
    """Applies (file, pattern, replacement, expected count) edits to the copies in build."""
    for name, pattern, repl, count in edits:
        path = os.path.join(build, name)
        with open(path, encoding="latin-1") as f:
            text = f.read()
        text, n = re.subn(pattern, repl, text)
        if n != count:
            sys.exit(f"extract.py: {name}: {pattern!r} matched {n} times, not {count}")
        with open(path, "w", encoding="latin-1") as f:
            f.write(text)


def strip_for_braces(line, in_block):
    """The line with comments and string or character literals blanked, for brace counting."""
    out = []
    i = 0
    while i < len(line):
        if in_block:
            j = line.find("*/", i)
            if j < 0:
                return "".join(out), True
            i = j + 2
            in_block = False
            continue
        c = line[i]
        if line.startswith("//", i):
            break
        if line.startswith("/*", i):
            in_block = True
            i += 2
            continue
        if c in "\"'":
            q = c
            i += 1
            while i < len(line) and line[i] != q:
                i += 2 if line[i] == "\\" else 1
            i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out), in_block


class Missing(Exception):
    pass


def extract(lines, start_text, path):
    starts = [i for i, l in enumerate(lines) if l.lstrip().startswith(start_text)]
    if len(starts) != 1:
        raise Missing(f"{len(starts)} definitions in {os.path.basename(path)} start with {start_text!r}")
    i = starts[0]
    depth = 0
    seen_open = False
    in_block = False
    out = []
    while i < len(lines):
        out.append(lines[i])
        code, in_block = strip_for_braces(lines[i], in_block)
        depth += code.count("{") - code.count("}")
        if "{" in code:
            seen_open = True
        if seen_open and depth == 0:
            return out, starts[0] + 1
        i += 1
    raise Missing(f"no end for {start_text!r} in {os.path.basename(path)}")


def hoist_loop_vars(lines):
    """For a function written for MSVC's old for-scoping, where a variable declared in a for
    statement lives on after the loop: moves the declaration in front of the loop when the
    function uses the variable in a later for statement without declaring it."""
    text = "".join(lines)
    out = list(lines)
    for i, line in enumerate(lines):
        m = re.match(r"(\s*)for \(int (\w+) =", line)
        if not m:
            continue
        indent, var = m.groups()
        later = "".join(lines[i + 1:])
        if re.search(r"for \(%s =" % var, later):
            out[i] = f"{indent}int {var};\n" + line.replace(f"for (int {var} =", f"for ({var} =", 1)
    return out


def read(path, defines):
    """The file's lines, with the given version guards resolved when there are any."""
    if not defines:
        with open(path, encoding="latin-1") as f:
            return f.read().splitlines(keepends=True)
    # unifdef exits 1 when it changed something, 0 when it didn't, 2 on trouble. Some files end
    # inside a comment, which unifdef's C parsing rejects; those go through as plain text.
    run = ["unifdef", "-x2"] + defines
    done = subprocess.run(run + [path], capture_output=True)
    if done.returncode == 2:
        done = subprocess.run(run + ["-t", path], capture_output=True)
    if done.returncode == 2:
        sys.exit(f"extract.py: unifdef failed on {path}: {done.stderr.decode(errors='replace')}")
    return done.stdout.decode("latin-1").splitlines(keepends=True)


def main():
    args = sys.argv[1:]
    defines = []
    changes = []
    while len(args) >= 2 and args[0] in ("-D", "-U", "--change"):
        if args[0] == "--change":
            if args[1] not in CHANGES:
                sys.exit(f"extract.py: no change named {args[1]!r}")
            changes.append(args[1])
        else:
            defines.append(args[0] + args[1])
        args = args[2:]
    if len(args) != 2:
        sys.exit(__doc__)
    sdk, build = args
    os.makedirs(build, exist_ok=True)
    present = set(os.listdir(sdk))
    names = HEADERS + sorted(n for n in present if n.startswith(INC_PREFIXES) and n.endswith(".inc"))
    names += [n for n in OPTIONAL_FILES if n in present]
    names += sorted(n for n in present if n.startswith(SWTRI_PREFIX) and n.endswith(".cpp"))
    for n in names:
        with open(os.path.join(build, n), "w", encoding="latin-1") as f:
            f.writelines(for_this_host(n, read(os.path.join(sdk, n), defines)))
    gathered = "saf_extracted.inc"
    for c in changes:
        change(build, [e for e in CHANGES[c] if e[0] != gathered])
    cache = {}
    body = ["// Taken from %s by extract.py%s, for the golden host only.\n" %
            (sdk, " with " + " ".join(defines) if defines else "")]
    missing = []
    for name, start in FUNCTIONS:
        optional = start.startswith("?")
        start = start.lstrip("?")
        path = os.path.join(sdk, name)
        if path not in cache:
            cache[path] = read(path, defines)
        try:
            text, line_no = extract(cache[path], start, path)
        except Missing as e:
            if not optional:
                missing.append(str(e))
            continue
        if not defines:
            body.append(f'#line {line_no} "{name}"\n')
        body.extend(hoist_loop_vars(text))
        body.append("\n")
    if missing:
        sys.exit("extract.py:\n  " + "\n  ".join(missing))
    with open(os.path.join(build, gathered), "w", encoding="latin-1") as f:
        f.writelines(body)
    for c in changes:
        change(build, [e for e in CHANGES[c] if e[0] == gathered])


if __name__ == "__main__":
    main()
