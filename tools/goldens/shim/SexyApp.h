/* Older framework versions give images a SexyApp, the game's application class, where 1.3
 * gives them a SexyAppBase. Here it adds nothing.
 * Adapted from the Sandbox core's tools/popcap_goldens/shim/SexyApp.h at commit c3e29f6. */
#ifndef SAF_BLIT_GOLDEN_SEXYAPP_H
#define SAF_BLIT_GOLDEN_SEXYAPP_H

#include "SexyAppBase.h"

namespace Sexy {
class SexyApp : public SexyAppBase {};
}  // namespace Sexy

#endif
