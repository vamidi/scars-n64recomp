#include "sdl_frontend.h"
#include "scars_log.h"
#include "guest_pak.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <SDL.h>

#ifdef __SWITCH__
#include <switch.h>
#include "switch/switch_platform.h"
#endif

extern "C" uint64_t scars_vi_count();

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <SDL_syswm.h>
#endif

namespace scars {
namespace {

SDL_Window* g_window = nullptr;
SDL_GameController* g_controllers[4] = {nullptr, nullptr, nullptr, nullptr};
bool g_keyboard_claimed = false;

#ifdef __SWITCH__
PadState g_pad{};
bool g_pad_ready = false;
#endif

int env_int(const char* name, int fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') {
        return fallback;
    }
    char* end = nullptr;
    const long parsed = std::strtol(value, &end, 10);
    if (end == value || parsed < 16 || parsed > 16384) {
        return fallback;
    }
    return static_cast<int>(parsed);
}

bool env_flag(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

// N64 button bits, as osContPad uses them.
constexpr uint16_t kA = 0x8000;
constexpr uint16_t kB = 0x4000;
constexpr uint16_t kZ = 0x2000;
constexpr uint16_t kStart = 0x1000;
constexpr uint16_t kUp = 0x0800;
constexpr uint16_t kDown = 0x0400;
constexpr uint16_t kLeft = 0x0200;
constexpr uint16_t kRight = 0x0100;
constexpr uint16_t kL = 0x0020;
constexpr uint16_t kR = 0x0010;
constexpr uint16_t kCUp = 0x0008;
constexpr uint16_t kCDown = 0x0004;
constexpr uint16_t kCLeft = 0x0002;
constexpr uint16_t kCRight = 0x0001;

// Deterministic input script. SCARS_INPUT_SCRIPT is a comma-separated list of
// pulses scheduled on the game's retrace counter (not wall time), so the same
// sequence runs at the same point in every run:
//
//   <start>[-<end>]/<period>:<buttons>:<hold>
//   <start>:<buttons>:<hold>
//
// e.g. "1200-1900/60:START:10,2400-60000/60:A:50,2400-60000/240:SR:180"
// Button names are case-insensitive and joined with '+': START, A, B, Z, L, R,
// UP, DOWN, LEFT, RIGHT, CUP, CDOWN, CLEFT, CRIGHT. Analogue stick pseudo-names
// are SL/SR/SU/SD (or STICKLEFT/STICKRIGHT/STICKUP/STICKDOWN); they set the
// stick instead of a button and can be combined with one. Holds shorter than
// ~10 frames can fall between the guest's input polls; use a repeat for menus.
struct InputPulse {
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t period = 0;
    uint64_t hold = 1;
    uint16_t buttons = 0;
    float stick_x = 0.0f;
    float stick_y = 0.0f;
    bool was_active = false;
};

std::vector<InputPulse> g_input_script;
bool g_input_script_loaded = false;

bool name_equals(const std::string& name, const char* lower) {
    if (name.size() != std::strlen(lower)) {
        return false;
    }
    for (size_t i = 0; i < name.size(); i++) {
        const char c = name[i] >= 'A' && name[i] <= 'Z' ? static_cast<char>(name[i] - 'A' + 'a') : name[i];
        if (c != lower[i]) {
            return false;
        }
    }
    return true;
}

void parse_controls(const std::string& text, uint16_t* buttons, float* stick_x, float* stick_y) {
    size_t begin = 0;
    while (begin <= text.size()) {
        const size_t plus = text.find('+', begin);
        const std::string name = text.substr(begin, plus == std::string::npos ? std::string::npos : plus - begin);
        if (name_equals(name, "start") || name_equals(name, "s")) { *buttons |= kStart; }
        else if (name_equals(name, "a")) { *buttons |= kA; }
        else if (name_equals(name, "b")) { *buttons |= kB; }
        else if (name_equals(name, "z")) { *buttons |= kZ; }
        else if (name_equals(name, "l")) { *buttons |= kL; }
        else if (name_equals(name, "r")) { *buttons |= kR; }
        else if (name_equals(name, "up") || name_equals(name, "dup")) { *buttons |= kUp; }
        else if (name_equals(name, "down") || name_equals(name, "ddown")) { *buttons |= kDown; }
        else if (name_equals(name, "left") || name_equals(name, "dleft")) { *buttons |= kLeft; }
        else if (name_equals(name, "right") || name_equals(name, "dright")) { *buttons |= kRight; }
        else if (name_equals(name, "cup") || name_equals(name, "c1")) { *buttons |= kCUp; }
        else if (name_equals(name, "cdown") || name_equals(name, "c2")) { *buttons |= kCDown; }
        else if (name_equals(name, "cleft") || name_equals(name, "c3")) { *buttons |= kCLeft; }
        else if (name_equals(name, "cright") || name_equals(name, "c4")) { *buttons |= kCRight; }
        else if (name_equals(name, "sl") || name_equals(name, "stickleft")) { *stick_x -= 1.0f; }
        else if (name_equals(name, "sr") || name_equals(name, "stickright")) { *stick_x += 1.0f; }
        else if (name_equals(name, "su") || name_equals(name, "stickup")) { *stick_y += 1.0f; }
        else if (name_equals(name, "sd") || name_equals(name, "stickdown")) { *stick_y -= 1.0f; }
        if (plus == std::string::npos) {
            break;
        }
        begin = plus + 1;
    }
}

void load_input_script() {
    if (g_input_script_loaded) {
        return;
    }
    g_input_script_loaded = true;
    const char* env = std::getenv("SCARS_INPUT_SCRIPT");
    std::string script_text;
    if (env != nullptr && env[0] != '\0') {
        script_text = env;
    }
#ifdef __SWITCH__
    else {
        // Deterministic runs on the console/emulator cannot set environment
        // variables from the launcher; read the same script syntax from a file.
        std::ifstream script_file("sdmc:/switch/scars/input-script.txt");
        if (script_file) {
            std::string line;
            while (std::getline(script_file, line)) {
                if (!line.empty() && line[0] != '#') {
                    if (!script_text.empty()) {
                        script_text += ',';
                    }
                    script_text += line;
                }
            }
        }
    }
#endif
    if (script_text.empty()) {
        return;
    }
    std::string rest = script_text;
    while (!rest.empty()) {
        const size_t comma = rest.find(',');
        const std::string entry = rest.substr(0, comma);
        rest = comma == std::string::npos ? std::string{} : rest.substr(comma + 1);

        const size_t first = entry.find(':');
        const size_t second = first == std::string::npos ? std::string::npos : entry.find(':', first + 1);
        if (first == std::string::npos || second == std::string::npos) {
            logf("input script: ignoring malformed entry '%s'", entry.c_str());
            continue;
        }

        InputPulse pulse;
        parse_controls(entry.substr(first + 1, second - first - 1), &pulse.buttons, &pulse.stick_x, &pulse.stick_y);
        pulse.hold = std::strtoull(entry.c_str() + second + 1, nullptr, 10);
        if (pulse.hold == 0) {
            pulse.hold = 1;
        }

        const std::string range = entry.substr(0, first);
        const size_t slash = range.find('/');
        const size_t dash = range.find('-');
        if (dash != std::string::npos) {
            pulse.start = std::strtoull(range.c_str(), nullptr, 10);
            pulse.end = std::strtoull(range.c_str() + dash + 1, nullptr, 10);
        } else {
            pulse.start = std::strtoull(range.c_str(), nullptr, 10);
            pulse.end = pulse.start;
        }
        if (slash != std::string::npos) {
            pulse.period = std::strtoull(range.c_str() + slash + 1, nullptr, 10);
        }

        if (pulse.buttons == 0 && pulse.stick_x == 0.0f && pulse.stick_y == 0.0f) {
            logf("input script: entry '%s' has no known controls", entry.c_str());
            continue;
        }
        logf("input script: %llu..%llu/%llu buttons=0x%04X stick=(%.2f,%.2f) hold=%llu",
             (unsigned long long)pulse.start, (unsigned long long)pulse.end,
             (unsigned long long)pulse.period, pulse.buttons, pulse.stick_x, pulse.stick_y,
             (unsigned long long)pulse.hold);
        g_input_script.push_back(pulse);
    }
}

void apply_input_script(uint16_t* buttons, float* x, float* y) {
    if (!g_input_script_loaded) {
        load_input_script();
    }
    const uint64_t frame = scars_vi_count();
    float stick_x = 0.0f;
    float stick_y = 0.0f;
    bool any_stick = false;
    for (InputPulse& pulse : g_input_script) {
        bool active = false;
        if (pulse.period == 0) {
            active = frame >= pulse.start && frame < pulse.start + pulse.hold;
        } else {
            active = frame >= pulse.start && frame <= pulse.end &&
                     ((frame - pulse.start) % pulse.period) < pulse.hold;
        }
        if (active) {
            *buttons |= pulse.buttons;
            if (pulse.stick_x != 0.0f || pulse.stick_y != 0.0f) {
                stick_x += pulse.stick_x;
                stick_y += pulse.stick_y;
                any_stick = true;
            }
        }
        if (active && !pulse.was_active) {
            logf("input script: frame %llu press 0x%04X stick=(%.2f,%.2f)",
                 (unsigned long long)frame, pulse.buttons, pulse.stick_x, pulse.stick_y);
        }
        pulse.was_active = active;
    }
    if (any_stick) {
        *x = (std::max)(-1.0f, (std::min)(1.0f, stick_x));
        *y = (std::max)(-1.0f, (std::min)(1.0f, stick_y));
    }
}

void open_controller(int index) {
    if (g_controllers[index] != nullptr) {
        return;
    }
    if (SDL_IsGameController(index)) {
        g_controllers[index] = SDL_GameControllerOpen(index);
        if (g_controllers[index] != nullptr) {
            logf("controller %d: %s", index, SDL_GameControllerName(g_controllers[index]));
        }
    }
}

void open_available_controllers() {
#ifdef __SWITCH__
    // libnx's pad API owns controller input; SDL's Switch joystick driver is
    // tied to its video subsystem, which this target does not initialise.
    return;
#endif
    for (int i = 0; i < 4; i++) {
        open_controller(i);
    }
}

} // namespace

VideoMode sdl_video_mode() {
    static const VideoMode mode = [] {
        VideoMode value;
        value.width = env_int("SCARS_WINDOW_WIDTH", 1920);
        value.height = env_int("SCARS_WINDOW_HEIGHT", 1080);
        value.fullscreen = env_flag("SCARS_FULLSCREEN");
        return value;
    }();
    return mode;
}

bool sdl_init() {
#ifdef __SWITCH__
    if (SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0) {
        logf("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    // libnx pad API: always available, unlike SDL's controller mapping.
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    g_pad_ready = true;
#else
#ifdef _WIN32
    // Ask for physical pixels. Without this Windows scales the window bitmap,
    // and a 1920x1080 request would be captured at the desktop scale (e.g.
    // 2880x1620). This keeps the swapchain exactly the requested size.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        logf("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
#endif

    // Allow the process to keep running when the window is closed; the game
    // quits through ultramodern, not by terminating on SDL_QUIT alone.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    open_available_controllers();
    logf("SDL %d.%d.%d ready", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL);
    return true;
}

void sdl_shutdown() {
    for (SDL_GameController*& controller : g_controllers) {
        if (controller != nullptr) {
            SDL_GameControllerClose(controller);
            controller = nullptr;
        }
    }
    if (g_window != nullptr) {
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
    }
    SDL_Quit();
}

ultramodern::renderer::WindowHandle sdl_create_window(void* gfx_data) {
    (void) gfx_data;
#ifdef __SWITCH__
    // ultramodern only needs a non-null handle to select the "window provided"
    // path; the RT64 window TU ignores it and presents into nwindowGetDefault.
    logf("window: no desktop SDL window; RT64 will use the VI window");
    return reinterpret_cast<SDL_Window*>(static_cast<uintptr_t>(1));
#endif
    if (g_window == nullptr) {
        const VideoMode mode = sdl_video_mode();
        // 16:9 at 1080p by default; RT64 expands the viewport to this window
        // (see configure_video), so the 4:3 source is not stretched.
        Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
        if (mode.fullscreen) {
            flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
        }
        g_window = SDL_CreateWindow("S.C.A.R.S (recompiled)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    mode.width, mode.height, flags);
        if (g_window == nullptr) {
            logf("SDL_CreateWindow failed: %s", SDL_GetError());
            return {};
        }
        int pixels_w = mode.width;
        int pixels_h = mode.height;
#if !defined(__SWITCH__) && SDL_VERSION_ATLEAST(2, 26, 0)
        SDL_GetWindowSizeInPixels(g_window, &pixels_w, &pixels_h);
#endif
        logf("window created (%dx%d %s, pixels %dx%d), SDL window id %u", mode.width, mode.height,
             mode.fullscreen ? "fullscreen desktop" : "windowed", pixels_w, pixels_h,
             SDL_GetWindowID(g_window));
    }

    ultramodern::renderer::WindowHandle handle{};
#ifdef _WIN32
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(g_window, &info) == SDL_TRUE) {
        handle.window = info.info.win.window;
    } else {
        logf("SDL_GetWindowWMInfo failed: %s", SDL_GetError());
    }
    // RT64 filters window messages for the thread that owns the window.
    handle.thread_id = GetCurrentThreadId();
#else
    handle = g_window;
#endif
    return handle;
}

void sdl_pump_events(void* gfx_data) {
    (void) gfx_data;
#ifdef __SWITCH__
    switch_platform::refresh();
#endif
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
        switch (event.type) {
        case SDL_QUIT:
            // Closing the window ends the process. ultramodern has no public
            // "quit" that also unwinds the guest, so exiting here is honest.
            logf("SDL_QUIT received (window closed); exiting");
            sdl_shutdown();
            std::exit(0);
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_CLOSE || event.window.event == SDL_WINDOWEVENT_SHOWN ||
                event.window.event == SDL_WINDOWEVENT_HIDDEN || event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                logf("window event %d on window %u", static_cast<int>(event.window.event), event.window.windowID);
            }
            break;
        case SDL_CONTROLLERDEVICEADDED:
            open_controller(event.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            for (SDL_GameController*& controller : g_controllers) {
                if (controller != nullptr &&
                    SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == event.cdevice.which) {
                    SDL_GameControllerClose(controller);
                    controller = nullptr;
                }
            }
            break;
        default:
            break;
        }
    }
}

SDL_Window* sdl_window() {
    return g_window;
}

bool sdl_input_poll(int controller, uint16_t* buttons, float* x, float* y) {
    if (buttons == nullptr || x == nullptr || y == nullptr || controller < 0 || controller >= 4) {
        return false;
    }

    *buttons = 0;
    *x = 0.0f;
    *y = 0.0f;

#ifdef __SWITCH__
    if (g_pad_ready && controller == 0) {
        padUpdate(&g_pad);
        const u64 held = padGetButtons(&g_pad);
        if (held & HidNpadButton_A) { *buttons |= kA; }
        if (held & HidNpadButton_B) { *buttons |= kB; }
        if (held & HidNpadButton_X) { *buttons |= kCUp; }
        if (held & HidNpadButton_Y) { *buttons |= kCLeft; }
        if (held & HidNpadButton_Plus) { *buttons |= kStart; }
        if (held & HidNpadButton_L) { *buttons |= kL; }
        if (held & HidNpadButton_R) { *buttons |= kR; }
        if (held & HidNpadButton_ZL) { *buttons |= kZ; }
        if (held & HidNpadButton_Up) { *buttons |= kUp; }
        if (held & HidNpadButton_Down) { *buttons |= kDown; }
        if (held & HidNpadButton_Left) { *buttons |= kLeft; }
        if (held & HidNpadButton_Right) { *buttons |= kRight; }

        const HidAnalogStickState left = padGetStickPos(&g_pad, 0);
        constexpr float stick_scale = 1.0f / 32767.0f;
        constexpr float deadzone = 0.20f;
        const float ax = static_cast<float>(left.x) * stick_scale;
        const float ay = static_cast<float>(left.y) * stick_scale;
        const float magnitude = std::sqrt(ax * ax + ay * ay);
        if (magnitude > deadzone) {
            const float scale = (std::min)(1.0f, (magnitude - deadzone) / (1.0f - deadzone)) / magnitude;
            *x = ax * scale;
            *y = ay * scale;
        }

        const HidAnalogStickState right = padGetStickPos(&g_pad, 1);
        const float cx = static_cast<float>(right.x) * stick_scale;
        const float cy = static_cast<float>(right.y) * stick_scale;
        if (cx < -0.5f) { *buttons |= kCLeft; }
        if (cx > 0.5f) { *buttons |= kCRight; }
        if (cy > 0.5f) { *buttons |= kCUp; }
        if (cy < -0.5f) { *buttons |= kCDown; }

        apply_input_script(buttons, x, y);
        return true;
    }
#endif

    SDL_GameController* pad = g_controllers[controller];
    if (pad != nullptr) {
        const auto pressed = [pad](SDL_GameControllerButton button) {
            return SDL_GameControllerGetButton(pad, button) != 0;
        };

        if (pressed(SDL_CONTROLLER_BUTTON_A)) { *buttons |= kA; }
        if (pressed(SDL_CONTROLLER_BUTTON_B)) { *buttons |= kB; }
        if (pressed(SDL_CONTROLLER_BUTTON_X)) { *buttons |= kB; }
        if (pressed(SDL_CONTROLLER_BUTTON_Y)) { *buttons |= kCUp; }
        if (pressed(SDL_CONTROLLER_BUTTON_START)) { *buttons |= kStart; }
        if (pressed(SDL_CONTROLLER_BUTTON_DPAD_UP)) { *buttons |= kUp; }
        if (pressed(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) { *buttons |= kDown; }
        if (pressed(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) { *buttons |= kLeft; }
        if (pressed(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) { *buttons |= kRight; }
        if (pressed(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) { *buttons |= kL; }
        if (pressed(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) { *buttons |= kR; }
        if (pressed(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) { *buttons |= kZ; }

        const float axis_x = static_cast<float>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX)) / 32767.0f;
        const float axis_y = static_cast<float>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY)) / 32767.0f;
        constexpr float deadzone = 0.20f;
        const float magnitude = std::sqrt(axis_x * axis_x + axis_y * axis_y);
        if (magnitude > deadzone) {
            const float scale = (std::min)(1.0f, (magnitude - deadzone) / (1.0f - deadzone)) / magnitude;
            *x = axis_x * scale;
            *y = -axis_y * scale;
        }

        // Right stick as the C buttons, so menus are usable without the D-pad.
        const float c_x = static_cast<float>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX)) / 32767.0f;
        const float c_y = static_cast<float>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY)) / 32767.0f;
        if (c_x < -0.5f) { *buttons |= kCLeft; }
        if (c_x > 0.5f) { *buttons |= kCRight; }
        if (c_y < -0.5f) { *buttons |= kCUp; }
        if (c_y > 0.5f) { *buttons |= kCDown; }
        return true;
    }

