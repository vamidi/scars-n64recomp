// Runs a captured SCARS audio task through Kyujo's RSP interpreter.
//
// This is a development verifier, not part of the port: rsp_cpu.c is GPL-3.0
// and is compiled from the Kyujo checkout, never linked into scars.exe.
//
// Inputs (all written by SCARS_DUMP_AUDIO_TASK=<n> next to scars.exe):
//   audio_dmem.bin        4 KiB DMEM as the runtime's HLE saw it (host layout),
//                         including the OSTask at 0xFC0
//   audio_rdram_before.bin 8 MiB RDRAM before the HLE task ran (host layout);
//                         the boot ucode and the main aspMain both live here
//
// Outputs:
//   rsp_dmem.bin, rsp_rdram.bin (converted back to the runtime's host layout)
//
// Build (from the repo root, clang from Visual Studio). Use a patched copy of
// Kyujo's rsp_cpu.c; see README.md for the five instructions aspMain needs that
// Kyujo does not implement (LBV/LLV/SBV/SLV/VSUBC):
//   clang -O2 -I tools/rsp_verify -I "D:/Personal/C++/Kyujo/src/platform" \
//     tools/rsp_verify/main.c build/rsp_verify/rsp_cpu_patched.c \
//     -o build/windows-x64-release/bin/rsp_verify.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

unsigned char* g_dram = NULL;

void host_log(const char* message) { fprintf(stderr, "[rsp] %s\n", message); }
void host_fatal(const char* message) {
    fprintf(stderr, "[rsp] fatal: %s\n", message);
    exit(1);
}

void host_rsp_start(unsigned char* dmem, unsigned char* imem, unsigned int pc, unsigned int mem_addr,
                    unsigned int dram_addr, unsigned int status, unsigned int semaphore,
                    unsigned int dpc_status);
unsigned int host_rsp_run(void);
void host_rsp_resume(unsigned int status, unsigned int semaphore, unsigned int dpc_status);
unsigned int host_rsp_get(unsigned int which);

static unsigned char* read_file(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        exit(1);
    }
    fseek(file, 0, SEEK_END);
    const long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    unsigned char* data = (unsigned char*)malloc((size_t)length);
    if (data == NULL || fread(data, 1, (size_t)length, file) != (size_t)length) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(1);
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

static void write_file(const char* path, const unsigned char* data, size_t size) {
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
    fwrite(data, 1, size, file);
    fclose(file);
}

// The runtime stores N64 words as native 32-bit values; the RSP sees big-endian
// bytes, so each 4-byte group is reversed when entering the interpreter and
// again when leaving it.
static void swap_words(unsigned char* data, size_t size) {
    for (size_t i = 0; i + 3 < size; i += 4) {
        const unsigned char a = data[i + 0];
        data[i + 0] = data[i + 3];
        data[i + 3] = a;
        const unsigned char b = data[i + 1];
        data[i + 1] = data[i + 2];
        data[i + 2] = b;
    }
}

int main(int argc, char** argv) {
    (void) argc;
    (void) argv;

    size_t dmem_size = 0;
    size_t dram_size = 0;
    unsigned char* dmem = read_file("audio_dmem.bin", &dmem_size);
    unsigned char* dram = read_file("audio_rdram_before.bin", &dram_size);
    if (dmem_size != 0x1000 || dram_size != 0x800000) {
        fprintf(stderr, "unexpected dump sizes: dmem=%zu dram=%zu\n", dmem_size, dram_size);
        return 1;
    }

    // libultra loads a tiny boot ucode into IMEM; it then DMAs the main aspMain
    // text (OSTask::ucode) into IMEM and jumps to it. The task is at DMEM 0xFC0
    // in the runtime's host layout, so read ucode_boot before swapping bytes.
    unsigned int boot = 0;
    unsigned int boot_size = 0;
    memcpy(&boot, dmem + 0xFC8, sizeof(boot));
    memcpy(&boot_size, dmem + 0xFCC, sizeof(boot_size));
    boot &= 0x1FFFFFFFu;
    if (boot + 0x1000 > 0x800000u) {
        fprintf(stderr, "bad boot ucode address 0x%08X (size 0x%X)\n", boot, boot_size);
        return 1;
    }
    printf("boot ucode at 0x%08X size 0x%X\n", boot, boot_size);

    unsigned char* imem = (unsigned char*)calloc(0x1000, 1);
    memcpy(imem, dram + boot, boot_size < 0x1000 ? boot_size : 0x1000);

    swap_words(dmem, dmem_size);
    /* RDRAM stays in the runtime's host (word-swapped) layout: sp_dma_copy is
     * built for that layout (guest byte A is host byte A^3). Only the IMEM
     * image handed to the interpreter is converted to guest byte order. */
    swap_words(imem, 0x1000);
    g_dram = dram;

    host_rsp_start(dmem, imem, 0x04001000, 0, 0, 0, 0, 0);

    unsigned long long total = 0;
    for (int i = 0; i < 1000000; i++) {
        const unsigned int steps = host_rsp_run();
        total += steps;
        if (host_rsp_get(6) != 0) {
            host_rsp_resume(0, 0, 0);
            continue;
        }
        printf("rsp stopped: steps=%llu pc=0x%03X status=0x%08X\n", total, host_rsp_get(4),
               host_rsp_get(2));
        break;
    }

    // Hand the memories back in the runtime's host (word-swapped) layout.
    swap_words(dmem, dmem_size);
    swap_words(imem, 0x1000);
    write_file("rsp_dmem.bin", dmem, dmem_size);
    write_file("rsp_rdram.bin", dram, dram_size);
    return 0;
}
