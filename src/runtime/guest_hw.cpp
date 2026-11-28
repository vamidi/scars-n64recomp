#include "guest_hw.h"
#include "audio_out.h"
#include "scars_log.h"

#include <algorithm>
#include <chrono>
#include <deque>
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

using clock = std::chrono::steady_clock;

struct State {
    uint8_t* rdram = nullptr;
    uint32_t sample_rate = 32000;
    // Bytes of each buffer still in flight, as cumulative end offsets from the
    // start of the current chain. The hardware holds up to two buffers and fires
    // one interrupt per buffer boundary, so completions must be counted per
    // buffer, not when the whole queue happens to drain.
    std::deque<uint32_t> buffer_ends;
    uint32_t chain_bytes = 0;      // end offset of the last buffer queued
    clock::time_point chain_start{};
    bool playing = false;
    bool have_chain = false;
    unsigned long long ticks = 0;
};

State state;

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
uint32_t played_bytes() {
    if (!state.have_chain) {
        return 0;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - state.chain_start).count();
    const unsigned long long frames = static_cast<unsigned long long>(elapsed) * state.sample_rate / 1000000000ull;
    const unsigned long long bytes = frames * 4ull;
    return bytes >= state.chain_bytes ? state.chain_bytes : static_cast<uint32_t>(bytes);
}

unsigned long long ai_completions = 0;

void publish() {
    uint32_t played = played_bytes();
    // Fire the completion slightly before the buffer ends. The game only submits
    // its next buffer after the interrupt, so without this overlap its own
    // processing time (a few ms) becomes an audible gap and the host queue slowly
    // starves: measured 20 completions/s against the 22.05 the device needs, with
    // underruns climbing. Real hardware hides the same gap because the interrupt
    // is serviced while the tail of the buffer is still playing.
    const uint32_t end_of_front = state.buffer_ends.empty() ? 0 : state.buffer_ends.front();
    const uint32_t margin = 0;  // early completion had no effect on the submission rate
    while (!state.buffer_ends.empty() && played + margin >= state.buffer_ends.front()) {
        state.buffer_ends.pop_front();
        ai_completions++;
    }

    if (state.buffer_ends.empty()) {
        state.playing = false;
        state.have_chain = false;
        state.chain_bytes = 0;
    }
    else {
        // AI_LEN reports the bytes left in the buffer that is playing now.
        played = played_bytes();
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
    // Keep any sample rate the runtime already configured during preinit.
    state.rdram = rdram;
    state.buffer_ends.clear();
    state.chain_bytes = 0;
    state.have_chain = false;
    state.playing = false;
    publish();
    logf("guest AI registers initialised (rate %u Hz)", state.sample_rate);
}

void guest_hw_set_audio_rate(uint32_t hz) {
    if (hz == 0) {
        return;
    }
    state.sample_rate = hz;
    logf("guest AI sample rate = %u Hz", hz);
}

void guest_hw_audio_queued(uint32_t bytes) {
    if (state.rdram == nullptr || bytes == 0) {
        return;
    }


    if (!state.have_chain || state.buffer_ends.empty()) {
        // Nothing in flight: the chain (and the clock) starts with this buffer.
        state.buffer_ends.clear();
        state.chain_bytes = 0;
        state.chain_start = clock::now();
        state.have_chain = true;
    }
    static const bool trace_queue = [] {
        const char* value = std::getenv("SCARS_AUDIO_PACING");
        return value != nullptr && value[0] != '0';
    }();
    if (trace_queue) {
        static int n = 0;
        if (n++ < 60) {
            scars::logf("AI queue #%d: +%u bytes, buffers in flight=%zu, remaining=%u, rate=%u",
                        n, bytes, state.buffer_ends.size(), guest_hw_audio_remaining(), state.sample_rate);
        }
    }
    state.chain_bytes += bytes;
    state.buffer_ends.push_back(state.chain_bytes);
    state.playing = true;
    publish();
}

uint8_t* guest_hw_rdram() {
    return state.rdram;
}

unsigned long long guest_hw_ai_completions() {
    return ai_completions;
}

uint32_t guest_hw_audio_rate() {
    return state.sample_rate;
}

uint32_t guest_hw_audio_remaining() {
    if (state.buffer_ends.empty()) {
        return 0;
    }
    const uint32_t played = played_bytes();
    return state.buffer_ends.front() > played ? state.buffer_ends.front() - played : 0;
}

void guest_hw_tick() {
    if (state.rdram == nullptr) {
        return;
    }
    state.ticks++;
    publish();
}

} // namespace scars
