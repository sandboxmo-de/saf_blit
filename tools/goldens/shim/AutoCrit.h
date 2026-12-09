/* Stands in for AutoCrit.h; see CritSect.h.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/AutoCrit.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_AUTOCRIT_H
#define SAF_BLIT_GOLDEN_AUTOCRIT_H

#include "CritSect.h"

namespace Sexy {
class AutoCrit {
 public:
  explicit AutoCrit(CritSect&) {}
};
}  // namespace Sexy

#endif
