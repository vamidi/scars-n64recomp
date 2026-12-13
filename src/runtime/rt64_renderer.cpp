#include "rt64_renderer.h"
#include "scars_log.h"
#include "sdl_frontend.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
// dxcapi.h (pulled in by RT64's headers) derives from IUnknown; with
// WIN32_LEAN_AND_MEAN those declarations are not in Windows.h. RT64's own
// Windows build relies on the full Windows.h.
#include <Unknwn.h>
#include <oaidl.h>
#endif

#include <hle/rt64_application.h>
#include <hle/rt64_interpreter.h>
#include <common/rt64_user_configuration.h>
#include <ultramodern/ultramodern.hpp>

namespace scars {

extern thread_local bool scars_guard_active;

namespace {

// A display list whose branch goes outside the 8 MiB RDRAM window makes RT64's
// interpreter dereference a wild pointer and take the process down with it
// (observed: connived guest dl jumps resolving to ~33 MiB). RT64 is not ours to
// modify, so the call is guarded: a corrupt list costs one frame and a log line
// instead of a crash.
#if defined(_MSC_VER)
static LONG CALLBACK guard_filter(EXCEPTION_POINTERS* info) {
    if (info != nullptr && info->ExceptionRecord != nullptr &&
        info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        info->ExceptionRecord->NumberParameters >= 2) {
        scars::logf("RT64 display list fault: access %s at 0x%llX (dl start 0x%X)",
                    info->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
                    static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[1]),
                    static_cast<unsigned>(reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress)));
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static bool guarded_process_display_lists(RT64::Application* app, uint8_t* rdram, uint32_t start, uint32_t end) {
    scars::scars_guard_active = true;
    __try {
        app->processDisplayLists(rdram, start, end, true);
        scars::scars_guard_active = false;
        return true;
    }
    __except (guard_filter(GetExceptionInformation())) {
        scars::scars_guard_active = false;
        return false;
    }
}
#else
static bool guarded_process_display_lists(RT64::Application* app, uint8_t* rdram, uint32_t start, uint32_t end) {
    app->processDisplayLists(rdram, start, end, true);
    return true;
}
#endif


// RT64 wants live pointers to the machine's registers and memories. These are
// process-static, like the emulator-side equivalents.
std::array<uint8_t, 0x40> g_rom_header{};
std::array<uint8_t, 0x1000> g_dmem{};
std::array<uint8_t, 0x1000> g_imem{};
uint32_t g_mi_interrupt = 0;
std::array<uint32_t, 8> g_dpc_registers{};

void check_interrupts() {}

RT64::UserConfiguration::GraphicsAPI to_rt64(ultramodern::renderer::GraphicsApi api) {
    using RT = RT64::UserConfiguration::GraphicsAPI;
    switch (api) {
    case ultramodern::renderer::GraphicsApi::D3D12:
        return RT::D3D12;
    case ultramodern::renderer::GraphicsApi::Vulkan:
        return RT::Vulkan;
    case ultramodern::renderer::GraphicsApi::Metal:
        return RT::Metal;
    default:
        return RT::Automatic;
    }
}

RT64::UserConfiguration::Antialiasing to_rt64(ultramodern::renderer::Antialiasing value) {
    using RT = RT64::UserConfiguration::Antialiasing;
    switch (value) {
    case ultramodern::renderer::Antialiasing::MSAA2X:
        return RT::MSAA2X;
    case ultramodern::renderer::Antialiasing::MSAA4X:
        return RT::MSAA4X;
    case ultramodern::renderer::Antialiasing::MSAA8X:
        return RT::MSAA8X;
    default:
        return RT::None;
    }
}

RT64::UserConfiguration::AspectRatio to_rt64(ultramodern::renderer::AspectRatio value) {
    using RT = RT64::UserConfiguration::AspectRatio;
    switch (value) {
    case ultramodern::renderer::AspectRatio::Expand:
        return RT::Expand;
    case ultramodern::renderer::AspectRatio::Manual:
        return RT::Manual;
    default:
        return RT::Original;
    }
}

ultramodern::renderer::SetupResult map_setup_result(RT64::Application::SetupResult result) {
    using RT = RT64::Application::SetupResult;
    using UM = ultramodern::renderer::SetupResult;
    switch (result) {
    case RT::Success:
        return UM::Success;
    case RT::DynamicLibrariesNotFound:
        return UM::DynamicLibrariesNotFound;
    case RT::InvalidGraphicsAPI:
        return UM::InvalidGraphicsAPI;
    case RT::GraphicsAPINotFound:
        return UM::GraphicsAPINotFound;
    case RT::GraphicsDeviceNotFound:
    default:
        return UM::GraphicsDeviceNotFound;
    }
}

ultramodern::renderer::GraphicsApi map_graphics_api(RT64::UserConfiguration::GraphicsAPI api) {
    using RT = RT64::UserConfiguration::GraphicsAPI;
    using UM = ultramodern::renderer::GraphicsApi;
    switch (api) {
    case RT::D3D12:
        return UM::D3D12;
    case RT::Vulkan:
        return UM::Vulkan;
    case RT::Metal:
        return UM::Metal;
    default:
        return UM::Auto;
    }
}

// Maps ultramodern's presentation settings onto RT64's user configuration.
void apply_config(RT64::Application& application, const ultramodern::renderer::GraphicsConfig& config) {
    application.userConfig.graphicsAPI = to_rt64(config.api_option);
    application.userConfig.antialiasing = to_rt64(config.msaa_option);
    application.userConfig.aspectRatio = to_rt64(config.ar_option);

    // SCARS_RES_SCALE adds an exact multiplier (RT64 Manual resolution). Unset
    // keeps the ultramodern option: Auto renders at the window's integer scale,
    // so a 1080p window always has at least 1080 internal lines.
    double manual_scale = 0.0;
    if (const char* scale = std::getenv("SCARS_RES_SCALE"); scale != nullptr && scale[0] != '\0') {
        char* end = nullptr;
        manual_scale = std::strtod(scale, &end);
        if (end == scale || manual_scale <= 0.0) {
            manual_scale = 0.0;
        }
    }

    if (manual_scale > 0.0) {
        application.userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
        application.userConfig.resolutionMultiplier = manual_scale;
        application.userConfig.downsampleMultiplier = 1;
    } else {
        application.userConfig.resolution = config.res_option == ultramodern::renderer::Resolution::Auto
                                                ? RT64::UserConfiguration::Resolution::WindowIntegerScale
                                                : RT64::UserConfiguration::Resolution::Manual;
        application.userConfig.resolutionMultiplier =
            config.res_option == ultramodern::renderer::Resolution::Original2x
                ? 2.0 * (config.ds_option > 0 ? config.ds_option : 1)
                : static_cast<double>(config.ds_option > 0 ? config.ds_option : 1);
        application.userConfig.downsampleMultiplier = config.ds_option > 0 ? config.ds_option : 1;
    }
    application.userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
    application.userConfig.internalColorFormat =
        config.hpfb_option == ultramodern::renderer::HighPrecisionFramebuffer::On
            ? RT64::UserConfiguration::InternalColorFormat::High
        : config.hpfb_option == ultramodern::renderer::HighPrecisionFramebuffer::Off
            ? RT64::UserConfiguration::InternalColorFormat::Standard
            : RT64::UserConfiguration::InternalColorFormat::Automatic;

    // Presentation rate. The guest still ticks at its own rate; when the target
    // is above it, RT64 interpolates the 3D transforms and generates the
    // in-between frames. configure_video() locks this to 60 by default.
    switch (config.rr_option) {
    case ultramodern::renderer::RefreshRate::Display:
        application.userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Display;
        break;
    case ultramodern::renderer::RefreshRate::Manual:
        application.userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Manual;
        break;
    default:
        application.userConfig.refreshRate = RT64::UserConfiguration::RefreshRate::Original;
        break;
    }
    application.userConfig.refreshRateTarget = config.rr_manual_value > 0 ? config.rr_manual_value : 60;
}

class Rt64Renderer final : public ultramodern::renderer::RendererContext {
public:
    Rt64Renderer(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode)
        : rdram_(rdram) {
        g_rom_header.fill(0);
        g_dmem.fill(0);
        g_imem.fill(0);
        g_mi_interrupt = 0;
        g_dpc_registers.fill(0);

        RT64::Application::Core core{};
#ifdef _WIN32
        core.window = window_handle.window;
#elif defined(__SWITCH__)
        // Only used as a non-null "window supplied" marker: the project's
        // ApplicationWindow replacement presents into nwindowGetDefault().
        core.window = reinterpret_cast<decltype(core.window)>(window_handle);
#else
        core.window = window_handle;
#endif
        core.checkInterrupts = &check_interrupts;
        core.HEADER = g_rom_header.data();
        core.RDRAM = rdram;
        core.DMEM = g_dmem.data();
        core.IMEM = g_imem.data();
        core.MI_INTR_REG = &g_mi_interrupt;
        core.DPC_START_REG = &g_dpc_registers[0];
        core.DPC_END_REG = &g_dpc_registers[1];
        core.DPC_CURRENT_REG = &g_dpc_registers[2];
        core.DPC_STATUS_REG = &g_dpc_registers[3];
        core.DPC_CLOCK_REG = &g_dpc_registers[4];
        core.DPC_BUFBUSY_REG = &g_dpc_registers[5];
        core.DPC_PIPEBUSY_REG = &g_dpc_registers[6];
        core.DPC_TMEM_REG = &g_dpc_registers[7];

        auto* vi = ultramodern::renderer::get_vi_regs();
        core.VI_STATUS_REG = &vi->VI_STATUS_REG;
        core.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
        core.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
        core.VI_INTR_REG = &vi->VI_INTR_REG;
        core.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
        core.VI_TIMING_REG = &vi->VI_TIMING_REG;
        core.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
        core.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
        core.VI_LEAP_REG = &vi->VI_LEAP_REG;
        core.VI_H_START_REG = &vi->VI_H_START_REG;
        core.VI_V_START_REG = &vi->VI_V_START_REG;
        core.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
        core.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
        core.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;

        RT64::ApplicationConfiguration app_config{};
        app_config.appId = "scars-port";
        // No launcher yet: keep RT64 from reading/writing a user config file and
        // use the compiled-in defaults.
        app_config.useConfigurationFile = false;

        logf("RT64: creating Application (Vulkan via NXVK)");
        application_ = std::make_unique<RT64::Application>(core, app_config);
        logf("RT64: Application created; calling setup");
        const auto config = ultramodern::renderer::get_graphics_config();
        apply_config(*application_, config);
        logf("RT64 config: api=%d msaa=%d res=%d ds=%d ar=%d hpfb=%d rr=%d rr_manual=%d wm=%d hr=%d",
             static_cast<int>(config.api_option), static_cast<int>(config.msaa_option),
             static_cast<int>(config.res_option), config.ds_option, static_cast<int>(config.ar_option),
             static_cast<int>(config.hpfb_option), static_cast<int>(config.rr_option),
             config.rr_manual_value, static_cast<int>(config.wm_option), static_cast<int>(config.hr_option));
        application_->userConfig.developerMode = developer_mode;
        // Trim the inferred VI guard rows so the 320x200-ish PAL image fills the
        // window without a border.
        application_->enhancementConfig.presentation.removeBlackBorders = true;

        uint32_t thread_id = 0;
#ifdef _WIN32
        thread_id = window_handle.thread_id;
#endif
        setup_result = map_setup_result(application_->setup(thread_id));
        logf("RT64: setup result %d", static_cast<int>(setup_result));
        if (setup_result != ultramodern::renderer::SetupResult::Success) {
            logf("RT64 setup failed (result %d)", static_cast<int>(setup_result));
            application_.reset();
            return;
        }

        chosen_api = map_graphics_api(application_->chosenGraphicsAPI);
        logf("RT64 ready (graphics API %d)", static_cast<int>(chosen_api));
    }

