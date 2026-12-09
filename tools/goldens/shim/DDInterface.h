/* The display the 1.3 blitters read their pixel format from.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/DDInterface.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_DDINTERFACE_H
#define SAF_BLIT_GOLDEN_DDINTERFACE_H

#include "NativeDisplay.h"

namespace Sexy {
class SexyApp;
class D3DInterface;
class DDImage;

class DDInterface : public NativeDisplay {
 public:
  SexyApp* mApp = nullptr;
  D3DInterface* mD3DInterface = nullptr;
  bool mIs3D = false;
  void* mDrawSurface = nullptr;
  int* mRedAddTable = nullptr;
  int* mGreenAddTable = nullptr;
  int* mBlueAddTable = nullptr;
  DDImage* mOldCursorAreaImage = nullptr;
  DDImage* mNewCursorAreaImage = nullptr;
  void AddDDImage(DDImage*) {}
  void RemoveDDImage(DDImage*) {}
};
}  // namespace Sexy

#endif
