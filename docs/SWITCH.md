# Nintendo Switch target

The Switch build is the same sources as the PC build: N64Recomp corpus +
N64ModernRuntime + SDL2 + RT64. The renderer presents through the console's VI
window via **NXVK** (Mesa NVK port); desktop builds use the SDL window.

| Piece | PC | Switch |
|---|---|---|
| Toolchain | MSVC / clang | devkitA64 + libnx |
| Window | SDL2 | VI window (`nwindowGetDefault`) |
| Renderer | RT64 (D3D12/Vulkan) | RT64 (Vulkan) + NXVK |
| Vulkan loader | system | NXVK static ICD (`volkInitializeCustom`) |
| Output | `scars.exe` | `scars.nro` |
| Config/ROM | next to the exe | `sdmc:/switch/scars/` |

The port follows the reference Diddy Kong Racing rel
(`D:\Personal\C++\dkr-n64recomp`): the same RT64/plume VI changes, the
devkitPro/NXVK wiring, and a project-side replacement for
`rt64_application_window.cpp`.

## Prerequisites

1. devkitPro with `switch-dev`, `switch-sdl2`, `switch-tools`
   (`dkp-pacman -Syu --needed switch-dev switch-sdl2 switch-tools`).
2. `DEVKITPRO` set to the install prefix (`C:/devkitPro` on Windows).
3. RT64 in `thirdparty/rt64` (`powershell -File tools/fetch_rt64.ps1`). The
   Switch patch is generated against the RT64 tree this project's PC build uses
   (RT64 commit `6f1c2d9` plus the reference port's generic changes); run the
   preparation script before configuring.
4. **NXVK** installed into `${DEVKITPRO}/portlibs/switch` so
   `lib/pkgconfig/nxvk.pc`, its headers and `libnvk.a`/`libnvk_support.a`
   exist. `cmake/switch/FindNXVK.cmake` parses `nxvk.pc` as text because
   devkitPro's target pkg-config is a bash wrapper on Windows. **Keep the
   `nxvk.pc` link order** (`--whole-archive -lnvk --no-whole-archive
   --start-group -lnvk_support ... -u vk_icdGetInstanceProcAddr`). Splitting
   the flags away from the libraries leaves null dispatch entries and crashes
   in `wsi_device_init` during `vkEnumeratePhysicalDevices`.

## Preparing RT64 for Switch

```powershell
# once per RT64 checkout
powershell -ExecutionPolicy Bypass -File tools/prepare_switch_rt64.ps1
```

The script applies `patches/rt64/switch-rt64.patch` and writes
`thirdparty/rt64/.scars-switch`. It covers:

- RT64's SDL2 lookup: devkitPro's config package hard-codes `/opt/devkitpro`;
  the project module is used instead;
- `file_to_c`: RT64's shader-embedding tool must be host-native. The configure
  step builds a host copy into `build/switch/switch-host-tools` and RT64 imports
  it;
- DXC: the shader compiler is selected for the **build host** through
  `cmake/switch/HostShaders.cmake`, so a Windows host uses the bundled
  `dxc.exe` (no Linux/WSL requirement);
- Switch thread API branches and the RGBA8 VI swapchain format;
- ImGui without an SDL window (display size from the swapchain);
- nativefiledialog-extended gets a project stub (no native dialogs on Horizon);
- plume: `NWindow*` render window, `vkCreateViSurfaceNN`,
  `volkInitializeCustom(vk_icdGetInstanceProcAddr)`, VI surface capability
  handling, no present-wait timeline.

If the patch does not apply, re-fetch RT64 and re-run the script. The marker
means re-running is a no-op.

## Build

The RT64 shader step now uses the host DXC, so the build runs natively on
Windows (no WSL needed for this project).

```sh
cmake --preset switch
cmake --build --preset switch
# -> build/switch/scars.nro
```

The `.nacp` and `.nro` steps run as a POST_BUILD step of the `scars` target.
The generated corpus must already exist (`tools/generate_aot.ps1` or the
`generate-aot` target); it is architecture independent and shared with the PC
build. The recompiled audio microcode (`build/generated_rsp/aspMain.cpp`) is
compiled in when present, as on PC.

Useful configure variables:

| Variable | Meaning |
|---|---|
| `SCARS_SWITCH_NRO_TITLE` / `_AUTHOR` / `_TITLEID` | NACP fields (Eden rejects an NRO without a title id) |
| `SCARS_HOST_FILE_TO_C` | reuse a host `file_to_c` instead of rebuilding it |
| `SCARS_GENERATED_OPTFLAGS` | defaults to `-O2 -g0 -fno-strict-aliasing -fwrapv -Wno-error=implicit-function-declaration` |

## SD card layout

```
sdmc:/switch/scars/scars.nro
sdmc:/switch/scars/scars.z64        <- the Europe/PAL dump, user supplied
sdmc:/switch/scars/scars-log.txt    <- written by the runtime
sdmc:/switch/scars/headless.txt     <- optional: null renderer (see below)
sdmc:/switch/scars/input-script.txt <- optional: deterministic input
```

The runtime uses the fixed `sdmc:/switch/scars` profile and looks for
`scars.z64` beside the `.nro` (then `data/scars.z64`), so no environment
variables are needed on the console.

## Switch runtime behaviour

- **Input**: libnx pad API (`padConfigureInput`/`padUpdate`), not SDL's
  joystick driver. SDL is initialised for audio and events only; its Switch
  joystick driver is tied to the video subsystem, which this target does not
  initialise.
- **Audio**: SDL audio at the game's own rate. The runtime sets a dummy
  48000 Hz before the game reports its rate, so on Switch the device is opened
  lazily on the first queued buffer to avoid a close/reopen stall.
- **Deterministic input**: `sdmc:/switch/scars/input-script.txt` accepts the
  same syntax as `SCARS_INPUT_SCRIPT`
  (`1200-1900/60:S:10,2400-60000/60:A:50`). This is how the title/menu flow is
  driven under an emulator, which cannot set environment variables.
- **Null renderer**: create `sdmc:/switch/scars/headless.txt` to select the
  tracing renderer instead of RT64. It boots the game, audio, input and VI
  pacing without a GPU. This is required under Eden: NXVK talks to the real
  Tegra GPU through Horizon ioctls and cannot run on Eden's HLE GPU. Remove the
  file (or use a real console) for the RT64/NXVK path.
- **Dock/undock**: `nwindowSetDimensions` is applied from the VI thread when
  the applet operation mode changes (1080p docked, 720p handheld).

## Running under Eden

Eden v0.2.1 is the reference emulator used for the boot smoke test. Two
gotchas cost a long detour:

1. **Disable the GDB stub.** If `[Debugging] use_gdbstub=true` is left in
   `%APPDATA%\Eden\config\qt-config.ini`, Eden starts a stub that pauses every
   process at its entry point: the UI stays on "Launching..." and no guest
   code runs. Set it to `false` (or connect a debugger and `continue`).
2. `eden-cli.exe` on this build prints nothing (even `-v`/`-h`) and its
   frontend stays on "Launching..."; use the GUI frontend with `-g`:

```powershell
# ROM and NRO on Eden's SD card
$dest = "$env:APPDATA\Eden\sdmc\switch\scars"
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item build\switch\scars.nro $dest -Force
Copy-Item data\scars.z64        $dest -Force
Set-Content "$dest\headless.txt" "1"     # Eden cannot run NXVK; use the null renderer

& "C:\Program Files\Eden\eden.exe" -g "$dest\scars.nro"
```

Read `%APPDATA%\Eden\sdmc\switch\scars\scars-log.txt`. A healthy boot shows:

```text
[scars] validating ROM 'sdmc:/switch/scars/scars.z64' (XXH3-64 0x4C035BA764A51971)
[scars] renderer: headless trace (no GPU)
[scars] trace renderer active: jobs are logged, nothing is presented
[scars] osTvType = 0 (PAL Europe release)
[scars] guest thread start: id=1 ... id=3 ... id=4 ...
[scars] guest AI sample rate = 22050 Hz
[scars] display list #1: type=1 ucode=0x8026F5C0 ...
[scars] status: vis=N gfx=N rsp=N audio=N ai_len=... ai_done=... fb_avg=...
```

`EDEN_LOG` (`%APPDATA%\Eden\log\eden_log.txt`) is still useful: a guest fault
appears as `Core.ARM <Critical> ... ExceptionRaised` with a register dump.

## Known gaps

- **Console validation is pending.** The build and the headless Eden boot are
  verified; the RT64/NXVK road (first frame on hardware, dock/undock swapchain
  rebuild, controller mapping) has not been run on a Switch.
- **Sparse RDRAM window.** S.C.A.R.S reads hardware registers inline at
  `0xA4xxxxxx` and the KSEG1 cart alias at `0xB0000000`, i.e. RDRAM offsets
  `0x24000000` and `0x30000000`. The Switch target reserves the 800 MiB span
  with libnx `virtmemFindStack` (svcMapMemory only accepts stack-region
  destinations) and backs 32 MiB RDRAM/heap + 16 MiB MMIO + 8 MiB cart alias.
  `mmap.log` records the reservation and each region; a failure there is the
  first thing to check if the applet cannot allocate.
- **Timer thread is not detached on Switch.** devkitA64 newlib's
  `pthread_detach` blocks under Eden while the timer thread is running; the
  thread is left joinable for the process lifetime instead.
- **Audio pacing after menu transitions.** The game runs its AI audio loop
  during boot and the title/menu, but under Eden the RSP/AI task counters can
  stop advancing after a scripted Start/A transition. The device opened at
  22050 Hz and produced buffers; this needs a console run to separate emulator
  timing from a real defect.
- `eden-cli` is not usable on the current install; use `eden.exe -g`.
- Frame pacing is still the PC Phase 5 item: the runtime's VI thread runs at
  60 Hz while the game is a 50 Hz PAL title.
