# scars-n64recomp

Static recompilation of **S.C.A.R.S** (Nintendo 64) to native PC, with a
Nintendo Switch target that builds and boots. Same layout as the Tales of
Legendia PS2 recomp: engine checkouts live under `thirdparty/`, the game/runtime
code lives under `src/`, and CMake drives both.

> No game code, ROM, or generated output is tracked or distributed. You supply
> your own lawfully obtained ROM and the ELF/symbols produced locally from it.

Live status and the ordered history/roadmap:
[`n64_project_state.md`](n64_project_state.md).

## Current status (2026-11-29)

Playable on PC:

- boot, title, menus, cup select, race; **WASD** steer, **C** item, **E** jump;
- RT64 renderer through SDL2 at **1920x1080 / 16:9** by default (RT64 expand
  widescreen, window-integer-scale rendering); 4:3 and other sizes via env;
- presentation locked to **60 fps** with RT64 frame interpolation (the game
  still simulates at its own 30 Hz tick; the extra frames are lerped 3D
  transforms, so physics and timing are untouched);
- Controller Pak saving;
- deterministic input scripting and audio capture for validation;
- audio runs the **real `aspMain` microcode** (RSPRecomp, the same route DKR
  uses). The C++ HLE is a fallback only — see below.

Latest validated race run (75 s, deterministic `START`/`A` script):

| metric | value |
|---|---|
| crash / ACCESS_VIOLATION | none |
| captured | 1,623,360 frames |
| RMS | 0.0787 |
| peak | +20030 / -20970 (no clipping) |
| L/R correlation | 0.9976 |

The authentic ucode mix is near-mono for this game state. The HLE's wider
stereo is synthetic, not the hardware mix.

On **Switch** the same corpus builds into `build/switch/scars.nro` and boots
under Eden v0.2.1 (headless trace renderer: ROM, guest threads, graphics and
audio tasks, VI pacing, 22050 Hz AI audio). The RT64/NXVK path and all
console-only behaviour are still pending hardware validation; see
[`docs/SWITCH.md`](docs/SWITCH.md).

## Audio backends

| Backend | Selection | Notes |
|---|---|---|
| **Recompiled `aspMain`** (default) | no env | Real ucode via RSPRecomp; authentic pitch and reverb. |
| HLE (`audio_hle.cpp`) | `SCARS_AUDIO_HLE=1` or `SCARS_RECOMP_AUDIO=0` | Fallback only. **Known bugs:** the 0.689 pitch scale shifts the music and the 0.24 reverb return doubles it ("two audio through each other"). Do not use for listening or validation. |
| Kyujo interpreter (optional) | `SCARS_RSP_INTERPRETER=1` | Exact reference; requires a GPL build (`-DSCARS_KYUJO_RSP=ON`). |

The recompiled path recompiles the real boot-page + main IMEM image
(`tools/build_rsp_image.py` → `RSPRecomp` → `build/generated_rsp/aspMain.cpp`).
The main's handlers branch into the boot ucode's low page, so main-only
recompilation crashes at the race load; the combined image and the `0x1080`
entry base are required.

## Layout

| Path | Purpose |
|------|---------|
| `thirdparty/n64recomp` | Your N64Recomp fork (`vamidi/n64recomp`): the recompiler, RSPRecomp and shared headers |
| `thirdparty/N64ModernRuntime` | N64 runtime: `ultramodern` (libultra replacement) and `librecomp` (recomp runtime) |
| `thirdparty/kyujo_rsp` | Optional GPL RSP interpreter (exact backend) |
| `cmake/ScarsRuntime.cmake` | Wires N64ModernRuntime into the build against your fork |
| `cmake/ScarsGeneratedPayload.cmake` | Compiles and links the N64Recomp output |
| `recomp/scars.toml` | N64Recomp configuration (ROM + symbols paths, output directory) |
| `recomp/rsp/aspMain.toml` | RSPRecomp configuration for the real audio microcode |
| `tools/generate_aot.ps1` | One-shot AOT pipeline: Ghidra → n64sym → N64Recomp |
| `tools/build_rsp_image.py` | Builds the boot-page + main IMEM image for RSPRecomp |
| `tools/patch_rsp_labels.py` | Defines unreachable boot-page return labels in the generated ucode |
| `tools/ghidra` | Headless scripts that seed analysis and export the symbols TOML |
| `tools/merge_symbols.py` | Merges n64sym libultra names into the Ghidra symbol map |
| `src/runtime` | The `scars` executable (RT64, SDL, audio, input, pak) |
| `build/generated` | N64Recomp output (gitignored) |
| `build/generated_rsp` | RSPRecomp output (gitignored) |
| `docs/SWITCH.md` | Nintendo Switch target notes |

