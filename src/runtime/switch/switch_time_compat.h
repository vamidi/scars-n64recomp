#pragma once
// devkitA64 newlib declares no timegm(); RT64's bundled implot calls it.
// switch_compat.c provides the definition.
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

time_t timegm(struct tm* tm);

#ifdef __cplusplus
}
#endif
