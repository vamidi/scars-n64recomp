// Platform shim for Kyujo's RSP interpreter as an optional, non-default
// backend. rsp_cpu.c is GPL-3.0 and lives in this directory; enabling
// SCARS_KYUJO_RSP means the resulting binary is covered by GPL-3.0.
#pragma once

#include <stddef.h>
#include <stdint.h>

extern unsigned char* g_dram;
// The host RDRAM stores guest big-endian bytes word-swapped: guest byte A is
// host byte A ^ 3. sp_dma_copy uses this to avoid a full shadow copy.
#define SP_DRAM_BYTE_SWAPPED 1

static inline int host_game_range_ok(unsigned int address, unsigned int length) {
    return ((address & 0x1FFFFFFFu) + length) <= 0x800000u;
}

#define SP_DRAM_PTR(a) (g_dram + ((a) & 0x1FFFFFFFu))

void host_log(const char* message);
void host_fatal(const char* message);
