/* Stands in for CritSect.h: the golden host has one thread, so a critical section does nothing.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/CritSect.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_CRITSECT_H
#define SAF_BLIT_GOLDEN_CRITSECT_H

namespace Sexy {
class CritSect {};
}  // namespace Sexy

#endif
