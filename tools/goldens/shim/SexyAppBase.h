/* What the 1.3 image code asks of the application: the 8-bit add table and the display.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/SexyAppBase.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_SEXYAPPBASE_H
#define SAF_BLIT_GOLDEN_SEXYAPPBASE_H

#include "Common.h"
#include "Rect.h"

namespace Sexy {
class MemoryImage;
class DDInterface;
class DDImage;
class Image;

class SexyAppBase {
 public:
  uchar mAdd8BitMaxTable[512];
  DDInterface* mDDInterface = nullptr;
  SexyAppBase() {
    for (int i = 0; i < 512; i++) mAdd8BitMaxTable[i] = (uchar)(i < 256 ? i : 255);
  }
  void AddMemoryImage(MemoryImage*) {}
  void RemoveMemoryImage(MemoryImage*) {}
  void CopyToClipboard(const std::string&) {}
};
extern SexyAppBase* gSexyAppBase;
}  // namespace Sexy

#endif
