// Platform shim for running Kyujo's RSP interpreter (GPL-3.0, external dev
// tool) against a captured SCARS audio task. This file is not linked into
// scars.exe.
#pragma once

#include <stddef.h>
#include <stdint.h>

extern unsigned char* g_dram;

static inline int host_game_range_ok(unsigned int address, unsigned int length) {
    return ((address & 0x1FFFFFFFu) + length) <= 0x800000u;
}

#define SP_DRAM_PTR(a) (g_dram + ((a) & 0x1FFFFFFFu))

void host_log(const char* message);
void host_fatal(const char* message);
