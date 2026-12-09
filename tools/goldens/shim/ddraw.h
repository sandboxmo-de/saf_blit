/* The few DirectDraw types the 1.3 blitters name. A surface here is a plain pixel buffer; the
 * golden host never takes the hardware paths, so Blt only has to exist.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/ddraw.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_DDRAW_H
#define SAF_BLIT_GOLDEN_DDRAW_H

#include "Common.h"

typedef long HRESULT;
#define DD_OK 0
#define DDLOCK_SURFACEMEMORYPTR 0
#define DDLOCK_WAIT 1
#define DDBLT_WAIT 0x01000000
#define DDBLT_KEYSRC 0x00008000

struct DDPIXELFORMAT {
  DWORD dwRGBBitCount, dwRBitMask, dwGBitMask, dwBBitMask;
};

struct DDSURFACEDESC {
  int32_t lPitch;
  void* lpSurface;
  DDPIXELFORMAT ddpfPixelFormat;
};

struct DDBLTFX {
  DWORD dwSize;
};

struct GoldenSurface {
  DDSURFACEDESC desc;
  HRESULT Lock(void*, DDSURFACEDESC* out, DWORD, void*) {
    *out = desc;
    return DD_OK;
  }
  HRESULT Unlock(void*) { return DD_OK; }
  HRESULT Blt(RECT*, GoldenSurface*, RECT*, DWORD, DDBLTFX*) {
    std::fprintf(stderr, "golden host: a DirectDraw hardware blit was reached\n");
    std::abort();
  }
  void Release() {}
};
typedef GoldenSurface* LPDIRECTDRAWSURFACE;

#define ZeroMemory(p, n) std::memset((p), 0, (n))

#endif
