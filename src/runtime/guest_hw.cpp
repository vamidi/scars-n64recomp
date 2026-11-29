#include "guest_hw.h"
#include "guest_pak.h"
#include "audio_out.h"
#include "scars_log.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

namespace scars {
namespace {

// Guest hardware register addresses (KSEG1).
constexpr int32_t kAiDramAddr = static_cast<int32_t>(0xA4500000);
constexpr int32_t kAiLen = static_cast<int32_t>(0xA4500004);
constexpr int32_t kAiControl = static_cast<int32_t>(0xA4500008);
constexpr int32_t kAiDacRate = static_cast<int32_t>(0xA4500010);
constexpr int32_t kAiStatus = static_cast<int32_t>(0xA450000C);

constexpr uint32_t kAiStatusDmaBusy = 0x40000000u;  // bit 30: a buffer is playing
constexpr uint32_t kAiStatusFifoFull = 0x80000000u; // bit 31: two buffers held
// The real AI interrupt is serviced while the tail of the buffer still plays;
// firing exactly at the end makes the game submit into an empty host queue and
// the device under-runs. 16 ms covers the guest's audio-task chain (wake-up,
// RSP task, buffer submission) with margin, and stays well under the game's
// ~40 ms AI buffer.
constexpr uint32_t kCompletionLeadMs = 16;

using clock = std::chrono::steady_clock;

struct State {
    uint8_t* rdram = nullptr;
    uint32_t sample_rate = 32000;
    // Bytes of each buffer still in flight, as cumulative end offsets from the
    // start of the current chain. The hardware holds up to two buffers and fires
    // one interrupt per buffer boundary, so completions must be counted per
    // buffer, not when the whole queue happens to drain.
    std::deque<uint32_t> buffer_ends;  // cumulative end offsets of queued buffers
    uint32_t queued_total = 0;         // end offset of the most recently queued buffer
    bool playing = false;
    unsigned long long ticks = 0;
};

State state;

// The AI model is read by the AI thread (tick), the VI thread (diagnostics and
// a backup tick), and the RSP task thread (a buffer is submitted). Without this
// lock a submission can interleave with a completion check and miscount.
std::mutex g_state_lock;

size_t rdram_offset(int32_t guest_address) {
    return static_cast<size_t>(static_cast<uint64_t>(static_cast<int64_t>(guest_address)) - 0xFFFFFFFF80000000ull);
}

void write_reg(int32_t guest_address, uint32_t value) {
    if (state.rdram == nullptr) {
        return;
    }
    *reinterpret_cast<uint32_t*>(state.rdram + rdram_offset(guest_address)) = value;
}

// Bytes consumed since the current buffer was queued.
// Bytes actually played, taken from the host queue rather than a wall clock. The
// wall-clock model started counting when the guest submitted the buffer, which is
// before the device begins playing it, so AI_LEN reached zero while audio was
// still queued and the guest submitted into a gap.
uint32_t played_bytes() {
    const uint32_t device_bytes = static_cast<uint32_t>(audio_out_frames_remaining() * 4ull);
    return state.queued_total > device_bytes ? state.queued_total - device_bytes : 0;
}

unsigned long long ai_completions = 0;

uint32_t audio_remaining_locked() {
    if (state.buffer_ends.empty()) {
        return 0;
    }
    const uint32_t played = played_bytes();
    return state.buffer_ends.front() > played ? state.buffer_ends.front() - played : 0;
}

void publish_locked() {
    uint32_t played = played_bytes();
    const uint32_t lead = state.sample_rate * 4u * kCompletionLeadMs / 1000u;
    // Fire the completion before the buffer ends. The game only submits its next
    // buffer after the interrupt, so without this overlap its own processing time
    // (a few ms) becomes an audible gap and the host queue slowly starves.
    while (!state.buffer_ends.empty() && played + lead >= state.buffer_ends.front()) {
        state.buffer_ends.pop_front();
        ai_completions++;
    }

    if (state.buffer_ends.empty()) {
        state.playing = false;
        // The completion lead means the guest may already have queued the next
        // buffer while this one's tail is still in the host queue. Only reset the
        // cumulative offset once the device has actually consumed it.
        if (played >= state.queued_total) {
            state.queued_total = 0;
        }
    }
    else {
        state.playing = true;
    }

    const uint32_t remaining = state.buffer_ends.empty() ? 0 : state.buffer_ends.front() - played_bytes();

    // The game reads AI_LEN to decide how much audio it may queue next.
    write_reg(kAiLen, remaining);
    // Reads of the write-only address/control registers mirror AI_LEN.
    write_reg(kAiDramAddr, 0);
    write_reg(kAiControl, 1);
    write_reg(kAiDacRate, 0);
    // Bit 30 while a buffer plays. Bit 31 (FIFO full) is never set: the runtime
    // hands buffers to the host immediately, so a second slot never waits.
    write_reg(kAiStatus, remaining != 0 ? kAiStatusDmaBusy : 0);
}

} // namespace

void guest_hw_attach(uint8_t* rdram) {
    std::lock_guard lock{g_state_lock};
    // Keep any sample rate the runtime already configured during preinit.
    state.rdram = rdram;
    state.buffer_ends.clear();
    state.queued_total = 0;
    state.playing = false;
    publish_locked();
    logf("guest AI registers initialised (rate %u Hz)", state.sample_rate);
}

void guest_hw_set_audio_rate(uint32_t hz) {
    if (hz == 0) {
        return;
    }
    std::lock_guard lock{g_state_lock};
    state.sample_rate = hz;
    logf("guest AI sample rate = %u Hz", hz);
}

void guest_hw_audio_queued(uint32_t bytes) {
    std::lock_guard lock{g_state_lock};
    if (state.rdram == nullptr || bytes == 0) {
        return;
    }


    static const bool trace_queue = [] {
        const char* value = std::getenv("SCARS_AUDIO_PACING");
        return value != nullptr && value[0] != '0';
    }();
    if (trace_queue) {
        static int n = 0;
        if (n++ < 60) {
            scars::logf("AI queue #%d: +%u bytes, buffers in flight=%zu, remaining=%u, rate=%u",
                        n, bytes, state.buffer_ends.size(), audio_remaining_locked(), state.sample_rate);
        }
    }
    state.queued_total += bytes;
    state.buffer_ends.push_back(state.queued_total);
    state.playing = true;
    publish_locked();
}

uint8_t* guest_hw_rdram() {
    return state.rdram;
}

unsigned long long guest_hw_ai_completions() {
    return ai_completions;
}

uint32_t guest_hw_audio_rate() {
    std::lock_guard lock{g_state_lock};
    return state.sample_rate;
}

uint32_t guest_hw_audio_remaining() {
    std::lock_guard lock{g_state_lock};
    return audio_remaining_locked();
}

// Diagnostic: the SI register block is plain memory in our mapping. If the game
// drives the PIF itself, these registers change; if they never do, pak detection
// uses some other path.
static void si_watch() {
    static const bool enabled = [] {
        const char* value = std::getenv("SCARS_SI_WATCH");
        return value != nullptr && value[0] != '0';
    }();
    if (!enabled || state.rdram == nullptr) {
        return;
    }
    static uint32_t last_dram = 0, last_pif = 0, last_status = 0;
    const auto read = [](uint32_t addr) {
        const size_t off = rdram_offset(static_cast<int32_t>(addr));
        return *reinterpret_cast<const uint32_t*>(state.rdram + off);
    };
    const uint32_t dram = read(0xA4800000);
    const uint32_t pif = read(0xA4800010);
    const uint32_t status = read(0xA4800018);
    if (dram != last_dram || pif != last_pif || status != last_status) {
        logf("SI regs: dram=0x%08X pif=0x%08X status=0x%08X", dram, pif, status);
        last_dram = dram; last_pif = pif; last_status = status;
    }
}

// Diagnostic: hold the game's "pak present" flag at 1 every frame. If the no-pak
// screen disappears, that flag is the gate and the probe result is being lost.
static void force_pak_flag() {
    static const bool enabled = [] {
        const char* value = std::getenv("SCARS_FORCE_PAK_FLAG");
        return value != nullptr && value[0] != '0';
    }();
    if (!enabled || state.rdram == nullptr || !guest_pak_enabled()) {
        return;
    }
    constexpr uint32_t kFlag = 0x80316188u;
    state.rdram[((kFlag & 0x1FFFFFFFu) ^ 3u)] = 0x01u;
}

void guest_hw_tick() {
    std::lock_guard lock{g_state_lock};
    if (state.rdram == nullptr) {
        return;
    }
    state.ticks++;
    si_watch();
    force_pak_flag();
    publish_locked();
}

} // namespace scars