    // Test hook: SCARS_AUTO_CONFIRM makes port 1 pulse A once a second, so the
    // boot sequence can be driven past menus without a keyboard or focus.
    if (static const bool auto_confirm = std::getenv("SCARS_AUTO_CONFIRM") != nullptr; auto_confirm && controller == 0) {
        using clock = std::chrono::steady_clock;
        static const clock::time_point started = clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - started).count();
        if ((elapsed % 1000) < 120) {
            *buttons |= kA;
        }
        // Test hook: SCARS_AUTO_START_AT=<ms> sends one Start pulse. The title
        // screen needs Start, which the A pulse cannot provide.
        static const long long auto_start_at = [] {
            const char* value = std::getenv("SCARS_AUTO_START_AT");
            return value != nullptr ? std::atoll(value) : -1;
        }();
        if (auto_start_at >= 0 && elapsed >= auto_start_at && elapsed < auto_start_at + 200) {
            *buttons |= kStart;
        }
        // Test hook: SCARS_AUTO_START_EVERY=<ms> pulses Start repeatedly, for
        // runs that must get past a title screen whose input window is not
        // known in advance.
        static const long long auto_start_every = [] {
            const char* value = std::getenv("SCARS_AUTO_START_EVERY");
            return value != nullptr ? std::atoll(value) : -1;
        }();
        if (auto_start_every > 0 && (elapsed % auto_start_every) < 200) {
            *buttons |= kStart;
        }
    }

    if (controller != 0) {
        return false;
    }