    ~Rt64Renderer() override {
        shutdown();
    }

    bool valid() override {
        return application_ != nullptr;
    }

    bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                       const ultramodern::renderer::GraphicsConfig& new_config) override {
        if (application_ == nullptr || old_config == new_config) {
            return false;
        }
        apply_config(*application_, new_config);
        if (old_config.wm_option != new_config.wm_option) {
            application_->setFullScreen(new_config.wm_option == ultramodern::renderer::WindowMode::Fullscreen);
        }
        return true;
    }

    void enable_instant_present() override {}

    void send_dl(const OSTask* task) override {
        if (application_ == nullptr || task == nullptr) {
            return;
        }

        // RT64 indexes RDRAM by physical offset; the guest hands us a kseg0
        // virtual address (0x803314F0), whose physical form is the low 29 bits.
        const uint32_t data_ptr = static_cast<uint32_t>(task->t.data_ptr) & 0x1FFFFFFFu;
        if (data_ptr == 0) {
            return;
        }

        // Diagnostic: SCARS_DL_DUMP_AT=<ms> writes the next few display lists,
        // so a frame's command stream can be decoded offline without touching
        // RT64. SCARS_DL_DUMP_COUNT selects how many (default 4).
        {
            static const long long dump_at = [] {
                const char* value = std::getenv("SCARS_DL_DUMP_AT");
                return value != nullptr ? std::atoll(value) : 0;
            }();
            static const int dump_count = [] {
                const char* value = std::getenv("SCARS_DL_DUMP_COUNT");
                return value != nullptr ? std::atoi(value) : 4;
            }();
            static const auto started = std::chrono::steady_clock::now();
            static int remaining = -1;
            if (dump_at > 0) {
                if (remaining < 0) {
                    const long long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - started).count();
                    if (elapsed >= dump_at) {
                        remaining = dump_count;
                    }
                }
                if (remaining > 0) {
                    const int index = dump_count - remaining;
                    remaining--;
                    const uint32_t size = static_cast<uint32_t>(task->t.data_size);
                    if (data_ptr + size <= 0x800000u) {
                        char name[64];
                        std::snprintf(name, sizeof(name), "dl_dump_%d.bin", index);
                        if (FILE* file = std::fopen(name, "wb")) {
                            std::fwrite(rdram_ + data_ptr, 1, size, file);
                            std::fclose(file);
                        }
                    }
                    logf("dumped display list %d: 0x%08X (size 0x%X)", index, data_ptr, size);
                }
            }
        }