## Submodules

```sh
git clone --recurse-submodules git@github.com:vamidi/scars-n64recomp.git
# or, after a normal clone:
git submodule update --init --recursive
```

To pull newer commits of your fork later:

```sh
git submodule update --remote thirdparty/n64recomp
git add thirdparty/n64recomp
git commit -m "Update N64Recomp"
```

## Requirements

- CMake 3.24+
- Ninja
- A C++20 compiler: Clang 16+, clang-cl, or MSVC 2022+
- Git (submodules)
- For the PC window: SDL2 and RT64 (`powershell -File tools/fetch_rt64.ps1`, then
  `powershell -File tools/patch_rt64.ps1` for the frame-interpolation bounds
  guard)
- For AOT generation: Ghidra 12 (`SCARS_GHIDRA_DIR`), Python 3, and n64sym
  (auto-downloaded on first run)
- For the Switch target: devkitPro (devkitA64 + libnx), `switch-sdl2`, and NXVK;
  see [`docs/SWITCH.md`](docs/SWITCH.md)

## Build

### Windows

Run from an **x64 Native Tools Command Prompt for Visual Studio** (or after
`vcvars64.bat`):

```bat
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
```

Add `-DSCARS_KYUJO_RSP=ON` for the optional GPL exact interpreter.

Outputs land in `build/<preset>/bin`:

- `N64Recomp` — the recompiler
- `RSPRecomp` — the RSP microcode recompiler
- `scars.exe` — the game

### Linux / macOS

```sh
cmake --preset linux-x86_64-release   # or macos-arm64-release
cmake --build --preset linux-x86_64-release
```

### Nintendo Switch

See [`docs/SWITCH.md`](docs/SWITCH.md). The short version:

```sh
# once, after fetching RT64
powershell -ExecutionPolicy Bypass -File tools/prepare_switch_rt64.ps1

cmake --preset switch
cmake --build --preset switch
# -> build/switch/scars.nro
```

The build runs on Windows (host DXC); WSL is not required. Put
`scars.nro` and `scars.z64` in `sdmc:/switch/scars/`. Under Eden create
`sdmc:/switch/scars/headless.txt` (NXVK cannot run on an emulated GPU) and
disable Eden's GDB stub (`[Debugging] use_gdbstub=false`).

## Running

Put your ROM at `data/scars.z64` (or next to the executable) and run
`build/<preset>/bin/scars.exe`. Useful environment variables:

| Variable | Effect |
|---|---|
| `SCARS_USER_DIR` | Override the save/config directory |
| `SCARS_INPUT_SCRIPT` | Deterministic controller schedule, e.g. `1200-1900/60:S:10,2400-60000/60:A:50` |
| `SCARS_WINDOW_WIDTH` / `SCARS_WINDOW_HEIGHT` | Presentation size (default `1920x1080`) |
| `SCARS_FULLSCREEN=1` | Borderless fullscreen desktop instead of a window |
| `SCARS_ASPECT=original` | Keep pillarboxed 4:3 instead of the default 16:9 expand |
| `SCARS_RES_SCALE=<n>` | Exact RT64 render multiplier (default: window integer scale) |
| `SCARS_FPS=60` | Presentation rate (default `60`, fixed; `display` follows the monitor, `original` disables interpolation, `<n>` locks another rate) |
| `SCARS_MSAA=2\|4\|8` | Multisampling (default off; the integer-scale render already supersamples) |
| `SCARS_AUDIO_CAPTURE=1` | Write `audio_capture.pcm`/`.sizes` of everything queued |
| `SCARS_AUDIO_HLE=1` | HLE fallback (not recommended; see above) |
| `SCARS_RSP_INTERPRETER=1` | Kyujo exact interpreter (GPL build) |
| `SCARS_AUDIO_PACING=1` | AI submission diagnostics |

## AOT generation (static recompilation)

