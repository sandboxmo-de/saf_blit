/* The 3D device. mIs3D is always false in the golden host, so none of this runs.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/D3DInterface.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_D3DINTERFACE_H
#define SAF_BLIT_GOLDEN_D3DINTERFACE_H

#include "Common.h"

namespace Sexy {
class Image;
class MemoryImage;
class Color;
template <class T> class TRect;
typedef TRect<int> Rect;

class D3DInterface {
 public:
  std::list<int> mTransformStack;
  [[noreturn]] static void unused() {
    std::fprintf(stderr, "golden host: a 3D path was reached\n");
    std::abort();
  }
  bool RecoverBits(MemoryImage*) { return false; }
  void FillRect(const Rect&, const Color&, int) { unused(); }
  void DrawLine(double, double, double, double, const Color&, int) { unused(); }
  void Blt(Image*, int, int, const Rect&, const Color&, int) { unused(); }
  void BltMirror(Image*, int, int, const Rect&, const Color&, int, bool = false) { unused(); }
  void StretchBlt(Image*, const Rect&, const Rect&, const Rect*, const Color&, int, bool, bool = false) {
    unused();
  }
};
}  // namespace Sexy

#endif