        // Pick the GBI from the microcode in RDRAM. RT64 hashes the text and
        // data blocks; the result is logged once because an unrecognised ucode
        // means the task cannot be decoded and Phase 3 needs RSPRecomp.
        if (application_->interpreter) {
            application_->interpreter->loadUCodeGBI(static_cast<uint32_t>(task->t.ucode) & 0x1FFFFFFFu,
                                                    static_cast<uint32_t>(task->t.ucode_data) & 0x1FFFFFFFu, true);
            const bool recognised = application_->interpreter->hleGBI != nullptr;
            if (!recognised) {
                // The game switches ucode at some screens (the language menu
                // does). Keep the address visible so the missing GBI can be
                // identified from the log.
                logf("RT64: no GBI for ucode=0x%08X data=0x%08X (task data 0x%08X size 0x%X)",
                     static_cast<uint32_t>(task->t.ucode), static_cast<uint32_t>(task->t.ucode_data),
                     data_ptr, static_cast<uint32_t>(task->t.data_size));
            }
            if (!ucode_reported_) {
                ucode_reported_ = true;
                if (recognised) {
                    // GBI carries the decoded ucode family; the human-readable
                    // variant name lives on the matching GBIInstance.
                    logf("RT64 HLE microcode recognised: family %d (ucode=0x%08X)",
                         static_cast<int>(application_->interpreter->hleGBI->ucode),
                         static_cast<uint32_t>(task->t.ucode));
                } else {
                    logf("RT64 does not recognise the graphics ucode at 0x%08X; "
                         "this task cannot be decoded by HLE (RSPRecomp needed)",
                         static_cast<uint32_t>(task->t.ucode));
                }
            }
            if (!recognised) {
                return;
            }
        }

