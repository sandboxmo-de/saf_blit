// Draws the cases in test/golden_cases.h and test/golden_xform_cases.h with SexyAppFramework's
// own drawing code and writes the resulting pixels, for test_saf_blit.c to compare saf_blit
// against. It's built once per framework version (SAF_VERSION): 1.3 from the SDK drop, and
// 0x000610, the framework Insaniquarium shipped with, from a version-guarded tree.
//
// Adapted from the Sandbox core's tools/popcap_goldens/host.cpp at commit c3e29f6, keeping only
// the blit goldens (the Sandbox's copy also draws text and real art).
//
// It compiles against the functions extract.py copies out of the user's SDK, the SDK headers
// it copies alongside, and the shims in shim/. Build and run it with make_goldens.sh.
//
//     host <blit output file> [<xform output file>]
//
// The second file holds the rotated, sub-pixel, matrix and triangle cases, which only framework
// versions with 1.3's software triangle renderer can draw.
//
// Displays are faked with plain buffers: a DDImage's surface is memory this program owns, and
// an image with alpha draws straight onto its bits. Only software paths are reachable; the shims
// abort if a hardware or 3D path is taken.
#include "Common.h"
#include "D3DInterface.h"
#include "DDImage.h"
#include "DDInterface.h"
#include "Graphics.h"
#include "SexyApp.h"
#include "SexyAppBase.h"

namespace Sexy {
SexyAppBase* gSexyAppBase;
}
// 1.3 sets this when the display's blue mask is below green and green below red, which holds
// for both displays here.
bool gOptimizeSoftwareDrawing = true;
using namespace Sexy;

#if SAF_VERSION >= 0x013000
#include "SWTri.h"
#endif

// For extract.py's "premultiplied" change, which has the filtered stretch call these: the
// color is weighted by alpha as each pixel is read, rounded, and divided back out of the sums
// before they're stored, clamped to 255.
static inline ulong GoldenPremultiply(ulong p) {
  ulong a = p >> 24;
  ulong b = ((p & 0xff) * a + 127) / 255, g = ((p >> 8 & 0xff) * a + 127) / 255, r = ((p >> 16 & 0xff) * a + 127) / 255;
  return a << 24 | r << 16 | g << 8 | b;
}

static inline ulong GoldenCappedSum(ulong src, ulong r, ulong g, ulong b, ulong rm, ulong gm, ulong bm) {
  ulong sr = (src & rm) + r, sg = (src & gm) + g, sb = (src & bm) + b;
  return (sr > rm ? rm : sr) | (sg > gm ? gm : sg) | (sb > bm ? bm : sb);
}

static inline int golden_divide_out(int c, int a) {
  int v = (c * 255 + a / 2) / a;
  return v > 255 ? 255 : v;
}

static inline void GoldenDivideOut(int& b, int& g, int& r, int a) {
  if (a == 0) return;
  b = golden_divide_out(b, a);
  g = golden_divide_out(g, a);
  r = golden_divide_out(r, a);
}

#include "Color.cpp"
#include "Image.cpp"
#include "NativeDisplay.cpp"
#include "saf_extracted.inc"

#if SAF_VERSION >= 0x013000
#include "SexyMatrix.cpp"
// Last: the triangle renderer defines a swap macro that it never takes back.
#include "SWTri.cpp"
#endif

#include "golden_cases.h"
#include "golden_xform_cases.h"

#if SAF_VERSION >= 0x013000
Image GraphicsState::mStaticImage;
#else
Image Graphics::mStaticImage;
#endif
const Point* Graphics::mPFPoints;

// ---- the parts of MemoryImage and DDImage the cases never reach -------------------------------

[[noreturn]] static void unreachable(const char* what) {
  std::fprintf(stderr, "golden host: %s was reached\n", what);
  std::abort();
}

#if SAF_VERSION >= 0x013000
void MemoryImage::PurgeBits() {}
void MemoryImage::DeleteSWBuffers() {}
void MemoryImage::Delete3DBuffers() {}
void MemoryImage::DeleteExtraBuffers() {}
void MemoryImage::ReInit() {}
void MemoryImage::Clear() { unreachable("MemoryImage::Clear"); }
void MemoryImage::ClearRect(const Rect&) { unreachable("MemoryImage::ClearRect"); }
void MemoryImage::DrawLineAA(double, double, double, double, const Color&, int) { unreachable("DrawLineAA"); }
bool MemoryImage::Palletize() { return false; }
void MemoryImage::FillScanLinesWithCoverage(Span*, int, const Color&, int, const BYTE*, int, int, int, int) {
  unreachable("FillScanLinesWithCoverage");
}

