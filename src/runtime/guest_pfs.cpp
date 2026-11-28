// Controller Pak file system.
//
// The game only ever talks to the public libultra PFS API (osPfsInitPak,
// osPfsAllocateFile, osPfsFindFile, osPfsReadWriteFile, ...). Real hardware
// stores notes in a banked layout with inodes and per-32-byte checksums, but
// nothing outside this file ever inspects that layout, so the image is laid out
// in a simpler private format that is still a 32 KiB .pak on disk:
//
//   0x1000  header   magic "SCPF", version, file count
//   0x1010  entries  16 x 36 bytes (company, game, name, ext, size, start, used)
//   0x1400  data     256-byte blocks, first-fit contiguous allocation
//
// Keeping our own data above 0x1000 leaves the low 4 KiB looking like the real
// layout (ID sector, inode tables), which is what the low-level
// __osContRamRead/Write paths in guest_pak.cpp expect to see.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "guest_pak.h"
#include "scars_log.h"

#include <librecomp/helpers.hpp>
#include "recomp.h"
#include "ultramodern/ultra64.h"
#include "ultramodern/ultramodern.hpp"

namespace {

constexpr uint32_t kPakSize = 0x8000;
constexpr uint32_t kHeaderOffset = 0x1000;
constexpr uint32_t kEntryOffset = 0x1010;
constexpr uint32_t kEntrySize = 40;
constexpr uint32_t kMaxFiles = 16;
constexpr uint32_t kDataOffset = 0x1400;
constexpr uint32_t kBlockSize = 256;

// libultra PFS error codes.
constexpr int32_t PFS_ERR_NOPACK = 1;
constexpr int32_t PFS_ERR_INVALID = 5;
constexpr int32_t PFS_ERR_BAD_DATA = 6;
constexpr int32_t PFS_ERR_NO_FREE_FILES = 10;
constexpr int32_t PFS_ERR_NO_SPACE = 11;

// osPfsReadWriteFile flags.
constexpr uint8_t PFS_READ = 0;
constexpr uint8_t PFS_WRITE = 1;

constexpr uint8_t kMagic[4] = {'S', 'C', 'P', 'F'};
constexpr uint16_t kVersion = 1;

struct Entry {
    uint16_t company;
    uint16_t pad0;
    uint32_t game;
    uint8_t name[16];
    uint8_t ext[4];
    uint32_t size;   // bytes
    uint32_t start;  // byte offset into the image
    uint16_t used;
    uint16_t pad1;
};

// OSPfsState as libultra defines it.
struct PfsState {
    int32_t file_size;
    uint32_t game_code;
    uint16_t company_code;
    char ext_name[4];
    char game_name[16];
};

static_assert(sizeof(Entry) == kEntrySize, "entry layout");

bool available() {
    return scars::guest_pak_enabled();
}

uint8_t* image() {
    return scars::guest_pak_data();
}

Entry* entries() {
    return reinterpret_cast<Entry*>(image() + kEntryOffset);
}

uint16_t read_u16(const uint8_t* p) {
    uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

void write_u16(uint8_t* p, uint16_t v) {
    std::memcpy(p, &v, sizeof(v));
}

// Creates the private header if the image has never been formatted.
void ensure_format() {
    uint8_t* data = image();
    if (std::memcmp(data + kHeaderOffset, kMagic, 4) == 0 && read_u16(data + kHeaderOffset + 4) == kVersion) {
        return;
    }
    std::memset(data + kHeaderOffset, 0, kPakSize - kHeaderOffset);
    std::memcpy(data + kHeaderOffset, kMagic, 4);
    write_u16(data + kHeaderOffset + 4, kVersion);
    write_u16(data + kHeaderOffset + 6, 0);
    scars::guest_pak_commit();
    scars::logf("controller pak: formatted a new file system");
}

uint16_t file_count() {
    return read_u16(image() + kHeaderOffset + 6);
}

void set_file_count(uint16_t count) {
    write_u16(image() + kHeaderOffset + 6, count);
}

bool name_matches(const Entry& entry, uint16_t company, uint32_t game, const uint8_t* name, const uint8_t* ext) {
    if (!entry.used) {
        return false;
    }
    if (company != 0xFFFF && entry.company != company) {
        return false;
    }
    if (game != 0xFFFFFFFFu && entry.game != game) {
        return false;
    }
    if (name != nullptr && std::memcmp(entry.name, name, 16) != 0) {
        return false;
    }
    if (ext != nullptr && std::memcmp(entry.ext, ext, 4) != 0) {
        return false;
    }
    return true;
}

int32_t find_entry(uint16_t company, uint32_t game, const uint8_t* name, const uint8_t* ext) {
    Entry* table = entries();
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        if (name_matches(table[i], company, game, name, ext)) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

// First-fit contiguous allocation in the data area.
bool allocate_blocks(uint32_t bytes, uint32_t* start_out) {
    const uint32_t blocks = (bytes + kBlockSize - 1) / kBlockSize;
    const uint32_t total_blocks = (kPakSize - kDataOffset) / kBlockSize;

    std::vector<std::pair<uint32_t, uint32_t>> used; // first block, block count
    Entry* table = entries();
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        if (table[i].used) {
            used.emplace_back((table[i].start - kDataOffset) / kBlockSize,
                              (table[i].size + kBlockSize - 1) / kBlockSize);
        }
    }
    std::sort(used.begin(), used.end());

    uint32_t cursor = 0;
    for (const auto& range : used) {
        if (range.first > cursor && range.first - cursor >= blocks) {
            *start_out = kDataOffset + cursor * kBlockSize;
            return true;
        }
        cursor = std::max(cursor, range.first + range.second);
    }
    if (total_blocks > cursor && total_blocks - cursor >= blocks) {
        *start_out = kDataOffset + cursor * kBlockSize;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Real PFS layout mirror.
//
// The game's own translated osPfsReadWriteFile (not the public API, which
// N64Recomp replaced) walks libultra's on-disk structures: a 32-byte __OSDir at
// block pfs->dir_table + file_no, whose start_page leads into the inode page at
// pfs->inode_table. Our private header at 0x1000 is invisible to that code, so
// every allocation also has to be written into the real layout or the game
// reads an empty directory entry and refuses to save.
//
// The image stores bytes exactly as RDRAM does (each 4-byte group word-swapped),
// so a "view" array below is the byte sequence the guest sees.
// ---------------------------------------------------------------------------

constexpr uint32_t kHardwareBlock = 32;
constexpr uint16_t kPfsEof = 1;
constexpr uint8_t kDirStatusOccupied = 2;

void read_pak_view(uint32_t offset, uint8_t* view, uint32_t size) {
    for (uint32_t i = 0; i < size; i++) {
        view[i] = image()[(offset + i) ^ 3u];
    }
}

void write_pak_view(uint32_t offset, const uint8_t* view, uint32_t size) {
    for (uint32_t i = 0; i < size; i++) {
        image()[(offset + i) ^ 3u] = view[i];
    }
}

void put_be16(uint8_t* view, uint32_t offset, uint16_t value) {
    view[offset] = static_cast<uint8_t>(value >> 8);
    view[offset + 1] = static_cast<uint8_t>(value);
}

void put_be32(uint8_t* view, uint32_t offset, uint32_t value) {
    view[offset] = static_cast<uint8_t>(value >> 24);
    view[offset + 1] = static_cast<uint8_t>(value >> 16);
    view[offset + 2] = static_cast<uint8_t>(value >> 8);
    view[offset + 3] = static_cast<uint8_t>(value);
}

// __OSDir: game_code@0, company_code@4, start_page@6, status@8,
//          data_sum@A, ext@C, game_name@10.
void mirror_dir_entry(OSPfs* pfs, int32_t slot, const Entry& entry) {
    if (pfs->dir_table <= 0 || slot < 0 || slot >= static_cast<int32_t>(kMaxFiles)) {
        return;
    }
    const uint32_t offset = static_cast<uint32_t>(pfs->dir_table + slot) * kHardwareBlock;
    if (offset + 32 > kPakSize) {
        return;
    }
    uint8_t view[32] = {};
    if (entry.used) {
        put_be32(view, 0x0, entry.game);
        put_be16(view, 0x4, entry.company);
        put_be16(view, 0x6, static_cast<uint16_t>(entry.start / kBlockSize)); // bank 0, page
        view[0x8] = kDirStatusOccupied;
        // entry.name/ext hold the bytes as the game handed them over (host
        // order); convert to the guest view the game will read back.
        for (uint32_t i = 0; i < 4; i++) {
            view[0xC + i] = entry.ext[i ^ 3u];
        }
        for (uint32_t i = 0; i < 16; i++) {
            view[0x10 + i] = entry.name[i ^ 3u];
        }
    } else {
        put_be16(view, 0x6, kPfsEof);
    }
    write_pak_view(offset, view, 32);
}

// One __OSInode page: for each data page the file owns, point at the next page
// in the chain, ending in PFS_EOF. Pages are 256 bytes (8 hardware blocks).
void mirror_inode_chain(OSPfs* pfs, uint32_t start, uint32_t bytes, bool used) {
    if (pfs->inode_table <= 0) {
        return;
    }
    const uint32_t start_page = start / kBlockSize;
    const uint32_t pages = (bytes + kBlockSize - 1) / kBlockSize;
    if (start_page >= 128) {
        return;
    }
    const uint32_t offset = static_cast<uint32_t>(pfs->inode_table) * kHardwareBlock;
    if (offset + 256 > kPakSize) {
        return;
    }
    uint8_t view[256];
    read_pak_view(offset, view, sizeof(view));
    for (uint32_t i = 0; i < pages; i++) {
        const uint32_t page = start_page + i;
        if (page >= 128) {
            break;
        }
        uint16_t next = 0; // free
        if (used) {
            next = (i + 1 < pages && start_page + i + 1 < 128) ? static_cast<uint16_t>(start_page + i + 1) : kPfsEof;
        }
        view[page * 2] = static_cast<uint8_t>(next >> 8);
        view[page * 2 + 1] = static_cast<uint8_t>(next);
    }
    write_pak_view(offset, view, sizeof(view));
    if (pfs->minode_table > 0 && pfs->minode_table != pfs->inode_table) {
        const uint32_t mirror = static_cast<uint32_t>(pfs->minode_table) * kHardwareBlock;
        if (mirror + 256 <= kPakSize) {
            write_pak_view(mirror, view, sizeof(view));
        }
    }
}

// Logs the outcome of each public call once, so a failing save can be traced
// from the game's behaviour to the exact function that returned an error.
static void note_result(const char* name, int32_t result) {
    scars::logf("pfs %s -> %d", name, result);
}

} // namespace

extern "C" int32_t osPfsInitPak_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"InitPak", &ctx->r2};
    (void) rdram;
    OSPfs* pfs = _arg<1, OSPfs*>(rdram, ctx);
    const int channel = _arg<2, int>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }

    ensure_format();

    std::memset(pfs->id, 0x5A, sizeof(pfs->id));
    std::memset(pfs->label, 0, sizeof(pfs->label));
    pfs->status = 0;
    pfs->channel = channel;
    pfs->version = 2;
    pfs->dir_size = 0x800;
    pfs->inode_table = 0x600;
    pfs->minode_table = 0x800;
    pfs->dir_table = 0xA00;
    pfs->inode_start_page = 2;
    pfs->activebank = 0;
    pfs->banks = 1;

    scars::logf("controller pak: initialised (channel %d, %u files)", channel, file_count());
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsFreeBlocks_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"FreeBlocks", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    int32_t* bytes_not_used = _arg<1, int32_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    uint32_t used = 0;
    Entry* table = entries();
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        if (table[i].used) {
            used += (table[i].size + kBlockSize - 1) / kBlockSize;
        }
    }
    const uint32_t total = (kPakSize - kDataOffset) / kBlockSize;
    if (bytes_not_used != nullptr) {
        *bytes_not_used = static_cast<int32_t>((total - used) * kBlockSize);
    }
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsNumFiles_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"NumFiles", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    int32_t* max_files = _arg<1, int32_t*>(rdram, ctx);
    int32_t* files_used = _arg<2, int32_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        if (max_files != nullptr) *max_files = 0;
        if (files_used != nullptr) *files_used = 0;
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    if (max_files != nullptr) *max_files = static_cast<int32_t>(kMaxFiles);
    if (files_used != nullptr) *files_used = static_cast<int32_t>(file_count());
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsAllocateFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"AllocateFile", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    const uint16_t company = static_cast<uint16_t>(_arg<1, uint32_t>(rdram, ctx));
    const uint32_t game = _arg<2, uint32_t>(rdram, ctx);
    const uint8_t* name = _arg<3, const uint8_t*>(rdram, ctx);
    const uint8_t* ext = _arg<4, const uint8_t*>(rdram, ctx);
    const int32_t length = _arg<5, int32_t>(rdram, ctx);
    int32_t* file_no = _arg<6, int32_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    if (length <= 0 || name == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }

    // A file with the same identity already exists.
    if (find_entry(company, game, name, ext) >= 0) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }

    int32_t slot = -1;
    Entry* table = entries();
    for (uint32_t i = 0; i < kMaxFiles; i++) {
        if (!table[i].used) {
            slot = static_cast<int32_t>(i);
            break;
        }
    }
    if (slot < 0) {
        _return<int32_t>(ctx, PFS_ERR_NO_FREE_FILES);
        return PFS_ERR_NO_FREE_FILES;
    }

    const uint32_t bytes = static_cast<uint32_t>((length + kBlockSize - 1) / kBlockSize) * kBlockSize;
    uint32_t start = 0;
    if (!allocate_blocks(bytes, &start)) {
        _return<int32_t>(ctx, PFS_ERR_NO_SPACE);
        return PFS_ERR_NO_SPACE;
    }

    Entry& entry = table[slot];
    std::memset(&entry, 0, sizeof(entry));
    entry.company = company;
    entry.game = game;
    std::memcpy(entry.name, name, 16);
    if (ext != nullptr) {
        std::memcpy(entry.ext, ext, 4);
    }
    entry.size = bytes;
    entry.start = start;
    entry.used = 1;

    std::memset(image() + start, 0, bytes);
    set_file_count(static_cast<uint16_t>(file_count() + 1));
    mirror_dir_entry(pfs, slot, entry);
    mirror_inode_chain(pfs, start, bytes, true);
    scars::guest_pak_commit();

    if (file_no != nullptr) {
        *file_no = slot;
    }
    scars::logf("controller pak: allocated file %d (%u bytes at 0x%04X)", slot, bytes, start);
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsDeleteFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"DeleteFile", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    const uint16_t company = static_cast<uint16_t>(_arg<1, uint32_t>(rdram, ctx));
    const uint32_t game = _arg<2, uint32_t>(rdram, ctx);
    const uint8_t* name = _arg<3, const uint8_t*>(rdram, ctx);
    const uint8_t* ext = _arg<4, const uint8_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    const int32_t slot = find_entry(company, game, name, ext);
    if (slot < 0) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }

    Entry& entry = entries()[slot];
    mirror_inode_chain(pfs, entry.start, entry.size, false);
    entry.used = 0;
    mirror_dir_entry(pfs, slot, entry);
    set_file_count(file_count() - 1);
    scars::guest_pak_commit();
    scars::logf("controller pak: deleted file %d", slot);
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsFindFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"FindFile", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    const uint16_t company = static_cast<uint16_t>(_arg<1, uint32_t>(rdram, ctx));
    const uint32_t game = _arg<2, uint32_t>(rdram, ctx);
    const uint8_t* name = _arg<3, const uint8_t*>(rdram, ctx);
    const uint8_t* ext = _arg<4, const uint8_t*>(rdram, ctx);
    int32_t* file_no = _arg<5, int32_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    const int32_t slot = find_entry(company, game, name, ext);
    if (slot < 0) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }
    if (file_no != nullptr) {
        *file_no = slot;
    }
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsReadWriteFile_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"ReadWriteFile", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    const int32_t file_no = _arg<1, int32_t>(rdram, ctx);
    const uint8_t flag = static_cast<uint8_t>(_arg<2, uint32_t>(rdram, ctx));
    const int32_t offset = _arg<3, int32_t>(rdram, ctx);
    const int32_t size = _arg<4, int32_t>(rdram, ctx);
    uint8_t* buffer = _arg<5, uint8_t*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    if (file_no < 0 || file_no >= static_cast<int32_t>(kMaxFiles) || buffer == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }
    Entry& entry = entries()[file_no];
    if (!entry.used) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }
    if (offset < 0 || size < 0 || static_cast<uint32_t>(offset) + static_cast<uint32_t>(size) > entry.size) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }

    uint8_t* target = image() + entry.start + static_cast<uint32_t>(offset);
    if (flag == PFS_WRITE) {
        std::memcpy(target, buffer, static_cast<size_t>(size));
        scars::guest_pak_commit();
    }
    else {
        std::memcpy(buffer, target, static_cast<size_t>(size));
    }
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsFileState_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"FileState", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    const int32_t file_no = _arg<1, int32_t>(rdram, ctx);
    PfsState* state = _arg<2, PfsState*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    if (file_no < 0 || file_no >= static_cast<int32_t>(kMaxFiles) || state == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }
    const Entry& entry = entries()[file_no];
    if (!entry.used) {
        _return<int32_t>(ctx, PFS_ERR_INVALID);
        return PFS_ERR_INVALID;
    }

    std::memset(state, 0, sizeof(*state));
    state->file_size = static_cast<int32_t>(entry.size);
    state->game_code = entry.game;
    state->company_code = entry.company;
    std::memcpy(state->ext_name, entry.ext, 4);
    std::memcpy(state->game_name, entry.name, 16);
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsChecker_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"Checker", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);

    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    ensure_format();

    // libultra this ROM links: osPfsChecker(OSPfs*) -- there is no second
    // argument. Reading a1 here treated the caller's stale register as an
    // `int *corrupted_files` and could write through a wild pointer.
    _return<int32_t>(ctx, 0);
    return 0;
}

extern "C" int32_t osPfsRepairId_recomp(uint8_t* rdram, recomp_context* ctx) {
    struct ResultNote { const char* n; gpr* r; ~ResultNote() { note_result(n, static_cast<int32_t>(*r)); } } note{"RepairId", &ctx->r2};
    OSPfs* pfs = _arg<0, OSPfs*>(rdram, ctx);
    if (!available() || pfs == nullptr) {
        _return<int32_t>(ctx, PFS_ERR_NOPACK);
        return PFS_ERR_NOPACK;
    }
    _return<int32_t>(ctx, 0);
    return 0;
}