        log_throttled("rt64-dl", 4, "RT64 decoding display list 0x%08X (size 0x%X)", data_ptr,
                      task->t.data_size);
        const auto dl_start = std::chrono::steady_clock::now();
        const bool dl_ok = guarded_process_display_lists(application_.get(), rdram_, data_ptr, data_ptr + task->t.data_size);
        const auto dl_us = std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::steady_clock::now() - dl_start)
                               .count();
        {
            static unsigned long long count = 0;
            static unsigned long long total_us = 0;
            static unsigned long long max_us = 0;
            static unsigned long long window_total_us = 0;
            static unsigned long long window_max_us = 0;
            count++;
            total_us += static_cast<unsigned long long>(dl_us);
            window_total_us += static_cast<unsigned long long>(dl_us);
            if (static_cast<unsigned long long>(dl_us) > max_us) {
                max_us = static_cast<unsigned long long>(dl_us);
            }
            if (static_cast<unsigned long long>(dl_us) > window_max_us) {
                window_max_us = static_cast<unsigned long long>(dl_us);
            }
            if ((count % 60) == 0) {
                logf("perf: display lists=%llu window_avg=%llu us window_max=%llu us (cumulative avg=%llu us max=%llu us)",
                     count, window_total_us / 60, window_max_us, total_us / count, max_us);
                window_total_us = 0;
                window_max_us = 0;
            }
        }
        if (!dl_ok) {
            logf("RT64 faulted interpreting display list 0x%08X (size 0x%X); skipping this frame",
                 data_ptr, static_cast<uint32_t>(task->t.data_size));
        }
    }

    void send_dummy_workload(uint32_t fb_address) override {
        (void) fb_address;
        if (application_ != nullptr) {
            application_->updateScreen();
        }
    }

    void update_screen() override {
        if (application_) {
            const auto start = std::chrono::steady_clock::now();
            application_->updateScreen();
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - start)
                                .count();
            static unsigned long long count = 0;
            static unsigned long long total_us = 0;
            static unsigned long long max_us = 0;
            count++;
            total_us += static_cast<unsigned long long>(us);
            if (static_cast<unsigned long long>(us) > max_us) {
                max_us = static_cast<unsigned long long>(us);
            }
            if ((count % 60) == 0) {
                logf("perf: updateScreen=%llu avg=%llu us max=%llu us", count, total_us / count, max_us);
            }
        }
    }

    void shutdown() override {
        if (application_ != nullptr) {
            application_->end();
            application_.reset();
        }
    }

    uint32_t get_display_framerate() const override {
        // PAL. The runtime's VI thread still paces at 60 Hz (see the state
        // document); this only reports the authored rate to the renderer.
        return 50;
    }

    float get_resolution_scale() const override {
        return 1.0f;
    }