DDImage::~DDImage() { delete mSurface; }
void DDImage::ReInit() {}
void DDImage::SetVideoMemory(bool) {}
void DDImage::RehupFirstPixelTrans() {}
void DDImage::NormalDrawLineAA(double, double, double, double, const Color&) { unreachable("NormalDrawLineAA"); }
void DDImage::AdditiveDrawLineAA(double, double, double, double, const Color&) { unreachable("AdditiveDrawLineAA"); }
void DDImage::FillScanLinesWithCoverage(Span*, int, const Color&, int, const BYTE*, int, int, int, int) {
  unreachable("FillScanLinesWithCoverage");
}
void DDImage::SetSurface(LPDIRECTDRAWSURFACE) { unreachable("SetSurface"); }
void DDImage::Create(int, int) { unreachable("DDImage::Create"); }
bool DDImage::PolyFill3D(const Point[], int, const Rect*, const Color&, int, int, int, bool) { return false; }
void DDImage::DrawLineAA(double, double, double, double, const Color&, int) { unreachable("DrawLineAA"); }
bool DDImage::Palletize() { return false; }
void DDImage::PurgeBits() {}
void DDImage::DeleteNativeData() { MemoryImage::DeleteNativeData(); }
void DDImage::DeleteExtraBuffers() {}
#else
void MemoryImage::DeleteSWBuffers() {}
void MemoryImage::Delete3DBuffers() {}
void MemoryImage::DeleteExtraBuffers() {}
void MemoryImage::Clear() { unreachable("MemoryImage::Clear"); }
void MemoryImage::ClearRect(const Rect&) { unreachable("MemoryImage::ClearRect"); }
bool MemoryImage::Palletize() { return false; }

DDImage::~DDImage() { delete mSurface; }
void DDImage::SetVideoMemory(bool) {}
void DDImage::RehupFirstPixelTrans() {}
void DDImage::SetSurface(LPDIRECTDRAWSURFACE) { unreachable("SetSurface"); }
void DDImage::Create(int, int) { unreachable("DDImage::Create"); }
bool DDImage::PolyFill3D(const Point[], int, const Rect*, const Color&, int, int, int) { return false; }
bool DDImage::Palletize() { return false; }
void DDImage::DeleteExtraBuffers() {}
#endif

// A DDImage's surface. A display target gets one at creation, over a buffer of the display's
// format. An image with alpha gets one the first time something asks, over its own 32-bit bits:
// 1.3 would build a surface from the bits instead, and the pixels come out the same.
LPDIRECTDRAWSURFACE DDImage::GetSurface() {
  if (mSurface == NULL) {
    mSurface = new GoldenSurface();
    mSurface->desc.lpSurface = MemoryImage::GetBits();
    mSurface->desc.lPitch = mWidth * 4;
    mSurface->desc.ddpfPixelFormat = {32, 0xff0000, 0xff00, 0xff};
  }
  return mSurface;
}

bool DDImage::LockSurface() {
  if (mLockCount++ == 0) GetSurface()->Lock(NULL, &mLockedSurfaceDesc, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL);
  return true;
}

bool DDImage::UnlockSurface() {
  if (--mLockCount == 0) mSurface->Unlock(NULL);
  return true;
}

// These two keep the surface and the bits: here the surface is the bits, not a copy of them.
void DDImage::BitsChanged() { MemoryImage::BitsChanged(); }
void DDImage::DeleteAllNonSurfaceData() { MemoryImage::DeleteNativeData(); }

ulong* DDImage::GetBits() { return MemoryImage::GetBits(); }

// ---- displays -----------------------------------------------------------------------------------

struct Display {
  DDInterface dd;
  int red_add[64], green_add[128], blue_add[64];
  int red_add32[511], green_add32[511], blue_add32[511];
};

