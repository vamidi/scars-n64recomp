// Host audio output.
//
// The runtime hands us the finished PCM frame (S16, interleaved stereo) at the
// AI DAC rate; this puts it on a real device. Without it the game is silent no
// matter what the audio engine produces - the samples would stay in RDRAM.
//
// The device is opened at the game's own rate and reopened if the rate changes,
// the way the finished DKR port does it. An earlier version opened at 48 kHz and
// converted with SDL_AudioStream, whose default resampler is linear: that added
// high-frequency hiss on top of the engine's own output for no benefit, since
// SDL/the OS already negotiates the device rate.

#include "audio_out.h"

#include "scars_log.h"

#ifdef SCARS_RENDERER_SDL_RT64
#include <SDL.h>
#endif

#include <algorithm>
#include <chrono>
#include <thread>
#include <mutex>
#include <vector>

namespace scars {
namespace {

#ifdef SCARS_RENDERER_SDL_RT64

constexpr size_t kBytesPerFrame = 2 * sizeof(int16_t);
constexpr uint32_t kMaxQueuedMs = 250;   // hard ceiling, drops if exceeded
constexpr uint32_t kPrimeMs = 40;        // less than one 45 ms buffer: the guest now waits for the device to play before submitting, so a 120 ms prime would deadlock

std::mutex g_lock;
SDL_AudioDeviceID g_device = 0;
SDL_AudioSpec g_have{};
uint32_t g_rate = 0;          // rate the device is open at (0 = closed)
bool g_started = false;       // unpaused once the cushion is primed
bool g_open_failed = false;

void close_locked() {
    if (g_device != 0) {
        SDL_ClearQueuedAudio(g_device);
        SDL_CloseAudioDevice(g_device);
        g_device = 0;
    }
    g_rate = 0;
    g_started = false;
}

bool open_locked(uint32_t hz) {
    if (g_device != 0 && g_rate == hz) {
        return true;
    }
    close_locked();
    if (g_open_failed) {
        return false;
    }

    SDL_AudioSpec want{};
    want.freq = static_cast<int>(hz);
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = nullptr; // queued audio

    g_device = SDL_OpenAudioDevice(nullptr, 0, &want, &g_have, 0);
    if (g_device == 0) {
        g_open_failed = true;
        logf("audio: SDL_OpenAudioDevice failed at %u Hz (%s) - running silent", hz, SDL_GetError());
        return false;
    }

    // Start paused; audio_out_queue unpauses once the cushion is primed, so the
    // first frames do not arrive into a running device and cause a gap.
    SDL_PauseAudioDevice(g_device, 1);
    g_rate = hz;

    // SCARS_AUDIO_RATE_TEST=1: measure the device's true playback rate by
    // draining a known length of silence. SDL can report a frequency it is not
    // actually running at, which sounds exactly like "the game is too fast".
    static const bool rate_test = [] {
        const char* value = std::getenv("SCARS_AUDIO_RATE_TEST");
        return value != nullptr && value[0] != '0';
    }();
    if (rate_test) {
        const uint32_t seconds = 5;
        const size_t frames = static_cast<size_t>(hz) * seconds;
        std::vector<int16_t> silence(frames * 2, 0);
        SDL_PauseAudioDevice(g_device, 0);
        SDL_QueueAudio(g_device, silence.data(), static_cast<uint32_t>(silence.size() * sizeof(int16_t)));
        const auto start = std::chrono::steady_clock::now();
        while (SDL_GetQueuedAudioSize(g_device) > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        logf("audio: RATE TEST - %u s of audio at %u Hz drained in %.3f s => effective %.0f Hz",
             seconds, hz, took, frames / took);
        SDL_PauseAudioDevice(g_device, 1);
        g_started = false;
    }
    logf("audio: output device %d Hz, %d ch (game %u Hz)",
         g_have.freq, g_have.channels, hz);
    return true;
}

#endif // SCARS_RENDERER_SDL_RT64

} // namespace

void audio_out_set_rate(uint32_t hz) {
    if (hz == 0) {
        return;
    }
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    open_locked(hz);
#else
    (void) hz;
#endif
}

void audio_out_queue(const int16_t* samples, size_t sample_count) {
    if (samples == nullptr || sample_count < 2) {
        return;
    }
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    if (!open_locked(g_rate != 0 ? g_rate : 22050)) {
        return;
    }

    const size_t queued_bytes = SDL_GetQueuedAudioSize(g_device);
    const size_t max_queued_bytes = static_cast<size_t>(kMaxQueuedMs) * kBytesPerFrame * g_have.freq / 1000;
    if (queued_bytes > max_queued_bytes) {
        static uint64_t dropped = 0;
        dropped++;
        if ((dropped % 240) == 1) {
            logf("audio: queue cap hit (%llu drops)", (unsigned long long)dropped);
        }
        return;
    }

    // Count drains: the device ran out of data between two frames, which is what
    // a listener hears as a click or gap.
    static uint64_t underruns = 0;
    if (g_started && SDL_GetQueuedAudioSize(g_device) == 0) {
        underruns++;
    }
    SDL_QueueAudio(g_device, samples, static_cast<uint32_t>(sample_count * sizeof(int16_t)));

    // Throughput diagnostic: submitted frames per second should equal the
    // device's consumption rate (the game's AI rate) while the queue is steady.
    static uint64_t submitted_frames = 0;
    static uint64_t last_report_frames = 0;
    static auto last_report_time = std::chrono::steady_clock::now();
    submitted_frames += sample_count / 2;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time).count();
    if (elapsed_ms >= 2000) {
        const double fps = (submitted_frames - last_report_frames) * 1000.0 / elapsed_ms;
        logf("audio: throughput %.0f frames/s (device %d Hz), queued %zu ms, underruns %llu",
             fps, g_have.freq,
             SDL_GetQueuedAudioSize(g_device) * 1000 / (kBytesPerFrame * g_have.freq),
             (unsigned long long)underruns);
        last_report_frames = submitted_frames;
        last_report_time = now;
    }

    const size_t primed_bytes = static_cast<size_t>(kPrimeMs) * kBytesPerFrame * g_have.freq / 1000;
    if (!g_started && SDL_GetQueuedAudioSize(g_device) >= primed_bytes) {
        SDL_PauseAudioDevice(g_device, 0);
        g_started = true;
        logf("audio: playback started (%zu ms primed)", SDL_GetQueuedAudioSize(g_device) * 1000 / (kBytesPerFrame * g_have.freq));
    }
#else
    (void) samples;
    (void) sample_count;
#endif
}

size_t audio_out_frames_remaining() {
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    if (g_device == 0 || g_have.freq == 0) {
        return 0;
    }
    // Device rate == game rate, so queued frames need no conversion.
    return SDL_GetQueuedAudioSize(g_device) / kBytesPerFrame;
#else
    return 0;
#endif
}

} // namespace scars
