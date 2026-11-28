// Controller Pak storage.
//
// S.C.A.R.S saves to a Controller Pak in port 1 (proven by the boot-time probe
// "NO CONTROLLER PAK IN CONTROLLER 1"). The game ships libultra's PFS code
// itself: its translated `contpfs` internals call the low-level primitives that
// N64Recomp replaces (`__osContRamRead/Write`, `__osPfsSelectBank`,
// `__osCheckId`, `__osPfsRWInode`, ...), and its directory/file calls go through
// the public `osPfs*` API.
//
// This file supplies the *storage* those layers sit on: a 32 KiB pak image
// backed by a host file. It is deliberately below the checksum layer - the
// game's own code computes and verifies the PFS checksums (`__osSumcalc`,
// `__osIdCheckSum` are translated in the corpus), and the Joybus CRCs
// (`__osContAddressCrc`, `__osContDataCrc`) are never called by this ROM, so
// there is nothing to match there. Reads and writes are plain 32-byte block
// copies, which is exactly what the controller-pak hardware does at this layer.
//
// Image layout is whatever the game's own `osPfsInitPak` formats it into: the
// file starts zeroed and the game writes its header, inode tables and directory.

#include "guest_pak.h"
#include "scars_log.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#include <librecomp/game.hpp>
#include <librecomp/helpers.hpp>
#include <recomp.h>
#include <ultramodern/ultra64.h>
#include <ultramodern/ultramodern.hpp>

namespace scars {
namespace {

// PFS/libultra error codes (ultra64.h only defines a few of them).
constexpr s32 PFS_ERR_NOPACK = 1;

// A Controller Pak is 32 KiB of 256-byte pages addressed in 32-byte blocks.
constexpr size_t kPakSize = 0x8000;
constexpr uint32_t kBlockSize = 32;
constexpr uint32_t kPageSize = 256;

std::vector<uint8_t> g_image;
bool g_loaded = false;
bool g_dirty = false;
std::filesystem::path g_path;

std::filesystem::path image_path() {
    if (g_path.empty()) {
        std::filesystem::path directory = recomp::get_config_path();
        if (directory.empty()) {
            directory = ".";
        }
        g_path = directory / "SCARS.pak";
    }
    return g_path;
}

void ensure_loaded() {
    if (g_loaded) {
        return;
    }
    g_loaded = true;
    g_image.assign(kPakSize, 0);

    const std::filesystem::path path = image_path();
    std::FILE* file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr) {
        logf("controller pak: creating a blank image at %s (%u bytes)", path.string().c_str(),
             static_cast<unsigned>(kPakSize));
        return;
    }
    const size_t read = std::fread(g_image.data(), 1, kPakSize, file);
    std::fclose(file);
    logf("controller pak: loaded %zu bytes from %s", read, path.string().c_str());
}

void flush() {
    if (!g_dirty) {
        return;
    }
    g_dirty = false;
    const std::filesystem::path path = image_path();
    std::FILE* file = std::fopen(path.string().c_str(), "wb");
    if (file == nullptr) {
        logf("controller pak: cannot write %s", path.string().c_str());
        return;
    }
    std::fwrite(g_image.data(), 1, g_image.size(), file);
    std::fclose(file);
}

// Copy to/from the image at a pak byte address. Addresses are 32-byte aligned
// (the hardware mask); anything outside the pak reads as zero and is not stored.
void pak_read(uint32_t address, void* destination, size_t size) {
    ensure_loaded();
    uint8_t* out = static_cast<uint8_t*>(destination);
    for (size_t i = 0; i < size; i++) {
        const size_t offset = (address & ~(kBlockSize - 1)) + i;
        out[i] = offset < g_image.size() ? g_image[offset] : 0;
    }
}

void pak_write(uint32_t address, const void* source, size_t size) {
    ensure_loaded();
    const uint8_t* in = static_cast<const uint8_t*>(source);
    const size_t base = address & ~(kBlockSize - 1);
    for (size_t i = 0; i < size; i++) {
        const size_t offset = base + i;
        if (offset < g_image.size()) {
            g_image[offset] = in[i];
        }
    }
    g_dirty = true;
}

// Whether the pak is reported as inserted. Off by default: the storage layer and
// the single-channel probe work, but the game also calls the public osPfs* API
// (AllocateFile/FindFile/Checker/RepairId), which librecomp still stubs as
// "no pak". Reporting a pak now would turn a clean "continue without save" into
// a save error. Set SCARS_CONTROLLER_PAK=1 to exercise the layer.
bool pak_enabled() {
    // Present by default: the game's "unable to use the pak" dialog path
    // dereferences an uninitialised pointer in its own code and crashes, so a
    // pak-less run is not just inconvenient, it is unstable. Set
    // SCARS_CONTROLLER_PAK=0 to report no pak.
    static const bool enabled = [] {
        const char* value = std::getenv("SCARS_CONTROLLER_PAK");
        return value == nullptr || std::strcmp(value, "0") != 0;
    }();
    return enabled;
}

// libultra's __OSInode is one 256-byte page of 128 two-byte block entries.
constexpr uint32_t kInodePageSize = 256;
constexpr uint8_t kPfsWrite = 0;

} // namespace

