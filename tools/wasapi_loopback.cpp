// WASAPI loopback recorder (development tool).
//
// Records what the default render device is actually playing, so the audio we
// queue can be compared with the audio that reaches the OS mixer. Built out of
// tree with cl.exe:
//
//   cl /nologo /EHsc /O2 tools/wasapi_loopback.cpp /link ole32.lib
//
// Usage: wasapi_loopback <seconds> <output.wav>
//
// Writes S16 stereo at the device mix rate (usually 48000).

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>

namespace {

void write_wav_header(FILE* file, uint32_t rate, uint16_t channels, uint16_t bits, uint32_t data_bytes) {
    const uint16_t block_align = static_cast<uint16_t>(channels * bits / 8);
    std::fwrite("RIFF", 1, 4, file);
    const uint32_t chunk = 36 + data_bytes;
    std::fwrite(&chunk, 4, 1, file);
    std::fwrite("WAVEfmt ", 1, 8, file);
    const uint32_t fmt_size = 16;
    std::fwrite(&fmt_size, 4, 1, file);
    const uint16_t pcm = 1;
    std::fwrite(&pcm, 2, 1, file);
    std::fwrite(&channels, 2, 1, file);
    std::fwrite(&rate, 4, 1, file);
    const uint32_t byte_rate = rate * block_align;
    std::fwrite(&byte_rate, 4, 1, file);
    std::fwrite(&block_align, 2, 1, file);
    std::fwrite(&bits, 2, 1, file);
    std::fwrite("data", 1, 4, file);
    std::fwrite(&data_bytes, 4, 1, file);
}

// Convert one device-format sample to S16. Handles the two formats WASAPI
// shared mode actually uses: 32-bit float and 16-bit PCM.
inline int16_t to_s16(const BYTE* sample, const WAVEFORMATEX* format) {
    if (format->wBitsPerSample == 32) {
        const float v = *reinterpret_cast<const float*>(sample);
        const float clamped = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
        return static_cast<int16_t>(clamped * 32767.0f);
    }
    return *reinterpret_cast<const int16_t*>(sample);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <seconds> <output.wav>\n", argv[0]);
        return 2;
    }
    const double seconds = std::atof(argv[1]);
    const char* output_path = argv[2];

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        std::fprintf(stderr, "CoInitializeEx failed: 0x%08lX\n", hr);
        return 1;
    }

    IMMDeviceEnumerator* enumerator = nullptr;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr)) {
        std::fprintf(stderr, "MMDeviceEnumerator failed: 0x%08lX\n", hr);
        return 1;
    }

    IMMDevice* device = nullptr;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(hr)) {
        std::fprintf(stderr, "GetDefaultAudioEndpoint failed: 0x%08lX\n", hr);
        return 1;
    }

    IAudioClient* client = nullptr;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
    if (FAILED(hr)) {
        std::fprintf(stderr, "Activate(IAudioClient) failed: 0x%08lX\n", hr);
        return 1;
    }

    WAVEFORMATEX* mix = nullptr;
    hr = client->GetMixFormat(&mix);
    if (FAILED(hr)) {
        std::fprintf(stderr, "GetMixFormat failed: 0x%08lX\n", hr);
        return 1;
    }
    std::fprintf(stderr, "[loopback] mix format: %u Hz, %u ch, %u bits\n",
                 mix->nSamplesPerSec, mix->nChannels, mix->wBitsPerSample);

    // Ask for 200 ms of shared-mode buffering.
    const REFERENCE_TIME duration = 2000000;
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                            duration, 0, mix, nullptr);
    if (FAILED(hr)) {
        std::fprintf(stderr, "Initialize(loopback) failed: 0x%08lX\n", hr);
        return 1;
    }

    IAudioCaptureClient* capture = nullptr;
    hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
    if (FAILED(hr)) {
        std::fprintf(stderr, "GetService(IAudioCaptureClient) failed: 0x%08lX\n", hr);
        return 1;
    }

    UINT32 buffer_frames = 0;
    client->GetBufferSize(&buffer_frames);

    FILE* out = std::fopen(output_path, "wb");
    if (out == nullptr) {
        std::fprintf(stderr, "cannot open %s\n", output_path);
        return 1;
    }
    write_wav_header(out, mix->nSamplesPerSec, mix->nChannels, 16, 0);

    hr = client->Start();
    if (FAILED(hr)) {
        std::fprintf(stderr, "Start failed: 0x%08lX\n", hr);
        return 1;
    }

    const uint32_t frame_bytes = mix->nBlockAlign;
    const uint32_t target_frames = static_cast<uint32_t>(seconds * mix->nSamplesPerSec);
    uint32_t written_frames = 0;
    std::vector<int16_t> converted;
    converted.reserve(static_cast<size_t>(buffer_frames) * mix->nChannels);

    while (written_frames < target_frames) {
        UINT32 packet = 0;
        hr = capture->GetNextPacketSize(&packet);
        if (FAILED(hr)) {
            break;
        }
        if (packet == 0) {
            Sleep(5);
            continue;
        }

        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (FAILED(hr)) {
            break;
        }

        converted.clear();
        for (UINT32 i = 0; i < frames; i++) {
            const BYTE* frame = data + static_cast<size_t>(i) * frame_bytes;
            for (UINT16 ch = 0; ch < mix->nChannels; ch++) {
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    converted.push_back(0);
                }
                else {
                    converted.push_back(to_s16(frame + ch * (mix->wBitsPerSample / 8), mix));
                }
            }
        }
        capture->ReleaseBuffer(frames);

        const uint32_t take = std::min<uint32_t>(frames, target_frames - written_frames);
        std::fwrite(converted.data(), sizeof(int16_t), static_cast<size_t>(take) * mix->nChannels, out);
        written_frames += take;
    }

    client->Stop();
    std::fclose(out);

    // Patch the sizes now that the amount is known.
    const uint32_t data_bytes = written_frames * mix->nChannels * 2;
    out = std::fopen(output_path, "r+b");
    if (out != nullptr) {
        std::fseek(out, 0, SEEK_SET);
        write_wav_header(out, mix->nSamplesPerSec, mix->nChannels, 16, data_bytes);
        std::fclose(out);
    }

    std::fprintf(stderr, "[loopback] recorded %u frames (%.2f s)\n",
                 written_frames, static_cast<double>(written_frames) / mix->nSamplesPerSec);

    capture->Release();
    client->Release();
    device->Release();
    enumerator->Release();
    CoTaskMemFree(mix);
    CoUninitialize();
    return 0;
}
