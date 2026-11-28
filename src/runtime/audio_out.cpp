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
#include <mutex>
#include <vector>

namespace scars {
namespace {

#ifdef SCARS_RENDERER_SDL_RT64

constexpr size_t kBytesPerFrame = 2 * sizeof(int16_t);
constexpr uint32_t kMaxQueuedMs = 250;   // hard ceiling, drops if exceeded
constexpr uint32_t kPrimeMs = 120;       // buffer this much before unpausing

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

    SDL_QueueAudio(g_device, samples, static_cast<uint32_t>(sample_count * sizeof(int16_t)));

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
