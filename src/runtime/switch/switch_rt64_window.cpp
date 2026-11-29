// Project-owned Horizon implementation of RT64's ApplicationWindow interface.
//
// RT64's pinned desktop implementation assumes an SDL window and a window
// manager. The console presents into the default VI window through NXVK, so
// this TU replaces src/hle/rt64_application_window.cpp (the same approach the
// Diddy Kong Racing and Android ports use).
#include "hle/rt64_application_window.h"

extern "C" {
#include <switch.h>
}

namespace RT64 {

ApplicationWindow* ApplicationWindow::HookedApplicationWindow = nullptr;

ApplicationWindow::ApplicationWindow() : listener(nullptr) {}

ApplicationWindow::~ApplicationWindow() {
    if (HookedApplicationWindow == this) {
        HookedApplicationWindow = nullptr;
    }
}

void ApplicationWindow::setup(RenderWindow window, Listener* sink, uint32_t threadId) {
    (void) window;
    (void) threadId;
    // The runtime passes the SDL window handle; on Horizon the renderer owns
    // the console's default VI window instead.
    windowHandle = static_cast<RenderWindow>(nwindowGetDefault());
    listener = sink;
    fullScreen = true;
    detectRefreshRate();
}

void ApplicationWindow::setup(const char*, Listener* sink) {
    setup(static_cast<RenderWindow>(nwindowGetDefault()), sink, 0);
}

void ApplicationWindow::setFullScreen(bool) {
    // The VI layer always covers the display; Horizon owns dock/undock.
    fullScreen = true;
}

void ApplicationWindow::makeResizable() {}

void ApplicationWindow::detectRefreshRate() {
    // Horizon presents the VI layer at 60 Hz in both docked and handheld
    // modes; the environment exposes no per-mode refresh query.
    refreshRate = 60;
}

uint32_t ApplicationWindow::getRefreshRate() const {
    return refreshRate;
}

bool ApplicationWindow::detectWindowMoved() {
    return false;
}

void ApplicationWindow::sdlCheckFilterInstallation() {
    // No SDL window manager on Horizon; input is polled by the runtime.
}

int ApplicationWindow::sdlEventFilter(void* data, SDL_Event* event) {
    auto* window = static_cast<ApplicationWindow*>(data);
    if (window != nullptr && window->listener != nullptr && window->listener->sdlEventFilter(event)) {
        return 0;
    }
    return 1;
}

} // namespace RT64
