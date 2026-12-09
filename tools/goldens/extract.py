#!/usr/bin/env python3
"""Copies the SexyAppFramework functions the golden host needs out of a framework source folder
into a build folder outside the repo's tracked files, so host.cpp can compile them against its
shims.

    extract.py [-D NAME=VALUE | -U NAME ...] <SexyAppFramework dir> <build dir>

The folder is the 1.3 SDK drop, or a version-guarded tree, in which case -D SAF_VERSION=0x000610
(say) picks one version: every file is run through unifdef with the given -D and -U options
before anything is taken from it.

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
]

# Files taken whole. They need only Common.h and ddraw.h, which the host shims, and the
# blitters' .inc files, which the extracted functions include.
HEADERS = ["Rect.h", "Point.h", "Color.h", "Color.cpp", "Image.h", "Image.cpp", "MemoryImage.h",
           "DDImage.h", "Graphics.h", "NativeDisplay.h", "NativeDisplay.cpp", "TriVertex.h"]
INC_PREFIXES = ("DDI_", "MI_")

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
    while len(args) >= 2 and args[0] in ("-D", "-U"):
        defines.append(args[0] + args[1])
        args = args[2:]
    if len(args) != 2:
        sys.exit(__doc__)
    sdk, build = args
    os.makedirs(build, exist_ok=True)
    names = HEADERS + sorted(n for n in os.listdir(sdk) if n.startswith(INC_PREFIXES) and n.endswith(".inc"))
    for n in names:
        with open(os.path.join(build, n), "w", encoding="latin-1") as f:
            f.writelines(read(os.path.join(sdk, n), defines))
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
    with open(os.path.join(build, "saf_extracted.inc"), "w", encoding="latin-1") as f:
        f.writelines(body)


if __name__ == "__main__":
    main()
