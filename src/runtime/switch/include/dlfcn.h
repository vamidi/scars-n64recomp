#pragma once
// Horizon has no dynamic loader. devkitA64 newlib does not ship <dlfcn.h>,
// but pinned third-party code (RT64's bundled volk, librecomp's mod loader)
// includes it unconditionally. The loader is never used on this target:
// plume initialises the static nxvk ICD through volkInitializeCustom, and
// native mods are unavailable.
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_LOCAL 0
#define RTLD_GLOBAL 0x100

void* dlopen(const char* filename, int flags);
void* dlsym(void* handle, const char* symbol);
int dlclose(void* handle);
char* dlerror(void);

#ifdef __cplusplus
}
#endif