private:
    uint8_t* rdram_ = nullptr;
    std::unique_ptr<RT64::Application> application_;
    bool ucode_reported_ = false;
};

} // namespace

void configure_video() {
    using namespace ultramodern::renderer;
    GraphicsConfig config = get_graphics_config();

    // Widescreen is the default. RT64's Expand multiplies the projection's x
    // row by the target aspect, so a 16:9 window widens the field of view
    // instead of stretching the 4:3 image. SCARS_ASPECT=original keeps 4:3.
    const char* aspect = std::getenv("SCARS_ASPECT");
    if (aspect != nullptr && (std::strcmp(aspect, "original") == 0 || std::strcmp(aspect, "4:3") == 0)) {
        config.ar_option = AspectRatio::Original;
    } else {
        config.ar_option = AspectRatio::Expand;
    }

    // Auto maps to RT64's WindowIntegerScale: the render target is at least as
    // tall as the window, whichever VI height the scene uses.
    config.res_option = Resolution::Auto;

    // Presentation rate, and therefore frame interpolation. The guest renders
    // at 30 (one frame per 2 VI retraces); a target above that makes RT64 lerp
    // the 3D transforms and draw the in-between frames. Lock to 60 by default
    // so a 60 fps capture gets a clean cadence; SCARS_FPS=display follows the
    // monitor, SCARS_FPS=original keeps the game's rate, SCARS_FPS=<n> locks.
    config.rr_option = RefreshRate::Manual;
    config.rr_manual_value = 60;
    if (const char* fps = std::getenv("SCARS_FPS"); fps != nullptr && fps[0] != '\0') {
        if (std::strcmp(fps, "display") == 0) {
            config.rr_option = RefreshRate::Display;
        } else if (std::strcmp(fps, "original") == 0) {
            config.rr_option = RefreshRate::Original;
        } else {
            char* end = nullptr;
            const long value = std::strtol(fps, &end, 10);
            if (end != fps && value >= 20 && value <= 1000) {
                config.rr_option = RefreshRate::Manual;
                config.rr_manual_value = static_cast<int>(value);
            }
        }
    }

    if (const char* msaa = std::getenv("SCARS_MSAA"); msaa != nullptr && msaa[0] != '\0') {
        if (std::strcmp(msaa, "2") == 0) {
            config.msaa_option = Antialiasing::MSAA2X;
        } else if (std::strcmp(msaa, "4") == 0) {
            config.msaa_option = Antialiasing::MSAA4X;
        } else if (std::strcmp(msaa, "8") == 0) {
            config.msaa_option = Antialiasing::MSAA8X;
        } else {
            config.msaa_option = Antialiasing::None;
        }
    }

    set_graphics_config(config);

    const VideoMode mode = sdl_video_mode();
    const char* scale = std::getenv("SCARS_RES_SCALE");
    char fps_text[32];
    if (config.rr_option == RefreshRate::Display) {
        std::snprintf(fps_text, sizeof(fps_text), "display");
    } else if (config.rr_option == RefreshRate::Original) {
        std::snprintf(fps_text, sizeof(fps_text), "original");
    } else {
        std::snprintf(fps_text, sizeof(fps_text), "%d", config.rr_manual_value);
    }
    logf("video: %s, %s%s, window %dx%d%s, msaa=%d, fps=%s (%s)", 
         config.ar_option == AspectRatio::Expand ? "16:9 expand" : "4:3",
         config.res_option == Resolution::Auto ? "window integer scale" : "manual",
         (scale != nullptr && scale[0] != '\0') ? " (SCARS_RES_SCALE)" : "", mode.width, mode.height,
         mode.fullscreen ? " fullscreen desktop" : "", static_cast<int>(config.msaa_option), fps_text,
         config.rr_option == RefreshRate::Original ? "game rate, no interpolation" : "interpolated frames");
}

std::unique_ptr<ultramodern::renderer::RendererContext> create_rt64_renderer(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
    return std::make_unique<Rt64Renderer>(rdram, window_handle, developer_mode);
}

} // namespace scars