static void set_channel(int max, int* table, int bits, int shift, ulong mask, int& out_bits, int& out_shift,
                        ulong& out_mask, int*& out_table) {
  for (int i = 0; i < max * 2 + 1; i++) table[i] = i < max ? i : max;
  out_bits = bits;
  out_shift = shift;
  out_mask = mask;
  out_table = table;
}

static void display_init(Display& d, int kind, SexyApp* app) {
  d.dd.mApp = app;
  if (kind == GOLDEN_SCREEN16) {
    d.dd.mRGBBits = 16;
    set_channel(31, d.red_add, 5, 11, 0xf800, d.dd.mRedBits, d.dd.mRedShift, d.dd.mRedMask, d.dd.mRedAddTable);
    set_channel(63, d.green_add, 6, 5, 0x7e0, d.dd.mGreenBits, d.dd.mGreenShift, d.dd.mGreenMask, d.dd.mGreenAddTable);
    set_channel(31, d.blue_add, 5, 0, 0x1f, d.dd.mBlueBits, d.dd.mBlueShift, d.dd.mBlueMask, d.dd.mBlueAddTable);
  } else {
    d.dd.mRGBBits = 32;
    set_channel(255, d.red_add32, 8, 16, 0xff0000, d.dd.mRedBits, d.dd.mRedShift, d.dd.mRedMask, d.dd.mRedAddTable);
    set_channel(255, d.green_add32, 8, 8, 0xff00, d.dd.mGreenBits, d.dd.mGreenShift, d.dd.mGreenMask,
                d.dd.mGreenAddTable);
    set_channel(255, d.blue_add32, 8, 0, 0xff, d.dd.mBlueBits, d.dd.mBlueShift, d.dd.mBlueMask, d.dd.mBlueAddTable);
  }
}

// ---- the cases ----------------------------------------------------------------------------------

static MemoryImage* make_source(SexyApp* app, int src) {
  int w = golden_src_size[src][0], h = golden_src_size[src][1];
  MemoryImage* img = new MemoryImage(app);
  img->Create(w, h);
  if (src == GOLDEN_SRC_PAL) {
    img->mColorTable = new ulong[256];
    img->mColorIndices = new uchar[w * h];
    for (int i = 0; i < 256; i++) img->mColorTable[i] = golden_palette((uint32_t)i);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) img->mColorIndices[y * w + x] = (uchar)golden_src_pixel(src, x, y);
  } else {
    ulong* bits = img->GetBits();
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) bits[y * w + x] = golden_src_pixel(src, x, y);
  }
  if (src == GOLDEN_SRC_STRIP) img->mNumCols = 3;
  img->BitsChanged();
  img->CommitBits();
  return img;
}

static Rect src_rect(MemoryImage* img, const int32_t* r) {
  return r[2] ? Rect(r[0], r[1], r[2], r[3]) : Rect(0, 0, img->mWidth, img->mHeight);
}

static void draw_scene(Graphics& g, const GoldenScene& scene, MemoryImage** sources) {
  for (const GoldenOp* op = scene.ops; op->op != GOLDEN_END; op++) {
    const int32_t* a = op->a;
    switch (op->op) {
      case GOLDEN_TRANSLATE: g.Translate(a[0], a[1]); break;
      case GOLDEN_CLIP: g.ClipRect(a[0], a[1], a[2], a[3]); break;
      case GOLDEN_FAST: g.SetFastStretch(a[0] != 0); break;
      case GOLDEN_FILL: g.FillRect(a[0], a[1], a[2], a[3]); break;
      case GOLDEN_RECT: g.DrawRect(a[0], a[1], a[2], a[3]); break;
      case GOLDEN_LINE: g.DrawLine(a[0], a[1], a[2], a[3]); break;
      case GOLDEN_POLY: {
        Point pts[16];
        for (int i = 0; i < a[0]; i++) pts[i] = Point(golden_points[a[2] + i][0], golden_points[a[2] + i][1]);
        g.PolyFill(pts, a[0], a[1] != 0);
        break;
      }
      case GOLDEN_BLIT:
        if (a[5]) g.DrawImage(sources[a[0]], a[1], a[2], src_rect(sources[a[0]], a + 3));
        else g.DrawImage(sources[a[0]], a[1], a[2]);
        break;
      case GOLDEN_MIRROR: g.DrawImageMirror(sources[a[0]], a[1], a[2], src_rect(sources[a[0]], a + 3), true); break;
      case GOLDEN_CEL: g.DrawImageCel(sources[a[0]], a[1], a[2], a[3]); break;
      case GOLDEN_STRETCH:
      case GOLDEN_STRETCH_MIR: {
        Rect dst(a[1], a[2], a[3], a[4]);
        Rect src = src_rect(sources[a[0]], a + 5);
        if (op->op == GOLDEN_STRETCH) g.DrawImage(sources[a[0]], dst, src);
        else g.DrawImageMirror(sources[a[0]], dst, src, true);
        break;
      }
      case GOLDEN_BOX: {
        MemoryImage* img = sources[a[0]];
        g.DrawImageBox(Rect(0, 0, img->mWidth, img->mHeight), Rect(a[1], a[2], a[3], a[4]), img);
        break;
      }
    }
  }
}

