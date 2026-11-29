// Optional exact-aspMain backend: runs the ROM microcode on Kyujo's RSP
// interpreter with a real 4 KiB IMEM/DMEM and a 12-bit PC.
//
// rsp_cpu.c is GPL-3.0 (thirdparty/kyujo_rsp). Enabling SCARS_KYUJO_RSP makes
// the resulting binary subject to GPL-3.0; it is off by default.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <librecomp/rsp.hpp>
#include <ultramodern/ultra64.h>

extern "C" {
void host_rsp_start(unsigned char* dmem, unsigned char* imem, unsigned int pc, unsigned int mem_addr,
                    unsigned int dram_addr, unsigned int status, unsigned int semaphore,
                    unsigned int dpc_status);
unsigned int host_rsp_run(void);
void host_rsp_resume(unsigned int status, unsigned int semaphore, unsigned int dpc_status);
unsigned int host_rsp_get(unsigned int which);
}

extern "C" unsigned char* g_dram = nullptr;

extern "C" void host_log(const char* message) { std::fprintf(stderr, "[rsp] %s\n", message); }
extern "C" void host_fatal(const char* message) {
    std::fprintf(stderr, "[rsp] fatal: %s\n", message);
    std::abort();
}

namespace {

// RDRAM and DMEM are stored by the runtime as native 32-bit words holding the
// guest's big-endian value; the interpreter sees big-endian bytes.
void copy_swapped(const unsigned char* source, unsigned char* destination, size_t size) {
    size &= ~static_cast<size_t>(3);
    for (size_t i = 0; i < size; i += 4) {
        destination[i + 0] = source[i + 3];
        destination[i + 1] = source[i + 2];
        destination[i + 2] = source[i + 1];
        destination[i + 3] = source[i + 0];
    }
}

} // namespace

RspExitReason rsp_interp_run(uint8_t* rdram, uint32_t ucode_addr) {
    (void) ucode_addr;
    if (rdram == nullptr || ::dmem == nullptr) {
        return RspExitReason::Broke;
    }

    const OSTask* task = reinterpret_cast<const OSTask*>(::dmem + 0xFC0);
    const uint32_t boot = static_cast<uint32_t>(task->t.ucode_boot) & 0x1FFFFFFFu;
    const uint32_t boot_size = task->t.ucode_boot_size;
    if (boot + boot_size > 0x800000u || boot_size > 0x1000u) {
        return RspExitReason::Broke;
    }

    static std::vector<unsigned char> shadow(0x800000);
    static std::vector<unsigned char> imem(0x1000);
    unsigned char dmem[0x1000];

    copy_swapped(rdram, shadow.data(), shadow.size());
    copy_swapped(::dmem, dmem, sizeof(dmem));
    std::memset(imem.data(), 0, imem.size());
    std::memcpy(imem.data(), shadow.data() + boot, boot_size);

    g_dram = shadow.data();
    // The boot ucode is at IMEM 0; it DMAs the main aspMain to IMEM 0x80 and
    // ucode_data to DMEM 0, then jumps to the main entry.
    host_rsp_start(dmem, imem.data(), 0x04001000, 0, 0, 0, 0, 0);
    for (int i = 0; i < 1000000; ++i) {
        host_rsp_run();
        if (host_rsp_get(6) != 0) {
            host_rsp_resume(0, 0, 0);
            continue;
        }
        break;
    }
    g_dram = nullptr;

    copy_swapped(shadow.data(), rdram, shadow.size());
    copy_swapped(dmem, ::dmem, sizeof(dmem));
    return RspExitReason::Broke;
}
