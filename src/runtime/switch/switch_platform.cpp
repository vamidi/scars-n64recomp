// Nintendo Switch platform glue: applet sizing, VI dimensions and the fixed
// sdmc profile. Nothing here touches the renderer.
#include "switch_platform.h"

extern "C" {
#include <switch.h>
}

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>

// Full application applet heap (libnx sizes it from the applet pool).
u32 __nx_applet_type = AppletType_Application;

namespace scars::switch_platform {
namespace {

constexpr const char* kProfileDirectory = "sdmc:/switch/scars";

std::atomic<int> g_width{1280};
std::atomic<int> g_height{720};
std::atomic<int> g_mode{-1};
std::atomic<bool> g_mode_pending{false};

void set_target_mode(int mode) {
    // Dock/undock: 1080p docked, 720p handheld and tabletop.
    const bool docked = mode == static_cast<int>(AppletOperationMode_Console);
    g_width.store(docked ? 1920 : 1280, std::memory_order_relaxed);
    g_height.store(docked ? 1080 : 720, std::memory_order_relaxed);
}

void make_profile_directory() {
    // mkdir on "sdmc:" itself is invalid; create the mount-rooted directory
    // only. fsdevMountSdmc is implicit for applets.
    mkdir(kProfileDirectory, 0777);
}

} // namespace

void initialise() {
    make_profile_directory();
    const int mode = static_cast<int>(appletGetOperationMode());
    g_mode.store(mode, std::memory_order_relaxed);
    set_target_mode(mode);
    const u32 width = static_cast<u32>(g_width.load(std::memory_order_relaxed));
    const u32 height = static_cast<u32>(g_height.load(std::memory_order_relaxed));
    const Result rc = nwindowSetDimensions(nwindowGetDefault(), width, height);
    g_mode_pending.store(false, std::memory_order_release);
    std::fprintf(stderr, "[switch] VI mode=%s resolution=%ux%u%s\n",
                 mode == static_cast<int>(AppletOperationMode_Console) ? "docked" : "handheld", width, height,
                 R_SUCCEEDED(rc) ? "" : " (set failed)");
}

void refresh() {
    static unsigned poll = 0;
    if ((poll++ % 30) != 0) {
        return;
    }
    const int mode = static_cast<int>(appletGetOperationMode());
    if (mode == g_mode.load(std::memory_order_relaxed)) {
        return;
    }
    g_mode.store(mode, std::memory_order_relaxed);
    set_target_mode(mode);
    g_mode_pending.store(true, std::memory_order_release);
    std::fprintf(stderr, "[switch] operation mode changed; pending %dx%d\n",
                 g_width.load(std::memory_order_relaxed), g_height.load(std::memory_order_relaxed));
}

bool mode_changed() {
    return g_mode_pending.load(std::memory_order_acquire);
}

void apply_mode() {
    const u32 width = static_cast<u32>(g_width.load(std::memory_order_relaxed));
    const u32 height = static_cast<u32>(g_height.load(std::memory_order_relaxed));
    const Result rc = nwindowSetDimensions(nwindowGetDefault(), width, height);
    g_mode_pending.store(false, std::memory_order_release);
    std::fprintf(stderr, "[switch] VI resolution applied %ux%u%s\n", width, height,
                 R_SUCCEEDED(rc) ? "" : " (set failed)");
}

int width() {
    return g_width.load(std::memory_order_relaxed);
}

int height() {
    return g_height.load(std::memory_order_relaxed);
}

} // namespace scars::switch_platform

// libnx calls constructors before the C++ runtime is fully up; this one only
// uses plain C calls. NVK refuses to create a device until the application
// acknowledges the driver's maturity. The boot marker is written before main
// so a silent early exit is still diagnosable.
extern "C" __attribute__((constructor)) void scars_switch_environment(void) {
    mkdir("sdmc:/switch/scars", 0777);
    if (std::FILE* file = std::fopen("sdmc:/switch/scars/boot.log", "a")) {
        std::fputs("nro entry reached\n", file);
        std::fclose(file);
    }
    setenv("NVK_I_WANT_A_BROKEN_VULKAN_DRIVER", "1", 1);
}