#if SAF_VERSION >= 0x013000
static void draw_xform_scene(Graphics& g, const GoldenXScene& scene, MemoryImage** sources) {
  for (const GoldenXOp* op = scene.ops; op->op != GX_END; op++) {
    const int32_t* i = op->i;
    const float* f = op->f;
    MemoryImage* img = sources[op->src];
    Rect rect = src_rect(img, i);
    const Rect* rect_or_null = i[2] ? &rect : NULL;
    switch (op->op) {
      case GX_TRANSLATE: g.Translate(i[0], i[1]); break;
      case GX_CLIP: g.ClipRect(i[0], i[1], i[2], i[3]); break;
      case GX_LINEAR: g.SetLinearBlend(i[0] != 0); break;
      case GX_ROTATE:
        if (op->form == GX_ROT_CENTER) g.DrawImageRotatedF(img, f[0], f[1], op->rot, f[2], f[3], rect_or_null);
        else if (op->form == GX_ROT_INT) g.DrawImageRotated(img, (int)f[0], (int)f[1], op->rot, rect_or_null);
        else g.DrawImageRotatedF(img, f[0], f[1], op->rot, rect_or_null);
        break;
      case GX_BLIT_F:
        if (i[2]) g.DrawImageF(img, f[0], f[1], rect);
        else g.DrawImageF(img, f[0], f[1]);
        break;
      case GX_MATRIX: {
        SexyMatrix3 m;
        m.m00 = f[0], m.m01 = f[1], m.m02 = f[2];
        m.m10 = f[3], m.m11 = f[4], m.m12 = f[5];
        m.m20 = 0, m.m21 = 0, m.m22 = 1;
        if (i[2]) g.DrawImageMatrix(img, m, rect, f[6], f[7]);
        else g.DrawImageMatrix(img, m, f[6], f[7]);
        break;
      }
      case GX_TRIS: {
        TriVertex tv[16][3];
        for (int t = 0; t < i[1]; t++)
          for (int c = 0; c < 3; c++) {
            const GoldenTri& gt = golden_tris[i[0] + t][c];
            tv[t][c] = TriVertex(gt.x, gt.y, gt.u, gt.v, gt.color);
          }
        g.DrawTrianglesTex(img, tv, i[1]);
        break;
      }
    }
  }
}
#endif

static void put32(FILE* f, uint32_t v) {
  uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
  fwrite(b, 1, 4, f);
}