void guest_pak_flush() {
    flush();
}

// s32 __osContRamRead(OSMesgQueue *mq, int channel, u16 address, u8 *buffer)
// The hardware transaction is synchronous here; the caller only inspects the
// return value, so no SI completion message is posted.
extern "C" void __osContRamRead_recomp(uint8_t* rdram, recomp_context* ctx) {
    static int reads = 0;
    if (reads++ < 10) {
        logf("__osContRamRead #%d addr=0x%X size=%u", reads, (uint32_t)ctx->r5, (uint32_t)ctx->r6);
    }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    (void) rdram;
    const uint32_t address = static_cast<uint32_t>(ctx->r6) & 0xFFFF;
    u8* buffer = _arg<3, u8*>(rdram, ctx);
    if (buffer == nullptr) {
        ctx->r2 = -1;
        return;
    }
    pak_read(address, buffer, 32);
    ctx->r2 = 0;
}

// s32 __osContRamWrite(OSMesgQueue *mq, int channel, u16 address, u8 *buffer,
//                      int force)
extern "C" void __osContRamWrite_recomp(uint8_t* rdram, recomp_context* ctx) {
    static int writes = 0;
    if (writes++ < 10) {
        logf("__osContRamWrite #%d addr=0x%X size=%u", writes, (uint32_t)ctx->r5, (uint32_t)ctx->r6);
    }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    (void) rdram;
    const uint32_t address = static_cast<uint32_t>(ctx->r6) & 0xFFFF;
    const u8* buffer = _arg<3, u8*>(rdram, ctx);
    if (buffer == nullptr) {
        ctx->r2 = -1;
        return;
    }
    pak_write(address, buffer, 32);
    // Saves are rare; keeping the host file current avoids losing one on a crash.
    flush();
    ctx->r2 = 0;
}

// The pak has a single bank; the call exists to switch between the two 16 KiB
// halves of a 32 KiB device and the game's own code drives it.
extern "C" void __osPfsSelectBank_recomp(uint8_t* rdram, recomp_context* ctx) {
    { static int n = 0; if (n++ < 8) { logf("pak low: SelectBank call %d", n); } }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    (void) rdram;
    ensure_loaded();
    ctx->r2 = 0;
}

// s32 __osCheckId(OSPfs *pfs): the game's contpfs code validates the header it
// reads through __osContRamRead; nothing extra to check here.
extern "C" void __osCheckId_recomp(uint8_t* rdram, recomp_context* ctx) {
    { static int n = 0; if (n++ < 8) { logf("pak low: CheckId call %d", n); } }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    (void) rdram;
    ensure_loaded();
    ctx->r2 = 0;
}

// s32 __osPfsRWInode(OSPfs *pfs, __OSInode *inode, u8 flag, u8 bank)
// One 256-byte inode page. Writing mirrors it into the mirror inode table, which
// is what libultra does so a half-written update can be recovered.
extern "C" void __osPfsRWInode_recomp(uint8_t* rdram, recomp_context* ctx) {
    { static int n = 0; if (n++ < 8) { logf("pak low: RWInode call %d", n); } }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    u8* inode = _arg<1, u8*>(rdram, ctx);
    const uint8_t flag = _arg<2, u8>(rdram, ctx);
    const uint8_t bank = _arg<3, u8>(rdram, ctx);

    if (pfs == nullptr || inode == nullptr) {
        ctx->r2 = -1;
        return;
    }

    const uint32_t table_page = static_cast<uint32_t>(pfs->inode_table) + (bank & 1u);
    const uint32_t mirror_page = static_cast<uint32_t>(pfs->minode_table) + (bank & 1u);

    if (flag == kPfsWrite) {
        pak_write(table_page * kPageSize, inode, kInodePageSize);
        if (pfs->minode_table != 0 && pfs->minode_table != pfs->inode_table) {
            pak_write(mirror_page * kPageSize, inode, kInodePageSize);
        }
        flush();
    } else {
        pak_read(table_page * kPageSize, inode, kInodePageSize);
    }
    ctx->r2 = 0;
}

// Builds the 56-byte SI request block that __osContRamRead/Write would send.
// Unused here: the storage layer answers directly, so nothing consumes it.
extern "C" void __osPackRequestData_recomp(uint8_t* rdram, recomp_context* ctx) {
    { static int n = 0; if (n++ < 8) { logf("pak low: PackRequestData call %d", n); } }
    if (!pak_enabled()) {
        ctx->r2 = PFS_ERR_NOPACK;
        return;
    }
    u8* data = _arg<0, u8*>(rdram, ctx);
    if (data != nullptr) {
        std::memset(data, 0, 56);
    }
}

