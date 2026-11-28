#include "audio_out.h"

#include "scars_log.h"

#ifdef SCARS_RENDERER_SDL_RT64
#include <SDL.h>
#endif

#include <mutex>
#include <vector>

namespace scars {
namespace {

#ifdef SCARS_RENDERER_SDL_RT64

// Keep the device queue short: a few hundred milliseconds of slack absorbs
// jitter, anything beyond that is audible latency.
constexpr size_t kBytesPerFrame = 2 * sizeof(int16_t);
constexpr uint32_t kMaxQueuedMs = 250;

std::mutex g_lock;
SDL_AudioDeviceID g_device = 0;
SDL_AudioStream* g_stream = nullptr;
SDL_AudioSpec g_have{};
uint32_t g_source_rate = 22050;
bool g_open_failed = false;

bool open_locked() {
    if (g_device != 0) {
        return true;
    }
    if (g_open_failed) {
        return false;
    }

    SDL_AudioSpec want{};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = nullptr; // queued audio

    g_device = SDL_OpenAudioDevice(nullptr, 0, &want, &g_have, 0);
    if (g_device == 0) {
        g_open_failed = true;
        logf("audio: SDL_OpenAudioDevice failed (%s) - running silent", SDL_GetError());
        return false;
    }

    SDL_PauseAudioDevice(g_device, 0);
    logf("audio: output device %d Hz, %d ch (game %u Hz)",
         g_have.freq, g_have.channels, g_source_rate);
    return true;
}

void rebuild_stream_locked() {
    if (g_stream != nullptr) {
        SDL_FreeAudioStream(g_stream);
        g_stream = nullptr;
    }
    g_stream = SDL_NewAudioStream(AUDIO_S16SYS, 2, static_cast<int>(g_source_rate),
                                  g_have.format, g_have.channels, g_have.freq);
    if (g_stream == nullptr) {
        logf("audio: SDL_NewAudioStream failed (%s)", SDL_GetError());
    }
}

#endif // SCARS_RENDERER_SDL_RT64

} // namespace

void audio_out_set_rate(uint32_t hz) {
    if (hz == 0) {
        return;
    }
#ifdef SCARS_RENDERER_SDL_RT64
    std::lock_guard lock{g_lock};
    if (hz == g_source_rate && g_stream != nullptr) {
        return;
    }
    g_source_rate = hz;
    if (g_device != 0) {
        rebuild_stream_locked();
    }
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
    if (!open_locked()) {
        return;
    }
    if (g_stream == nullptr) {
        rebuild_stream_locked();
    }
    if (g_stream == nullptr) {
        return;
    }

    // Drop the frame rather than let the queue grow without bound: staying in
    // sync with the picture matters more than hearing every sample.
    static uint64_t dropped_frames = 0;
    static uint64_t queued_frames = 0;
    const size_t max_queued_bytes = static_cast<size_t>(kMaxQueuedMs) * kBytesPerFrame * g_have.freq / 1000;
    if (SDL_GetQueuedAudioSize(g_device) > max_queued_bytes) {
        dropped_frames++;
        if ((dropped_frames % 240) == 1) {
            logf("audio: queue cap hit (%llu drops, queued %zu ms)",
                 (unsigned long long)dropped_frames, SDL_GetQueuedAudioSize(g_device) * 1000 / (kBytesPerFrame * g_have.freq));
        }
        return;
    }

    // An underrun is what choppy audio sounds like: the device ran out of data
    // between two frames and played silence for a while.
    static uint64_t underruns = 0;
    static uint64_t frames_queued = 0;
    if (SDL_GetQueuedAudioSize(g_device) == 0) {
        underruns++;
        if ((underruns % 20) == 1) {
            logf("audio: underrun #%llu (device queue was empty)", (unsigned long long)underruns);
        }
    }

    const int bytes = static_cast<int>(sample_count * sizeof(int16_t));
    if (SDL_AudioStreamPut(g_stream, samples, bytes) != 0) {
        return;
    }

    int available = SDL_AudioStreamAvailable(g_stream);
    if (available <= 0) {
        return;
    }

    // Convert in one go; SDL_QueueAudio copies, so a stack buffer would do, but
    // a member buffer avoids a large stack frame in the audio path.
    static std::vector<uint8_t> converted;
    converted.resize(static_cast<size_t>(available));
    const int got = SDL_AudioStreamGet(g_stream, converted.data(), available);
    if (got > 0) {
        SDL_QueueAudio(g_device, converted.data(), static_cast<uint32_t>(got));
        static bool announced = false;
        if (!announced) {
            announced = true;
            logf("audio: first frame queued (%d bytes at %d Hz)", got, g_have.freq);
        }
        queued_frames++;
        frames_queued++;
        if ((queued_frames % 120) == 0) {
            logf("audio: queued %zu ms, %llu dropped, %llu underruns (%llu frames)",
                 SDL_GetQueuedAudioSize(g_device) * 1000 / (kBytesPerFrame * g_have.freq),
                 (unsigned long long)dropped_frames, (unsigned long long)underruns,
                 (unsigned long long)frames_queued);
        }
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
    const size_t queued_bytes = SDL_GetQueuedAudioSize(g_device);
    const size_t device_frames = queued_bytes / kBytesPerFrame;
    // The runtime expects frames at the rate the game produces them.
    return device_frames * g_source_rate / g_have.freq;
#else
    return 0;
#endif
}

} // namespace scars