// Draws one case: scene s of the blit set (xform 0) or the xform set (xform 1), variant v, onto
// a fresh destination of kind k, and writes its header and pixels.
static void draw_case(FILE* out, SexyApp& app, int xform, int s, int v, int k) {
  Display disp;
  display_init(disp, k, &app);
  app.mDDInterface = &disp.dd;

  DDImage* dst = new DDImage(&disp.dd);
  dst->mWidth = GOLDEN_W;
  dst->mHeight = GOLDEN_H;
  // Rows past the bottom catch what a version's mis-stepped line writes beyond the
  // surface (version 0x000610's steep additive 32-bit line steps two rows at a time).
  static uint32_t buf32[GOLDEN_W * GOLDEN_H * 4];
  static uint16_t buf16[GOLDEN_W * GOLDEN_H * 4];
  if (k == GOLDEN_IMAGE32) {
    ulong* bits = dst->GetBits();
    for (int y = 0; y < GOLDEN_H; y++)
      for (int x = 0; x < GOLDEN_W; x++) bits[y * GOLDEN_W + x] = golden_dst_pixel(k, x, y);
    dst->mHasAlpha = true;
    dst->mHasTrans = true;
    dst->mForcedMode = true;
  } else {
    dst->mSurface = new GoldenSurface();
    DDSURFACEDESC& desc = dst->mSurface->desc;
    for (int y = 0; y < GOLDEN_H; y++) {
      for (int x = 0; x < GOLDEN_W; x++) {
        if (k == GOLDEN_SCREEN16) buf16[y * GOLDEN_W + x] = (uint16_t)golden_dst_pixel(k, x, y);
        else buf32[y * GOLDEN_W + x] = golden_dst_pixel(k, x, y);
      }
    }
    if (k == GOLDEN_SCREEN16) {
      desc.lpSurface = buf16;
      desc.lPitch = GOLDEN_W * 2;
      desc.ddpfPixelFormat = {16, 0xf800, 0x7e0, 0x1f};
    } else {
      desc.lpSurface = buf32;
      desc.lPitch = GOLDEN_W * 4;
      desc.ddpfPixelFormat = {32, 0xff0000, 0xff00, 0xff};
    }
  }

  MemoryImage* sources[GOLDEN_SOURCES];
  for (int i = 0; i < GOLDEN_SOURCES; i++) sources[i] = make_source(&app, i);

  {
    Graphics g(dst);
    const GoldenVariant& var = golden_variants[v];
    g.SetColor(Color((int)(var.color >> 16 & 0xff), (int)(var.color >> 8 & 0xff), (int)(var.color & 0xff),
                     (int)(var.color >> 24)));
    g.SetDrawMode(var.additive ? Graphics::DRAWMODE_ADDITIVE : Graphics::DRAWMODE_NORMAL);
    g.SetColorizeImages(var.colorize != 0);
#if SAF_VERSION >= 0x013000
    if (xform) draw_xform_scene(g, golden_xform_scenes[s], sources);
    else
#endif
      draw_scene(g, golden_scenes[s], sources);
  }

  put32(out, (uint32_t)s);
  put32(out, (uint32_t)v);
  put32(out, (uint32_t)k);
  for (int y = 0; y < GOLDEN_H; y++) {
    for (int x = 0; x < GOLDEN_W; x++) {
      int i = y * GOLDEN_W + x;
      if (k == GOLDEN_IMAGE32) put32(out, dst->mBits[i]);
      else if (k == GOLDEN_SCREEN16) put32(out, buf16[i]);
      else put32(out, buf32[i]);
    }
  }
  for (int i = 0; i < GOLDEN_SOURCES; i++) delete sources[i];
  delete dst;
}

static bool write_set(const char* path, SexyApp& app, int xform) {
  FILE* out = std::fopen(path, "wb");
  if (!out) {
    std::perror(path);
    return false;
  }
  int scenes = xform ? GOLDEN_XFORM_SCENES : GOLDEN_SCENES;
  put32(out, xform ? GOLDEN_XFORM_MAGIC : GOLDEN_MAGIC);
  put32(out, xform ? GOLDEN_XFORM_VERSION : GOLDEN_VERSION);
  put32(out, (uint32_t)(scenes * GOLDEN_VARIANTS * GOLDEN_KINDS));
  for (int s = 0; s < scenes; s++)
    for (int v = 0; v < GOLDEN_VARIANTS; v++)
      for (int k = 0; k < GOLDEN_KINDS; k++) draw_case(out, app, xform, s, v, k);
  return std::fclose(out) == 0;
}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) {
    std::fprintf(stderr, "usage: host <blit output file> [<xform output file>]\n");
    return 2;
  }
  SexyApp app;
  gSexyAppBase = &app;
  if (!write_set(argv[1], app, 0)) return 1;
  if (argc == 3) {
#if SAF_VERSION >= 0x013000
    SWTri_AddAllDrawTriFuncs();
    if (!write_set(argv[2], app, 1)) return 1;
#else
    std::fprintf(stderr, "golden host: this framework version has no rotated or triangle draws\n");
    return 2;
#endif
  }
  return 0;
}