// Raw SI DMA: the pak path never needs it now (the primitives above answer the
// request directly), but a caller that drives the channel protocol itself still
// has to see its completion message or it would block forever.
// s32 osPfsIsPlug(OSMesgQueue *mq, u8 *pattern)
// Bit n set = controller port n+1 answered with a pak. S.C.A.R.S asks this first
// and shows "NO CONTROLLER PAK IN CONTROLLER 1" when the pattern is zero.
extern "C" void osPfsIsPlug_recomp(uint8_t* rdram, recomp_context* ctx) {
    static int calls = 0;
    if (calls++ < 8) {
        logf("osPfsIsPlug called (call %d, pak enabled=%d)", calls, guest_pak_enabled() ? 1 : 0);
    }
    (void) rdram;
    // Address form: MEM_B below needs the guest address, not a host pointer.
    const uint32_t pattern = _arg<1, uint32_t>(rdram, ctx);
    const uint32_t mq_raw = _arg<0, uint32_t>(rdram, ctx);

    // Only touch guest memory that is actually inside the RDRAM window. A caller
    // passing a stale or non-RDRAM pointer used to take the process down here.
    constexpr uint32_t kRdramSize = 0x800000;
    const uint32_t pattern_offset = pattern & 0x1FFFFFFFu;
    if (pattern == 0 || pattern_offset >= kRdramSize) {
        logf("osPfsIsPlug: rejecting out-of-range pattern pointer 0x%08X (mq=0x%08X)", pattern, mq_raw);
        ctx->r2 = 0;
        return;
    }

    // Guest memory is word-swapped: a byte written through a raw pointer lands at
    // address^3, which is why the game kept reading "no pak" even though this
    // function reported one. MEM_B applies the swap.
    const bool present = pak_enabled();
    if (present) {
        ensure_loaded();
    }
    // Guest bytes live at (address & 0x1FFFFFFF) ^ 3 in the RDRAM buffer. Doing
    // this explicitly avoids MEM_B's requirement for a sign-extended 64-bit
    // guest address; passing a truncated 32-bit one sent the pointer wild.
    // Bit per controller, set when that port has a pak. Verified with an
    // all-ports experiment (0x0F): the game still reported "no pak", so it does
    // not consume this pattern - it must read the controller status through the
    // SI/PIF path instead (see N64_PROJECT_STATE.md).
    // libultra builds this pattern with a SET bit meaning "pak present". Tested
    // both conventions (0x01, 0x0F, and the inverse): the game's "NO CONTROLLER
    // PAK" message is unchanged, so it does not consume this value at all.
    rdram[((pattern & 0x1FFFFFFFu) ^ 3u)] = present ? 0x01u : 0x00u;
    logf("osPfsIsPlug: mq=0x%08X pattern=0x%08X -> %d", mq_raw, pattern, present ? 1 : 0);

    // libultra's osPfsIsPlug performs an SI transfer and posts its completion to
    // the queue it was handed (a0), not to the registered SI event queue. Posting
    // through the event path left the caller blocked on its own queue, which
    // froze the game at ~2 s whenever a pak was reported.
    PTR(OSMesgQueue) mq = _arg<0, PTR(OSMesgQueue)>(rdram, ctx);
    if (mq != NULLPTR) {
        // The SI manager posts a non-zero completion message; a zero here reads as
        // "the transfer failed" and the game then reports the pak as unusable.
        ultramodern::enqueue_external_message(mq, 1, false, false);
    }
    ctx->r2 = 0;
}

extern "C" void __osSiRawStartDma_recomp(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t direction = _arg<0, uint32_t>(rdram, ctx); // 0 = read, 1 = write
    const uint32_t address = _arg<1, uint32_t>(rdram, ctx);
    static int logged = 0;
    if (logged++ < 24) {
        const uint32_t offset = address & 0x1FFFFFFFu;
        const uint8_t status = offset < 0x800000 ? rdram[(offset ^ 3u)] : 0;
        const uint8_t cmd = offset + 2 < 0x800000 ? rdram[((offset + 2) ^ 3u)] : 0;
        logf("__osSiRawStartDma: %s pifram=0x%08X status=0x%02X cmd=0x%02X",
             direction ? "write" : "read", address, status, cmd);
    }
    ultramodern::send_si_message();
    ctx->r2 = 0;
}

uint8_t* guest_pak_data() {
    ensure_loaded();
    return g_image.data();
}

void guest_pak_commit() {
    ensure_loaded();
    g_dirty = true;
    flush();
}

bool guest_pak_enabled() {
    ensure_loaded();
    return pak_enabled();
}

} // namespace scars
