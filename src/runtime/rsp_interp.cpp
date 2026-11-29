// Optional exact-aspMain backend: runs the ROM microcode on Kyujo's RSP
// interpreter with a real 4 KiB IMEM/DMEM and a 12-bit PC.
//
// rsp_cpu.c is GPL-3.0 (thirdparty/kyujo_rsp). Enabling SCARS_KYUJO_RSP makes
// the resulting binary subject to GPL-3.0; it is off by default.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <librecomp/rsp.hpp>
#include <ultramodern/ultra64.h>

extern "C" {
void host_rsp_start(unsigned char* dmem, unsigned char* imem, unsigned int pc, unsigned int mem_addr,
                    unsigned int dram_addr, unsigned int status, unsigned int semaphore,
                    unsigned int dpc_status);
unsigned int host_rsp_run(void);
void host_rsp_resume(unsigned int status, unsigned int semaphore, unsigned int dpc_status);
unsigned int host_rsp_get(unsigned int which);
void host_rsp_dump_coverage(void);
}

extern "C" unsigned char* g_dram = nullptr;

extern "C" void host_log(const char* message) { std::fprintf(stderr, "[rsp] %s\n", message); }
extern "C" void host_fatal(const char* message) {
    std::fprintf(stderr, "[rsp] fatal: %s\n", message);
    std::abort();
}

namespace {

// DMEM is kept as native 32-bit words holding the guest's big-endian value;
// the interpreter sees big-endian bytes. RDRAM is accessed in place by the
// byte-swapped DMA (guest byte A -> host byte A ^ 3), so it is not copied.
void copy_swapped(const unsigned char* source, unsigned char* destination, size_t size) {
    size &= ~static_cast<size_t>(3);
    for (size_t i = 0; i < size; i += 4) {
        destination[i + 0] = source[i + 3];
        destination[i + 1] = source[i + 2];
        destination[i + 2] = source[i + 1];
        destination[i + 3] = source[i + 0];
    }
}

std::atomic<unsigned long long> g_tasks{0};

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

    const unsigned long long number = g_tasks.fetch_add(1) + 1;
    const auto start = std::chrono::steady_clock::now();

    unsigned char dmem_local[0x1000];
    unsigned char imem[0x1000];
    copy_swapped(::dmem, dmem_local, sizeof(dmem_local));
    std::memset(imem, 0, sizeof(imem));
    // Guest byte A is host byte A ^ 3 in the runtime's RDRAM.
    for (uint32_t i = 0; i < boot_size; i++) {
        imem[i] = rdram[(boot + i) ^ 3u];
    }

    g_dram = rdram;
    // The boot ucode is at IMEM 0; it DMAs the main aspMain to IMEM 0x80 and
    // ucode_data to DMEM 0, then jumps to the main entry.
    static const bool profile = [] {
        const char* value = std::getenv("SCARS_RSP_PROFILE");
        return value != nullptr && std::strcmp(value, "0") != 0;
    }();
    if (profile) {
        std::fprintf(stderr, "[rsp] task %llu start\n", number);
    }
    host_rsp_start(dmem_local, imem, 0x04001000, 0, 0, 0, 0, 0);
    unsigned long long steps = 0;
    int yields = 0;
    for (int i = 0; i < 1000000; ++i) {
        steps += host_rsp_run();
        if (host_rsp_get(6) != 0) {
            yields++;
            if (profile && (yields & 255) == 0) {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - start)
                                    .count();
                if (ms > 100) {
                    std::fprintf(stderr, "[rsp] task %llu stalled: %lld ms, %llu steps, pc 0x%03X, %d yields\n",
                                 number, (long long) ms, steps, host_rsp_get(4) & 0xFFF, yields);
                    break;
                }
            }
            host_rsp_resume(0, 0, 0);
            continue;
        }
        break;
    }
    g_dram = nullptr;

    copy_swapped(dmem_local, ::dmem, sizeof(dmem_local));

    if (profile) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count();
        std::fprintf(stderr, "[rsp] task %llu: %.2f ms, %llu steps\n", number, elapsed / 1000.0, steps);
        if (number == 1 || (number % 500) == 0) {
            host_rsp_dump_coverage();
        }
    }
    return RspExitReason::Broke;
}
