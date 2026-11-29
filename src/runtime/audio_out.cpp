// Host audio output.
//
// The runtime hands us the finished PCM frame (S16, interleaved stereo) at the
// AI DAC rate; this puts it on a real device. Without it the game is silent no
// matter what the audio engine produces - the samples would stay in RDRAM.
//
// This used SDL's queued-audio API. That API only reports the app-level queue:
// once SDL's callback has handed a chunk to WASAPI the bytes leave
// SDL_GetQueuedAudioSize() but are still going to be played. The AI model used
// that number as the playback position, so it over-estimated how much had been
// played, fired completions early, and the game compensated by growing a
// 150 ms cushion. A callback device gives us an explicit clock: the callback
// consumes exactly one chunk per device period, so frames_written -
// frames_consumed is the true amount still waiting to play.
//
// The device is opened at the game's own rate and reopened if the rate changes.
// An earlier version opened at 48 kHz and converted with SDL_AudioStream, whose
// default resampler is linear: that added high-frequency hiss on top of the
// engine's own output for no benefit, since SDL/the OS already negotiates the
// device rate.

#include "audio_out.h"

#include "scars_log.h"

#ifdef SCARS_RENDERER_SDL_RT64
#include <SDL.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>

namespace scars {
namespace {

#ifdef SCARS_RENDERER_SDL_RT64

constexpr size_t kBytesPerFrame = 2 * sizeof(int16_t);
constexpr uint32_t kMaxQueuedMs = 250;   // hard ceiling, drop a buffer if exceeded
constexpr uint32_t kPrimeMs = 40;        // cushion before playback starts
// The callback pulls this many frames at a time. It must stay below the AI
// completion lead (16 ms) so the guest's next buffer lands before the device
// needs it. 128 frames is 5.8 ms at 22050 Hz and 2.7 ms at 48000 Hz.
constexpr uint16_t kCallbackFrames = 128;

constexpr size_t kRingFrames = 8192;     // power of two, 371 ms at 22050 Hz
constexpr size_t kRingMask = kRingFrames - 1;

std::mutex g_lock;
SDL_AudioDeviceID g_device = 0;
SDL_AudioSpec g_have{};
uint32_t g_rate = 0;          // rate the device is open at (0 = closed)
uint32_t g_requested_rate = 22050; // game rate to open lazily on Switch
bool g_started = false;       // unpaused once the cushion is primed
bool g_open_failed = false;

// Single-producer (guest/RSP thread) / single-consumer (SDL audio thread) ring.
// Indices count frames since the device was opened and are monotonic; the mask
// maps them into the ring. The callback never takes g_lock.
alignas(64) int16_t g_ring[kRingFrames * 2] = {};
std::atomic<uint64_t> g_frames_written{0};
std::atomic<uint64_t> g_frames_consumed{0};
std::atomic<uint64_t> g_underrun_frames{0};
std::atomic<uint64_t> g_underrun_events{0};

void reset_ring() {
    g_frames_written.store(0, std::memory_order_relaxed);
    g_frames_consumed.store(0, std::memory_order_relaxed);
    g_underrun_frames.store(0, std::memory_order_relaxed);
    g_underrun_events.store(0, std::memory_order_relaxed);
    std::memset(g_ring, 0, sizeof(g_ring));
}

size_t ring_frames_available() {
    const uint64_t written = g_frames_written.load(std::memory_order_acquire);
    const uint64_t consumed = g_frames_consumed.load(std::memory_order_acquire);
    // consumed never passes written (the callback only advances by what it
    // actually took), but keep the subtraction well defined anyway.
    if (consumed >= written) {
        return 0;
    }
    const uint64_t used = written - consumed;
    return used < kRingFrames ? static_cast<size_t>(used) : kRingFrames;
}

void SDLCALL audio_callback(void*, Uint8* stream, int len) {
    const size_t frames = static_cast<size_t>(len) / kBytesPerFrame;
    const uint64_t consumed = g_frames_consumed.load(std::memory_order_relaxed);
    const uint64_t written = g_frames_written.load(std::memory_order_acquire);
    const uint64_t used = written > consumed ? written - consumed : 0;
    const size_t available = used < kRingFrames ? static_cast<size_t>(used) : kRingFrames;
    const size_t take = (std::min)(frames, available);

    if (take > 0) {
        const size_t start = static_cast<size_t>(consumed & kRingMask);
        const size_t first = (std::min)(take, kRingFrames - start);
        std::memcpy(stream, &g_ring[start * 2], first * kBytesPerFrame);
        if (take > first) {
            std::memcpy(stream + first * kBytesPerFrame, &g_ring[0], (take - first) * kBytesPerFrame);
        }
    }
    if (take < frames) {
        std::memset(stream + take * kBytesPerFrame, 0, (frames - take) * kBytesPerFrame);
        const uint64_t missing = frames - take;
        g_underrun_frames.fetch_add(missing, std::memory_order_relaxed);
        g_underrun_events.fetch_add(1, std::memory_order_relaxed);
    }
    // Advance only by the frames actually taken. This keeps the read index from
    // running ahead of the write index: after a starved callback, all submitted
    // audio has played, and new data must stay immediately readable instead of
    // waiting for the indices to wrap around the ring.
    g_frames_consumed.store(consumed + take, std::memory_order_release);
}

void close_locked() {
    if (g_device != 0) {
        SDL_CloseAudioDevice(g_device);
        g_device = 0;
    }
    g_rate = 0;
    g_started = false;
    reset_ring();
}

bool open_locked(uint32_t hz) {
    if (g_device != 0 && g_rate == hz) {
        return true;
    }
    close_locked();
    if (g_open_failed) {
        return false;
    }
    logf("audio: opening device at %u Hz", hz);

    SDL_AudioSpec want{};
    want.freq = static_cast<int>(hz);
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = kCallbackFrames;
    want.callback = &audio_callback;
    want.userdata = nullptr;

    g_device = SDL_OpenAudioDevice(nullptr, 0, &want, &g_have, 0);
    logf("audio: SDL_OpenAudioDevice(%u Hz) -> device %u", hz, static_cast<unsigned>(g_device));
    if (g_device == 0) {
        g_open_failed = true;
        logf("audio: SDL_OpenAudioDevice failed at %u Hz (%s) - running silent", hz, SDL_GetError());
        return false;
    }

    // Start paused; audio_out_queue unpauses once the cushion is primed, so the
    // first frames do not arrive into a running device and cause a gap.
    SDL_PauseAudioDevice(g_device, 1);
    g_rate = hz;
    reset_ring();

    // SCARS_AUDIO_RATE_TEST=1: measure the device's true playback rate by
    // feeding a known length of silence and waiting for the callback clock to
    // consume it. SDL can report a frequency it is not actually running at,
    // which sounds exactly like "the game is too fast".
    static const bool rate_test = [] {
        const char* value = std::getenv("SCARS_AUDIO_RATE_TEST");
        return value != nullptr && value[0] != '0';
    }();
    if (rate_test) {
        const uint32_t seconds = 5;
        const size_t frames = static_cast<size_t>(hz) * seconds;
        SDL_PauseAudioDevice(g_device, 0);
        const uint64_t start = g_frames_consumed.load(std::memory_order_acquire);
        const auto started_at = std::chrono::steady_clock::now();
        size_t fed = 0;
        while (fed < frames) {
            const size_t room = kRingFrames - ring_frames_available();
            const size_t chunk = (std::min)(frames - fed, room);
            if (chunk > 0) {
                // The ring is zeroed at reset, and the rate test only ever
                // feeds silence, so the bytes are already correct.
                g_frames_written.fetch_add(chunk, std::memory_order_release);
                fed += chunk;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        while (g_frames_consumed.load(std::memory_order_acquire) - start < frames) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_at).count();
        const uint64_t consumed = g_frames_consumed.load(std::memory_order_acquire) - start;
        logf("audio: RATE TEST - %u s of audio at %u Hz drained %llu frames in %.3f s => effective %.0f Hz",
             seconds, hz, (unsigned long long)consumed, took, consumed / took);
        SDL_PauseAudioDevice(g_device, 1);
        g_started = false;
        reset_ring();
    }
    logf("audio: output device %d Hz, %d ch, %d-frame callback (game %u Hz, driver %s)",
         g_have.freq, g_have.channels, g_have.samples, hz, SDL_GetCurrentAudioDriver());
    return true;
}

#endif // SCARS_RENDERER_SDL_RT64

} // namespace

void audio_out_set_rate(uint32_t hz) {
    if (hz == 0) {
        return;
    }
#ifdef SCARS_RENDERER_SDL_RT64
#ifdef __SWITCH__
    // The runtime sets a dummy 48000 Hz before the game reports its own rate.
    // Opening here and reopening/closing on the real rate stalls the console
    // audio driver under Eden, so record the rate and open on the first buffer.
    g_requested_rate = hz;
#else
    std::lock_guard lock{g_lock};
    open_locked(hz);
#endif
#else
    (void) hz;
#endif
}

size_t audio_out_queue(const int16_t* samples, size_t sample_count) {
    if (samples == nullptr || sample_count < 2) {
        return 0;
    }
    const size_t frames = sample_count / 2;
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    if (!open_locked(g_rate != 0 ? g_rate : g_requested_rate)) {
        // The game must keep running with no device; report the frames as
        // accepted so the AI model keeps advancing.
        return frames;
    }

    const size_t queued = ring_frames_available();
    const size_t max_queued_frames = static_cast<size_t>(kMaxQueuedMs) * g_have.freq / 1000;
    if (queued + frames > max_queued_frames || queued + frames > kRingFrames) {
        static uint64_t dropped = 0;
        dropped++;
        if ((dropped % 240) == 1) {
            logf("audio: queue cap hit (%llu drops)", (unsigned long long)dropped);
        }
        return 0;
    }

    const uint64_t written = g_frames_written.load(std::memory_order_relaxed);
    const size_t start = static_cast<size_t>(written & kRingMask);
    const size_t first = (std::min)(frames, kRingFrames - start);
    std::memcpy(&g_ring[start * 2], samples, first * kBytesPerFrame);
    if (frames > first) {
        std::memcpy(&g_ring[0], samples + first * 2, (frames - first) * kBytesPerFrame);
    }
    g_frames_written.store(written + frames, std::memory_order_release);

    // Throughput diagnostic: submitted frames per second should equal the
    // device's consumption rate (the game's AI rate) while the queue is steady.
    static uint64_t submitted_frames = 0;
    static uint64_t last_report_frames = 0;
    static auto last_report_time = std::chrono::steady_clock::now();
    submitted_frames += frames;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time).count();
    if (elapsed_ms >= 2000) {
        const double fps = (submitted_frames - last_report_frames) * 1000.0 / elapsed_ms;
        logf("audio: throughput %.0f frames/s (device %d Hz), queued %zu ms, underruns %llu (%llu frames)",
             fps, g_have.freq,
             ring_frames_available() * 1000 / g_have.freq,
             (unsigned long long)g_underrun_events.load(std::memory_order_relaxed),
             (unsigned long long)g_underrun_frames.load(std::memory_order_relaxed));
        last_report_frames = submitted_frames;
        last_report_time = now;
    }

    const size_t primed_frames = static_cast<size_t>(kPrimeMs) * g_have.freq / 1000;
    if (!g_started && ring_frames_available() >= primed_frames) {
        SDL_PauseAudioDevice(g_device, 0);
        g_started = true;
        logf("audio: playback started (%zu ms primed)", ring_frames_available() * 1000 / g_have.freq);
    }
    return frames;
#else
    (void) samples;
    return frames;
#endif
}

size_t audio_out_frames_remaining() {
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    if (g_device == 0 || g_have.freq == 0) {
        return 0;
    }
    // Device rate == game rate, so queued frames need no conversion.
    return ring_frames_available();
#else
    return 0;
#endif
}

} // namespace scars
