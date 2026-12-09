/* Checks that saf_blit.h compiles by itself as C99. */
#include "saf_blit.h"

int saf_blit_header_alone_c(void) { return (int)sizeof(saf_blit_state); }