#ifdef __SWITCH__
    // Applet controller input is serviced by libnx; without a detected pad
    // still report a connected controller with neutral input so the guest does
    // not fall back to "no controller".
    apply_input_script(buttons, x, y);
    return true;
#endif

    // Keyboard fallback for port 1.
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    if (keys == nullptr) {
        return false;
    }
    g_keyboard_claimed = true;

    if (keys[SDL_SCANCODE_Z]) { *buttons |= kA; }
    if (keys[SDL_SCANCODE_X]) { *buttons |= kB; }
    if (keys[SDL_SCANCODE_C]) { *buttons |= kZ; }
    if (keys[SDL_SCANCODE_RETURN]) { *buttons |= kStart; }
    if (keys[SDL_SCANCODE_UP]) { *buttons |= kUp; }
    if (keys[SDL_SCANCODE_DOWN]) { *buttons |= kDown; }
    if (keys[SDL_SCANCODE_LEFT]) { *buttons |= kLeft; }
    if (keys[SDL_SCANCODE_RIGHT]) { *buttons |= kRight; }
    if (keys[SDL_SCANCODE_Q]) { *buttons |= kL; }
    if (keys[SDL_SCANCODE_E]) { *buttons |= kR; }
    if (keys[SDL_SCANCODE_I]) { *buttons |= kCUp; }
    if (keys[SDL_SCANCODE_K]) { *buttons |= kCDown; }
    if (keys[SDL_SCANCODE_J]) { *buttons |= kCLeft; }
    if (keys[SDL_SCANCODE_L]) { *buttons |= kCRight; }

    // WASD is the analogue stick; arrows stay on the D-pad.
    float stick_x = 0.0f;
    float stick_y = 0.0f;
    if (keys[SDL_SCANCODE_A]) { stick_x -= 1.0f; }
    if (keys[SDL_SCANCODE_D]) { stick_x += 1.0f; }
    if (keys[SDL_SCANCODE_W]) { stick_y += 1.0f; }
    if (keys[SDL_SCANCODE_S]) { stick_y -= 1.0f; }
    *x = stick_x;
    *y = stick_y;
    apply_input_script(buttons, x, y);
    return true;
}

ultramodern::input::connected_device_info_t sdl_device_info(int controller) {
    if (controller < 0 || controller >= 4) {
        return {ultramodern::input::Device::None, ultramodern::input::Pak::None};
    }
    if (g_controllers[controller] != nullptr || controller == 0) {
        // Port 1 carries the emulated Controller Pak. The game decides "no pak"
        // from this status byte (CONT_CARD_ON), so reporting None here made the
        // file system irrelevant no matter how correct it was.
        const auto pak = guest_pak_enabled() ? ultramodern::input::Pak::ControllerPak
                                            : ultramodern::input::Pak::None;
        return {ultramodern::input::Device::Controller, pak};
    }
    return {ultramodern::input::Device::None, ultramodern::input::Pak::None};
}

} // namespace scars
