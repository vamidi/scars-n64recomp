// Host audio output.
//
// The runtime hands us the finished PCM frame (S16, interleaved stereo) at the
// AI DAC rate; this puts it on a real device. Without it the game is silent no
// matter what the audio engine produces - the samples would stay in RDRAM.
//
// The device is opened once and kept at its native rate; an SDL_AudioStream
// converts from the game's rate (48000 briefly during boot, then 22050) to the
// device rate, so a rate change never needs the device reopened.

#ifndef SCARS_AUDIO_OUT_H
#define SCARS_AUDIO_OUT_H

#include <cstddef>
#include <cstdint>

namespace scars {

// The rate the game is producing frames at (osAiSetFrequency).
void audio_out_set_rate(uint32_t hz);

// Interleaved stereo S16, `sample_count` individual samples (frames * 2).
// Returns the number of stereo frames actually queued on the device (0 when the
// buffer was rejected by the queue cap or the device is closed). The guest AI
// model must only account for frames that really reached the host queue.
size_t audio_out_queue(const int16_t* samples, size_t sample_count);

// Frames still queued for the host device, expressed at the game's rate. The
// runtime converts this to bytes to pace the AI. This is the callback ring only:
// the device/OS holds a further chunk that the callback has already consumed.
size_t audio_out_frames_remaining();

} // namespace scars

#endif // SCARS_AUDIO_OUT_H
