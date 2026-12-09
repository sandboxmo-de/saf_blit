// Checks that saf_blit.h compiles by itself as C++ and declares its functions extern "C".
#include "saf_blit.h"

extern "C" int saf_blit_header_alone_cxx() {
  void (*fill)(const saf_blit_state*, const saf_blit_dest*, const saf_blit_rect*) = saf_blit_fill_rect;
  return fill != 0 ? (int)sizeof(saf_blit_state) : 0;
}