N64Recomp translates code from a function map: `section → functions (name,
vram, size)`. That map is metadata, not decompiled C.
`tools/generate_aot.ps1` builds it automatically from your own dump:

1. Put your dump at `data/scars.z64`.
2. Run the pipeline:

```bat
powershell -NoProfile -ExecutionPolicy Bypass -File tools/generate_aot.ps1
```

or through CMake:

```bat
cmake --build build/windows-x64-release --target generate-aot
```

What it does:

- **Ghidra headless** imports the ROM as MIPS at `0x801FF400` (so ROM `0x1000`
  maps to the linked entry `0x80200400`), seeds analysis at the entry point,
  and exports every discovered function as an N64Recomp symbols TOML.
- **n64sym** scans the ROM against its libultra signatures and names the
  runtime functions that N64Recomp replaces instead of translating.
- **merge_symbols.py** merges those names into the TOML, fixes the boot-stub
  size, and fills functions the signature scan misses.
- **N64Recomp** emits C into `build/generated`.

Current output: **848 functions → 15 `funcs_*.c` files** plus `funcs.h`,
`lookup.cpp` and `recomp_overlays.inl`.

3. Recompile the audio microcode and build with both corpora linked:

```bat
cmake --build build/windows-x64-release --target generate-rsp
cmake --preset windows-x64-release -DSCARS_LINK_GENERATED=ON
cmake --build --preset windows-x64-release
```

`generate-rsp` builds the boot-page + main image, runs RSPRecomp, and patches the
unreachable boot-page labels.

## CMake options

| Option | Default | Meaning |
|--------|---------|---------|
| `SCARS_BUILD_RECOMPILER` | `ON` | Build the tools from `thirdparty/n64recomp` |
| `SCARS_BUILD_RUNTIME` | `ON` | Build `ultramodern`, `librecomp`, and `scars` |
| `SCARS_LINK_GENERATED` | `OFF` | Compile/link the corpus in `SCARS_GENERATED_DIR` |
| `SCARS_RENDERER_SDL_RT64` | `ON` | Build the SDL2 + RT64 renderer backend |
| `SCARS_KYUJO_RSP` | `OFF` | Optional GPL Kyujo RSP interpreter (exact backend) |
| `SCARS_N64RECOMP_DIR` | `thirdparty/n64recomp` | Recompiler checkout to build |
| `SCARS_MODERN_RUNTIME_DIR` | `thirdparty/N64ModernRuntime` | Runtime checkout |
| `SCARS_GENERATED_DIR` | `build/generated` | N64Recomp output directory |
| `SCARS_SWITCH` | off | devkitA64 + libnx + NXVK target (set by the `switch` preset) |
| `SCARS_GENERATED_OPTFLAGS` | compiler-dependent | Flags for generated translation units |

## Why librecomp is compiled manually

N64ModernRuntime's `librecomp/CMakeLists.txt` always adds its *own* nested
N64Recomp checkout, which would clash with `thirdparty/n64recomp`. Instead,
`cmake/ScarsRuntime.cmake` compiles `librecomp`'s sources against the targets
from your fork. Updating N64ModernRuntime only needs a re-run of CMake; new
librecomp sources are picked up by the glob.

## Next: Nintendo Switch validation

The Switch target now builds and boots to the game loop under Eden (headless).
What remains is hardware work:

- run the RT64/NXVK build on a console: first frame, dock/undock swapchain
  rebuild, pad mapping, audio output;
- replace the 800 MiB RDRAM window with a sparse mapping (the guest MMIO
  windows force a large address range);
- confirm the audio task chain across menu transitions and races.

`D:\Personal\C++\dkr-n64recomp` remains the reference for the devkitPro/NXVK
wiring, the RT64 VI window and NRO packaging.

## Legal

This is an interoperability-oriented source project, not legal advice. It is
not affiliated with or endorsed by the S.C.A.R.S rightsholders. All trademarks
and copyrighted game material belong to their respective owners. The original
code in this repository is MIT licensed (see `LICENSE`); the submodules retain
their own licenses.

`thirdparty/kyujo_rsp` is **GPL-3.0**. Building with `SCARS_KYUJO_RSP=ON`
(the optional exact interpreter) makes the resulting binary subject to the GPL;
the default build does not include it.
