#pragma once

// Horizon-specific runtime support for the S.C.A.R.S Switch target.
//
// The console has no window manager: RT64 presents into the default VI window
// and the applet owns the display size. These helpers keep that policy out of
// the shared desktop runtime.
namespace scars::switch_platform {

// Creates sdmc:/switch/scars and applies the current docked/handheld
// resolution to the VI window. Call once before opening the log file.
void initialise();

// Once-per-second applet mode poll; sets the pending flag when the mode
// changed so the present thread can rebuild the swapchain at a safe boundary.
void refresh();

bool mode_changed();

// Applies a pending resolution change (hwindowSetDimensions).
void apply_mode();

int width();
int height();

// Logs the applet memory layout (heap/ASLR region, total/used, applet type)
// once at startup so a launch that cannot provide the 800 MiB window is
// diagnosable from scars-log.txt.
void log_memory();

} // namespace scars::switch_platform
