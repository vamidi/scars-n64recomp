# S.C.A.R.S (Nintendo 64) - native static recompilation (state)

> Started 2026-11-25 (session 1). This file is the live state document.
> Append a session entry at the bottom after each work block; do not rewrite
> earlier entries when a finding is superseded - add a correction in the new
> entry, the way the PS2 project state does.
>
> Inputs (ROM, ELF, symbols, generated corpus) are local only and gitignored.
> Nothing in this file should be read as permission to redistribute them.

---

## CURRENT STATUS - updated 2026-11-25 (session 2; read this first)

> **Session 2 supersedes the table below.** Phase 0 is closed, Phase 1 boots,
> and the game reaches its steady state. Read the session 2 entry at the bottom
> for the current status, the fork changes and the next action (RT64 + SDL2).

**Goal:** boot the Europe release of S.C.A.R.S natively and render it in a
window, using static recompilation (N64Recomp) + N64ModernRuntime, the same
architecture as Zelda 64: Recompiled and the Diddy Kong Racing recomp.

**One-line status (session 1, kept for history):** the toolchain and the AOT corpus work end to end - the
game's boot image is translated to C, compiled, and linked - but nothing boots
it yet. `scars.exe` is still a scaffold: there is no renderer, no RSP
microcode, no input/audio, and the link closure of the corpus has never been
forced, so unresolved `_recomp` symbols are still undiscovered.

**What exists now**

| Milestone | Status | Evidence |
|---|---|---|
| CMake scaffold, presets, submodules | Working | MSVC 19.51 and clang-cl 22 both build |
| Function map from the ROM | Working | Ghidra headless: **841 functions**, `0x80200400..0x80288058` |
| libultra naming | Working | n64sym + merge: **296 named**, **545** remain `FUN_*` |
| AOT translation | Working | N64Recomp: 15 `funcs_*.c`, `funcs.h`, `lookup.cpp`, `recomp_overlays.inl` (~11.7 MB) |
| Corpus compiles | Working | all 16 translation units (15 `funcs_*.c` + `lookup.cpp`) compile and archive |
| Corpus link closure | **Not tested** | the archive is linked but no generated symbol is referenced |
| Runtime boot (`recomp_entrypoint`) | **Not started** | `src/runtime/main.cpp` prints a banner and returns |
| Renderer / window / VI | **Not started** | no RT64/SDL dependency yet |
| RSP microcode (graphics/audio) | **Not started** | ucode family not identified yet |
| Audio output | **Not started** | no audio callbacks |
| Input | **Not started** | no controller backend |
| Saves / Controller Pak | **Not started** | ROM imports `osPfs*`, `osMotor*` |
| Overlay support | **Unverified** | symbols map has one `.boot` section, no relocs |
| First rendered frame | **Not started** | requires the four rows above |
| Packaging / Switch target | **Not started** | PC only |

**Immediate next action:** make the linker pull the corpus (Phase 0 below).
That single change turns the remaining runtime work from guesswork into a
finite list of missing symbols.

---

## VERIFIED FACTS (do not re-derive)

### ROM

| Field | Value |
|---|---|
| Path (local) | `data/scars.z64` |
| Size | `0x800000` (8 MiB) |
| Byte order | big-endian `.z64` (`80 37 12 40`) |
| Internal name | `SCARS` |
| Manufacturer / cart / country | `N` / `CS` / `P` (PAL Europe) |
| Version | 0 |
| Entry point | `0x80200400` |
| libultra version field | `0x00001444` |
| SHA-1 | `8b4ebad8b7f50381ba2e16d0c475332837bb5780` |
| SHA-256 | `3a11dc6bd22531527a452dab24c1d9146e4bf6228f4aace1a897ad447482df8a` |
| Runtime ROM hash | **XXH3-64** `0x4C035BA764A51971` |

The runtime validates ROMs with `XXH3_64bits(rom.data(), rom.size())`
(`librecomp/src/recomp.cpp:164`), not SHA. `tools/rom_info.py` prints all of
the above from a local dump.

### Link map / memory layout

| Fact | Value |
|---|---|
| ROM -> VRAM mapping for the boot image | ROM `0x1000` -> VRAM `0x80200400` |
| Boot stub | `0x80200400..0x8020043C` (`size 0x3C`) |
| Word at `0x8020043C` | **data**, not code (`0x080F0000`); function ends at the `break` at `0x80200438` |
| First call from the entry stub | `jal 0x802011A8` |
| BSS clear loop (from the boot stub) | `0x802B6050..0x803FFF20` |
| Implied RDRAM | 4 MiB (top of BSS `0x803FFF20`); no Expansion Pak |
| Recompiled code section | `rom=0x1000`, `vram=0x80200400`, `size=0x87CBC` |
| Last discovered function | `0x80288058`, ends `0x802880BC` |
| Data after the code | fills the rest of the boot image up to `_bss_start` |

### AOT corpus

| Fact | Value |
|---|---|
| Functions | 841 |
| Named by n64sym/merge | 296 |
| Still `FUN_*` | 545 |
| Generated files | 18 (15 `funcs_*.c` + `funcs.h` + `lookup.cpp` + `recomp_overlays.inl`) |
| Generated size | ~11.7 MB |
| Sections | 1 (`.boot`), no relocations, no overlays registered |
| Known generation warning | `[Info] Indirect tail call in FUN_802757b4` (not fatal) |

Functions N64Recomp replaces rather than translates are emitted as
`<name>_recomp` with `rom_size = 0`, for example:
`osInitialize_recomp`, `osPiStartDma_recomp`, `osPfsFreeBlocks_recomp`,
`osMotorInit_recomp`, `bzero_recomp`, `sprintf_recomp`, `strlen_recomp`,
`memcpy_recomp`, `ldiv_recomp`, `__divdi3_recomp`, `__umoddi3_recomp`.
Those must exist at link time once the corpus is pulled in.

### Runtime facts / known defects

- `lookup.cpp` currently returns `get_rom_name() == ".z64"` in symbols-file
  mode. N64Recomp derives the name from `elf_path`, which is empty here
  (`src/main.cpp` around line 910). Nothing validates the name yet, but ROM
  validation/UI will show it wrong.
- `osPfs*`, `osMotor*`, `leo*` functions are present, and the ROM contains
  `Controller Pak` strings. No EEPROM/SRAM/Flash strings were found. Treat
  save type as **undetermined** until the game code is inspected.
- Graphics/audio microcode is **not identified**. n64sym's built-in signatures
  did not name a `gsp*`/`aspMain` text block, so this needs the task-structure
  path described in Phase 3.

---

## BUILD / RUN (this machine)

```bat
:: configure + build tools, runtime libraries and the scaffold
cmd /c 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --preset windows-x64-release && cmake --build --preset windows-x64-release'
```

```bat
:: regenerate the AOT corpus (Ghidra + n64sym + N64Recomp)
cmake --build build/windows-x64-release --target generate-aot

:: or run the pipeline directly
powershell -NoProfile -ExecutionPolicy Bypass -File tools/generate_aot.ps1
```

```bat
:: compile/link the generated corpus
cmake --preset windows-x64-release -DSCARS_LINK_GENERATED=ON
cmake --build --preset windows-x64-release

:: current executable (scaffold only)
build\windows-x64-release\bin\scars.exe
```

clang-cl alternative:

```bat
cmake -S . -B build/clang -G Ninja ^
  -DCMAKE_C_COMPILER="C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-cl.exe" ^
  -DCMAKE_CXX_COMPILER="C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-cl.exe" ^
  -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/clang
```

---

## NEXT STEPS (in order)

Each step states its deliverable and how to know it worked. Do not start a
later phase until the earlier acceptance line passes; if it cannot pass, record
the measurement in a new session entry and adjust the plan.

### Phase 0 - Close the link and inventory the runtime (highest priority)

**Why:** linking a static archive does not pull any object unless a symbol is
referenced. Today the corpus can hide unresolved `_recomp`/`os*` symbols, so
the true size of the runtime gap is unknown.

- [ ] **0.1 Force one reference to `recomp_entrypoint`.**
  In `src/runtime/main.cpp`, add a declaration and a reference that the
  optimizer cannot remove, for example:

  ```cpp
  extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* context);
  // keeps the archive member (and its call graph) linked in
  static void (*volatile const scars_entry_ref)(uint8_t*, recomp_context*) = &recomp_entrypoint;
  // reference it from main so the compiler cannot drop it
  (void)scars_entry_ref;
  ```

  Build with `-DSCARS_LINK_GENERATED=ON`.
  *Accept:* the build either links, or fails with a finite list of unresolved
  symbols.

- [ ] **0.2 Record and resolve every unresolved symbol.**
  Append the missing list to this file (session entry), then:
  - if N64ModernRuntime already implements it, link the owning library;
  - if it is a libultra function the runtime should provide, add a stub in a
    new `src/runtime/ultra_stubs_scars.cpp` (`extern "C" void name_recomp(...)`)
    that logs once and returns a safe value;
  - if it is game code, the symbols map is missing a function: fix the map.
  *Accept:* `scars.exe` links with the corpus pulled and no unresolved symbols.

- [ ] **0.3 Fix the ROM name in symbols mode (your fork).**
  In `thirdparty/n64recomp/src/main.cpp`, the `lookup.cpp` generator uses
  `config.elf_path.filename()`; use `config.rom_file_path.filename()` when
  `elf_path` is empty. Commit upstream in your fork, then update the submodule.
  *Accept:* `build/generated/lookup.cpp` returns `"scars.z64"`.

### Phase 1 - Boot harness

**Why:** the generated `recomp_entrypoint` must be called by a properly
initialised runtime, with a game entry that matches this ROM hash.

- [ ] **1.1 Add `src/runtime/scars_game.cpp/.h`.**
  Define and register:

  ```cpp
  recomp::GameEntry{
      .rom_hash = 0x4C035BA764A51971,
      .internal_name = "SCARS",
      .display_name = "S.C.A.R.S",
      .game_id = u8"SCARS",
      .save_type = recomp::SaveType::AllowAll, // placeholder; see 5.4
      .is_enabled = true,
      .entrypoint_address = 0x80200400,
      .entrypoint = recomp_entrypoint, // becomes the scars_entry wrapper in 1.3
  };
  ```

  Keep the hash in one named constant next to the tool that prints it.

- [ ] **1.2 Replace the scaffold `main.cpp`.**
  Call `recomp::register_config_path`, `recomp::start(cfg)` (callbacks),
  `recomp::register_game`, `recomp::select_rom` with the default
  `data/scars.z64`, then `recomp::start_game`. This is the order
  `librecomp/src/recomp.cpp` and the Zelda 64 port use; do not reorder
  `recomp::start` after `ultramodern::preinit`.
  Fill every callback in `recomp::Configuration`. For the first pass:
  - renderer/RSP callbacks: log and return safe values, abort with a clear
    message only when a real task arrives;
  - audio/input/events/error/thread callbacks: log/no-op.
  *Accept:* running `scars.exe` logs the entry point being executed, or
  reaches the first graphics call and stops with a precise message.

- [ ] **1.3 Add a trace/wrapper entry.**
  Keep the generated `recomp_entrypoint` untouched. Register
  `scars_entry` instead: it logs, then calls `recomp_entrypoint`. This gives a
  stable place for boot-step logging without regenerating the corpus.
  *Accept:* the log shows `recomp_entrypoint` start, stack setup, BSS clear,
  and the `jal 0x802011A8` target being reached.

### Phase 2 - Renderer (RT64) and window

**Why:** N64ModernRuntime requires renderer callbacks; the game cannot run
past its first VI/RDP activity without a backend.

- [ ] **2.1 Add the renderer dependency.**
  Add `thirdparty/rt64` as a submodule and wire it in CMake with
  `RT64_STATIC=TRUE`, `HLSL_CPU`, SDL window support. On Windows, use the SDL2
  prebuilt package the way `D:\Personal\C++\DK64Recomp-NX\CMakeLists.txt`
  does; on Linux/macOS use the system SDL2. Ship `SDL2.dll` (and RT64's DXC
  DLLs) next to `scars.exe` as a POST_BUILD copy.
  *Accept:* `cmake --build` produces `rt64` and `scars.exe` links it.

- [ ] **2.2 Implement `gfx_callbacks_t` and `renderer::callbacks_t`.**
  Create the RT64 application/window, map resolution scale, target framerate,
  and present. This is the analogue of ToL's `src/gfx/backends/sdlgpu`.
  *Accept:* a window opens and a (black) frame is presented; closing it exits
  cleanly.

- [ ] **2.3 Map VI behaviour.**
  Register the VI/retrace callbacks and confirm `recomp::start` reaches the
  first `osViSwapBuffer` in generated code.
  *Accept:* the first VI swap is logged with a non-zero framebuffer address.

### Phase 3 - RSP microcode (graphics and audio)

**Why:** display lists and audio are RSP tasks. Without recompiled microcode
the renderer gets no RDP work and audio produces no samples.

- [ ] **3.1 Identify the graphics ucode.**
  With Ghidra, find the first `osSpTaskLoad`/`osSpTaskStartGo` call site and
  dump the `OSTask.ucode` pointer plus the PI DMA that populates it. Resolve
  the ROM offset of the ucode text/data. Record the family (F3DEX2,
  F3DZEX2, S2DEX2, custom) and its `ucode_data`.
  *Accept:* a table entry in this file: ucode text ROM offset, RDRAM address,
  size, family.

- [ ] **3.2 Recompile the graphics ucode.**
  Add an RSPRecomp config under `recomp/rsp/`, generate the C, compile it into
  the runtime, and wire `recomp::rsp::callbacks_t` and the `ultramodern` RSP
  dispatch. Route task submission through the generated ucode, not a stub.
  *Accept:* the first display-list task completes and RT64 receives RDP
  commands (log the first command word).

- [ ] **3.3 Identify and recompile the audio ucode.**
  Repeat 3.1/3.2 for the audio task and connect `audio_callbacks_t` to an SDL
  audio queue (48 kHz stereo is the usual N64 default; confirm the AI
  frequency the game sets).
  *Accept:* the audio callback receives non-zero sample counts.

### Phase 4 - Boot to the first frame

- [ ] **4.1 Capture a reference boot from an N64 emulator.**
  Use a debugger-capable emulator (mupen64plus with debugger, ares, or
  Project64 + debugger) and record, with timestamps:
  entry `0x80200400`, first PI DMA, `osInitialize`, first SP task, first VI
  swap, first controller read, first display list pointer, first RDP command.
  *Accept:* a milestone table in this file, from the emulator, not inferred.

- [ ] **4.2 Diff the port against the reference, one milestone at a time.**
  Add a `SCARS_TRACE=1` log line for each reference milestone. Fix the first
  divergence only; do not chase later ones. Use
  `src/runtime/scars_overrides.cpp` for per-address corrections, following the
  pattern of ToL's `tol_overrides.cpp`.
  *Accept:* the port reaches the same first divergence-free milestone chain.

- [ ] **4.3 Reach the first rendered frame.**
  Define "first frame" as a non-black image read from the presented buffer,
  not merely a VI swap. Save it under `logs/` for evidence.
  *Accept:* a screenshot with non-black pixels and a documented input path
  (attract mode, logo, or menu).

### Phase 5 - Correctness and completeness (required for "fully working")

- [ ] **5.1 Overlay audit.**
  Search every `osPiStartDma`/`__osPiRawStartDma` call site for destinations in
  executable ranges, and every `LOOKUP_FUNC` in the corpus. If the game loads
  code overlays, add the sections and relocations to the symbols TOML and
  register them (`recomp_overlays.inl` already has the table shape). If it
  does not, record that as a verified fact.
  *Accept:* a written answer ("no overlays" or the list of sections) backed by
  call sites, plus a successful overlay load if they exist.

- [ ] **5.2 Function-boundary audit.**
  The map is Ghidra-only. Add `tools/verify_symbols.py` that, for every
  function:
  - disassembles the last word and requires a terminator (`jr ra`, `j`, `b`,
    `break`) or a known fallthrough target;
  - checks that every `jal`/`j` target inside the section is a function start;
  - reports functions whose body overlaps another or whose start is not
    word-aligned/interior to another.
  *Accept:* a report with zero unexplained violations, or an allow-list of
  known interior entries documented here.

- [ ] **5.3 Interior-entry handling.**
  Any `jal` to an address that is not a function start is either a tail call
  or an interior entry. N64Recomp will emit the wrong dispatch row for the
  latter (the exact class that cost the ToL project many sessions). Add the
  address to the symbols map as its own function, or add an override in
  `scars_overrides.cpp`.
  *Accept:* every `jal` target resolves to a function start or a documented
  override.

- [ ] **5.4 Determine and implement the save type.**
  Inspect calls to `osEeprom*`, `osSram*`, `osFlash*`, and `osPfs*`. The ROM
  imports Controller Pak (`osPfs*`) and rumble (`osMotor*`) functions and
  contains `Controller Pak` strings; cartridge save type is still unproven.
  Set `GameEntry.save_type` accordingly and implement the memory-card path /
  rumble if required.
  *Accept:* saving and loading a game does not hang, and the save file format
  matches what the game expects.

- [ ] **5.5 Data symbols (mod/hook support).**
  n64sym found more than 400 data/interior symbols (`osTvType`,
  `__OSGlobalIntMask`, `gu*` tables, etc.). Export the data symbols into a
  side table so future hooks and mods can name globals. This is not needed to
  boot but is needed for the modding layer.
  *Accept:* a `build/symbols/scars.datasyms.toml` consumed by the hook layer.

- [ ] **5.6 Input, audio mix, and timing.**
  Controller mapping, deadzone, rumble, audio buffering, frame pacing. Use the
  emulator reference for VI cadence.
  *Accept:* the game is playable at the intended 50 Hz PAL cadence with
  working controls and audio.

- [ ] **5.7 Packaging and Switch target.**
  Version stamping, license notices, runtime DLL staging, and the libnx build
  (the repo README already promises PC + Switch).
  *Accept:* a clean release folder runs on a machine with no toolchain.

---

## DEFINITION OF DONE

"Fully working" means all of the following, in this order:

- the game boots through the logos to the title/menu;
- a race starts and renders at the PAL cadence;
- controls, audio, and saves/Controller Pak work;
- the link has no unresolved `_recomp`/`os*` symbols;
- the overlay and function-boundary audits are clean or their exceptions are
  documented here;
- a release build runs from a clean folder on a machine with no toolchain.

---

## OPEN QUESTIONS

1. Does S.C.A.R.S load code overlays at runtime? (Phase 5.1)
2. Which graphics microcode does it use, and where is its text in ROM?
   (Phase 3.1)
3. Which audio microcode, and what AI frequency does the game select?
   (Phase 3.3)
4. Cartridge save type: EEPROM, SRAM, FlashRAM, Controller Pak, or none?
   (Phase 5.4)
5. Does the game use an Expansion Pak? BSS tops out at `0x803FFF20`, which
   implies 4 MiB; confirm by looking for `osGetMemSize` users and any 8 MiB
   allocations.
6. Are there merged/split function boundaries in the game code (not just
   libultra) that will cause interior-entry bugs? (Phase 5.2/5.3)

---

## TRAPS LEARNED (do not repeat)

- **Ghidra project paths cannot contain `+`.** The repo lives under
  `D:\Personal\C++\...`, so `generate_aot.ps1` puts the Ghidra project in
  `%TEMP%\scars-ghidra`. Do not "simplify" that path into the repo.
- **Ghidra needs a seed before analysis.** `ScarsSeed.java` runs as a
  `-preScript`; the post script exports. Without the seed, function discovery
  starts from nothing.
- **The entry function is not 0x40 bytes.** `0x8020043C` is data. The merge
  step clamps it to `0x3C`; if you hand-edit the TOML and lose that, N64Recomp
  fails with `Unhandled branch ... to 0x803C0000`.
- **n64sym v0.9a does not accept `-f splat`.** Use `-f default` and parse
  `ADDRESS NAME` lines (`tools/merge_symbols.py` does).
- **Never use a raw Ghidra export directly.** Without the n64sym merge,
  N64Recomp hits `cache` (0x80274FB0/0x80275110) and `mfc0`/`mtc0` in the
  libultra cache/interrupt/TLB functions. Those functions must be named so
  N64Recomp replaces them. `tools/merge_symbols.py` also carries two manual
  names n64sym misses: `osUnmapTLBAll` (0x802750C0) and
  `osWritebackDCacheAll` (0x80275110).
- **The symbols TOML is generated output.** Fix naming/sizes in
  `tools/merge_symbols.py` (or the Ghidra exporter), not by editing it.
  Regeneration overwrites it.
- **MSVC rejects upstream's `-Wno-unused-parameter`** in `ultramodern`.
  `cmake/ScarsRuntime.cmake` strips it for cl.exe only.
- **`recompile` != `generate-aot`.** `recompile` runs N64Recomp against the
  existing symbols TOML. `generate-aot` runs Ghidra + n64sym + N64Recomp.
- **The runtime ROM hash is XXH3-64 over the whole file.** Do not use SHA for
  `GameEntry.rom_hash`.
- **The corpus is not pulled by the linker until referenced.** A green build
  today does not mean the runtime symbols exist. See Phase 0.1.
- **Licensing:** N64ModernRuntime carries GPL-3.0. A distributed binary that
  links it must comply with that license; the original code in this
  repository is MIT.

---

## SESSION LOG

### Session 1 - 2026-11-25 - scaffold, AOT pipeline, first corpus

Done:

- Mirrored the ToL layout: `thirdparty/n64recomp` (fork) and
  `thirdparty/N64ModernRuntime`; CMake presets; `scars` runtime scaffold.
- Implemented the AOT pipeline (`tools/generate_aot.ps1`,
  `tools/ghidra/ScarsSeed.java`, `tools/ghidra/ScarsExportSymbols.java`,
  `tools/merge_symbols.py`).
- Ran it on the local Europe dump: 841 functions, 296 named, 15 `funcs_*.c`.
- Fixed the pipeline failures: entry size 0x3C, cache functions must be named,
  `osUnmapTLBAll`/`osWritebackDCacheAll` manual names, MSVC flag stripping.
- Verified the corpus compiles and links into `scars.exe` with MSVC and
  clang-cl.
- Added `tools/rom_info.py`; recorded the ROM hashes and memory layout above.

Measured / decided:

- ROM hash for `GameEntry` is XXH3-64 `0x4C035BA764A51971`.
- Boot image maps ROM `0x1000` to `0x80200400`; BSS starts `0x802B6050`.
- `lookup.cpp` `get_rom_name()` is wrong in symbols mode (`.z64`).
- The corpus is not yet link-closed; no runtime boot attempted.

Next session starts at Phase 0.1.

---

### Session 2 - 2026-11-25 - Phase 0 closed, Phase 1 boots (first full boot)

Status: **Phase 0 done, Phase 1 done.** `scars.exe` (Windows, MSVC, RelWithDebInfo)
validates the ROM, boots the generated entry point, and the game reaches its
steady state: four guest threads, VI retraces swapping between two framebuffers
(`origin 0x001B5188` / `0x001DA988`, `width 0x140`), F3DEX2 graphics tasks and AI
audio tasks every frame. Nothing is rendered and nothing is audible: the RSP
callbacks are still a tracing stub that reports every task as finished.

#### What Phase 0 cost, and why

**0.1 Forced reference - 22 unresolved symbols.** Forcing `recomp_entrypoint`
produced exactly the finite list the plan predicted (all libultra internals that
`n64recomp`'s `ignored_funcs` drops and N64ModernRuntime does not implement):
`osDpGetCounters`, `osPfsIsPlug`, `__osPopThread`, `__osEnqueueThread`,
`__osPfsSelectBank`, `__osContRamRead`, `__osContRamWrite`, `__osCheckId`,
`__osPfsRWInode`, `__osSiGetAccess`, `__osSiRelAccess`, `__osCheckPackId`,
`__osPfsRequestOneChannel`, `__osSiRawStartDma`, `__osPfsGetOneChannelData`,
`__osLeoAbnormalResume`, `__osViGetCurrentContext`, `__osViSwapContext`,
`__osTimerInterrupt`, `__osPackRequestData`, `__osContGetInitData`,
`__osSiCreateAccessQueue`.

They now live in `src/runtime/ultra_stubs_scars.cpp`, split three ways:
- exact runtime equivalents: `__osPopThread`/`__osEnqueueThread` forward to
  `ultramodern::thread_queue_pop/insert`;
- state the runtime already owns: `__osContGetInitData` calls the public
  `osContInit`, so the real device table is used;
- hardware the runtime does not emulate (Controller Pak, 64DD LEO, raw SI DMA,
  DP counters): return the caller's error code (`PFS_ERR_NOPACK`) or zero, log
  once, so a trace shows if the path is reached. VI/timer/SI-access internals are
  no-ops because the guest VI manager is never started.

**0.2 also exposed a real duplicate-symbol bug**: `__divdi3`, `__udivdi3` and
`__umoddi3` were in `renamed_funcs` (translated *and* renamed), while
`librecomp/src/math_routines.cpp` defines the same `_recomp` names. Adding the
three to `reimplemented_funcs` in our fork resolves it the way upstream already
handles `__ull_div` and friends.

**0.3 `get_rom_name()`** now uses `rom_file_path` when `elf_path` is empty;
`lookup.cpp` returns `"scars.z64"`.

#### Phase 1 - five bugs between "entry point called" and "game runs"

Each was found with a stack, not by reading code. `tools/minidbg` (added this
session) is a minimal out-of-process debugger: fail-fast exceptions bypass every
in-process handler, and the in-process `src/runtime/crash_handler.cpp` cannot see
them.

1. **The section table was never registered.** `recomp_overlays.inl`
   defines `section_table` but nothing called `recomp::overlays::register_overlays`,
   so `init_overlays()` saw zero sections and `load_overlays()` dereferenced
   null. Fixed by `src/runtime/scars_overlays.cpp` (which also gives the linker
   the complete function table, the strongest pull on the corpus).
2. **`GameEntry::entrypoint_address` must be sign-extended.** Guest addresses are
   `(gpr)(int32_t)`; passing `0x80200400` unsigned makes `MEM_*`'s
   `- 0xFFFFFFFF80000000` wrap to a +2 GiB offset. The generated `lookup.cpp`
   casts through `int32_t` for exactly this reason. Symptom: `do_rom_read` wrote
   4 GB past RDRAM.
3. **The boot thread never terminates.** `osStartThread` on the entry-point
   thread returns in N64ModernRuntime (the terminating
   `throw thread_terminated` is commented out), so the guest boot stub continues
   into its terminal `break 1,2` -> `do_break` -> exit. Uncommented the throw;
   `wait_for_game_started` already catches it.
4. **`osTvType` must be 0 (PAL) for this ROM.** `librecomp` hardcodes 1 (NTSC).
   With NTSC the game's main thread takes its non-PAL branch and *returns
   immediately*, leaving no runnable threads. Fixed through
   `GameEntry::on_init_callback` (no submodule change).
5. **Eight translated functions touched hardware registers.** n64sym leaves
   libultra's MMIO functions unnamed, so N64Recomp translated them and the
   generated code dereferenced `0xA4xxxxxx` as RDRAM (offset ~0x24xxxxxx, inside
   the `PAGE_NOACCESS` guard). Identified by their register accesses and added to
   `tools/merge_symbols.py`: `osAiSetFrequency` (`0x8027FE40`),
   `osAiSetNextBuffer` (`0x8027FF70`), `__osAiDeviceBusy` (`0x80280010`),
   `osDpSetStatus` (`0x80280030`), `osCreatePiManager` (`0x80284A10`),
   `osCartRomInit` (`0x80284BB0`), `osContInit` (`0x80281450` - n64sym names every
   other function in continit.c but not this one, and the translated raw SI
   protocol deadlocks). All are names N64Recomp already replaces.

#### Remaining two runtime-level gaps (both handled)

- **Inline MMIO in game code.** The music driver (`FUN_80238144`) reads
  `AI_LEN (0xA4500004)` directly instead of calling `osAiGetLength`, so the value
  must be real. `src/runtime/guest_mmio.cpp` maps the register windows
  (`0xA4000000..0xA5000000` at RDRAM offset `0x24000000`, the KSEG1 cart-ROM alias
  `0xB0000000` at `0x30000000`, preloaded with the first 1 MiB of the ROM), and
  `src/runtime/guest_hw.cpp` models the AI FIFO after **Kyujo's**
  `src/ultra/hw_ai.c`: playback rate = sample rate the game selected (22050 Hz
  here), AI_LEN reads back bytes still to play, AI_STATUS bit 30 = DMA busy,
  refreshed from the VI callback and on every queued buffer.
- **All guest threads blocked at once is not a deadlock.** S.C.A.R.S parks main
  (VI), graphics (SP) and audio (AI) simultaneously. `run_next_thread_and_wait`
  threw `"No threads left to run!"`; it now waits for the next external event
  message, i.e. the CPU idles until an interrupt, which is what hardware does.

#### Verified facts added this session

| Fact | Value |
|---|---|
| Graphics ucode | **F3DEX2 family**; task `ucode=0x8026F5C0`, `ucode_data=0x802AD218`; display lists open with `DB060000` (`G_MOVEWORD`, F3DEX2 encoding), then `DB060004`, `DB060008` |
| Audio ucode | task `type=2`, `ucode=0x80271BB0`, `ucode_data=0x802ADA28`, ~1984 samples per buffer |
| AI sample rate | 22050 Hz set by the game |
| Framebuffers | two, `0x001B5188` and `0x001DA988` (VI origin), `width 0x140`, status `0x00003112` |
| Guest threads | ids 1 (boot/main), 3, and two 4s (audio + graphics); stacks `0x802B6590`, `0x802B8788`, `0x802B65D8`, `0x802BB420` |
| Controller | the game runs its own `osContInit`? **No** - after naming `0x80281450`, the runtime's `osContInit` is used |
| Save type | still undetermined; the boot reaches Controller Pak code only through the stubs |

#### Fork / tooling changes (all in this repo)

`thirdparty/n64recomp`: `lookup.cpp` ROM name; `__divdi3`/`__udivdi3`/`__umoddi3`
moved to `reimplemented_funcs`.
`thirdparty/N64ModernRuntime`: `osStartThread` termination throw restored;
`run_next_thread_and_wait` idles on external messages.
`tools/merge_symbols.py`: the eight manual names above.
New runtime files: `main.cpp` (boot harness), `scars_game.*`, `scars_overlays.cpp`,
`scars_log.*`, `crash_handler.*`, `guest_mmio.*`, `guest_hw.*`, `trace_backend.*`,
`ultra_stubs_scars.cpp`. New tool: `tools/minidbg`.

#### References adopted (user direction)

- **`D:\Personal\C++\dkr-n64recomp`** is the renderer reference for **PC and
  Switch**: RT64 as a static dependency with the SDL/Vulkan window
  (`RT64_STATIC`, `RT64_SDL_WINDOW_VULKAN`), SDL2 for the window/input, and on
  Switch **NXVK** (Mesa NVK ported to Switch) as the Vulkan driver, wired through
  `runtime-recomp/cmake/SwitchPlatform.cmake`, `cmake/switch/FindNXVK.cmake` and a
  devkitA64/libnx toolchain that keeps exceptions and RTTI enabled. It also keeps
  RT64 pristine: changes are checksum-pinned patches.
- **`D:\Personal\C++\Kyujo`** (GPL-3.0) is the hardware-behaviour reference:
  `src/ultra/hw_ai.c` (the AI model used here), `hw_regs.c` (VI/PI/MI register
  semantics), `hw_sp.c`, `src/render/f3dex2.c`, `src/rsp/rsp_cpu.c`,
  `src/render/rdp.c`, and `shell/sdl/main_sdl.c` (SDL2 shell for PC and Switch).
  Copying any of it makes the distributed binary GPL-3.0.

#### Next action

Phase 2: SDL2 window + RT64 on PC, following DKR's RT64 wiring (window handle is
already a `WindowHandle` in `recomp::Configuration`). Then Phase 3: RSPRecomp for
the F3DEX2 ucode at `0x8026F5C0` and the audio ucode at `0x80271BB0`; the
tracing renderer and `get_trace_rsp_microcode` are the two seams to replace.

---

### Session 3 - 2026-11-25 - Phase 2: PC window + RT64 renders the game

Status: **the game renders on PC.** A 960x720 SDL2 window opens, RT64 initialises
(D3D12 here, graphics API 1), and the first frames show the Ubi Soft
Entertainment boot logo. Evidence: `%TEMP%\scars-window2.png` captured with
`PrintWindow(PW_RENDERFULLCONTENT)` from the live process.

#### What was wrong with "scars.exe disappears immediately"

Double-clicking ran the exe with its own directory as the working directory, so
`data/scars.z64` was not found, the ROM error printed, and the console closed
with the process. Fixed in `main.cpp`:
- the ROM is searched next to the exe and up to five parent directories
  (`build/windows-x64-release/bin` finds the repo's `data/`), after `argv[1]` and
  `SCARS_ROM`;
- the default user directory is `<exe>/user` (Explorer's cwd is not a place to
  write saves);
- every log line is mirrored to `<exe>/scars-log.txt`, and a fatal startup error
  waits for Enter when stdin is a console.

#### Rendering stack (reference: dkr-n64recomp, as directed)

| Piece | Choice |
|---|---|
| Renderer | RT64, unmodified (MIT), `RT64_STATIC=TRUE`; wires through `cmake/ScarsRt64.cmake` |
| Window | SDL2 2.26.3 bundled with RT64's mupen64plus deps; `SDL_MAIN_HANDLED`, console subsystem, plain `main()` |
| Window owner | the `recomp::start` thread; `WindowHandle{ HWND, GetCurrentThreadId() }` is passed to RT64's `setup(thread_id)` |
| Graphics ucode | **RT64's own HLE F3DEX2 decoder** - `GBIUCode` family 7, recognised by hashing the ucode text/data in RDRAM |
| Input | SDL game controllers (ports 0-3) plus a keyboard fallback on port 1 |
| RT64 includes | the consumer must repeat RT64's directory-scope defines/includes: `HLSL_CPU`, `FFX_GCC`, `NOMINMAX`, `src/contrib/hlslpp/include`, `Unknwn.h`/`oaidl.h` before the headers |

RT64 is gitignored and fetched with `tools/fetch_rt64.ps1` (copies a local
checkout or clones upstream). `-DSCARS_RT64_DIR=` points at any checkout.

#### The two mistakes that cost the first frames

- **RT64 indexes RDRAM by physical offset.** `processDisplayLists(memory, start,
  end, isHLE)` wants `0x003314F0`, not the guest's kseg0 `0x803314F0`; passing the
  virtual address walked the decoder off into unmapped memory. Mask with
  `0x1FFFFFFF`, for `ucode`/`ucode_data` too.
- **`0x406D1388` is `MS_VC_EXCEPTION`**, raised by the display driver purely to
  name a thread. The crash handler now ignores it (as it already ignored MSVC's
  `0xE06D7363`), otherwise every run "crashed" a few seconds in.

#### Consequence for Phase 3

Graphics microcode needs **no RSP translation unit**: RT64's GBI database already
knows this game's F3DEX2, and `send_dl` passes the display list to
`Application::processDisplayLists(..., isHLE=true)`. Only the **audio** ucode
(`0x80271BB0`, task type 2) still needs RSPRecomp - or an HLE audio implementation.
The `get_trace_rsp_microcode` seam in `trace_backend.cpp` is now graphics-free but
still returns `Broke` for audio tasks, which is why the game runs without sound.

#### Next action

Switch preset: devkitA64 + libnx, RT64 with `RT64_SDL_WINDOW_VULKAN` and the NXVK
Vulkan portlib, following dkr-n64recomp's `SwitchPlatform.cmake`,
`cmake/switch/FindSDL2.cmake`, `FindNXVK.cmake` and its NRO packaging helpers.
`ultramodern`'s `renderer_context.hpp` needs a `NintendoSwitch` branch for
`WindowHandle` (SDL_Window*), since it currently only defines Windows/Linux/
Android/Apple.

---

### Session 3 (cont.) - Nintendo Switch preset

Added, using dkr-n64recomp's Switch stack as the reference:

| File | Purpose |
|---|---|
| `cmake/switch/SwitchToolchain.cmake` | devkitA64/libnx, devkitPro's `Switch.cmake`, `SCARS_SWITCH` marker, NACP fields |
| `cmake/SwitchPlatform.cmake` | exceptions + RTTI compile checks, `_GNU_SOURCE`, Switch module path, `find_package(SDL2/NXVK)` |
| `cmake/switch/FindSDL2.cmake` | switch-sdl2 from portlibs (no pkg-config execution: it is a bash wrapper on Windows) |
| `cmake/switch/FindNXVK.cmake` | parses `nxvk.pc` into an imported `nxvk::nxvk` target |
| `cmake/ScarsRt64.cmake` | Switch also defines `PLUME_SDL_VULKAN_ENABLED`/`RT64_SDL_WINDOW_VULKAN`, because RT64's own CMake only does that for `CMAKE_SYSTEM_NAME == Linux` |
| `CMakePresets.json` | `switch` configure/build presets |
| `cmake/switch/app.nacp.template` + root `CMakeLists.txt` | POST_BUILD `nacptool` + `elf2nro` produce `build/switch/scars.nro` |
| `build-switch.sh`, `docs/SWITCH.md` | build entry point and prerequisites |
| `ultramodern/renderer_context.hpp` | `__SWITCH__` added to the SDL_Window* `WindowHandle` branch (fork change) |

Verified from Windows: `cmake --preset switch` reaches the devkitA64 compiler
check, finds switch-sdl2, and stops exactly at the missing **NXVK** portlib with
the intended message. Two host facts to remember:

- **NXVK must be installed** (`${DEVKITPRO}/portlibs/switch`, `nxvk.pc` +
  headers + libvulkan). RT64 has no Vulkan driver of its own.
- **Build the NRO from Linux/WSL.** RT64 compiles shaders with DXC at build time
  and picks the DXC binary by *target* platform, so a non-Windows target wants
  `dxc-linux`; a Windows host cannot run it. dkr-n64recomp builds from WSL for
  the same reason.

---

### Session 3 (cont.) - the game goes past the boot logo

Reported: the window opened and showed the boot logo, then nothing moved.
Investigated with `minidbg --dump-every` (all-thread stacks) plus a new
`SCARS_QUEUES=<hex,...>` queue inspector on the status line.

**Diagnosis.** Every guest thread was parked on a message queue at the same
time, and the messages that would wake them were sitting in the runtime's host
queue undelivered:

- guest thread 3 (game main loop, `FUN_802118f0`) waits on the VI queue
  `0x803FF970` (`osViSetEvent`), inside `do_recv`;
- one thread waits on the SP queue `0x803C93C8` (`osSetEventMesg(4)`), which
  *already held* its message (valid=1, no waiter);
- the SI queue `0x803E3300` likewise held a message nobody consumed.

`enqueue_external_message_src` only queues host-side; the guest transfers
messages in `osRecvMesg`/`osSendMesg`. With every guest thread blocked, nothing
ran, so nothing ever transferred them - a livelock, not a deadlock in the guest
logic.

**What fixed it** (all in `ultramodern`, defensive and behaviour-preserving):

1. `thread_queue_pop` returns NULLPTR on an empty queue instead of
   dereferencing null (the pop could race with another parked thread).
2. `run_next_thread` returns when nothing is runnable instead of throwing
   `"No threads left to run!"` (which terminated the process).
3. `thread_queue_insert` is idempotent: `do_recv` re-registers on every wake-up,
   and a duplicate entry made a *running* thread get popped again later.
4. `check_running_queue`, `do_send` and `do_recv` guard their pops.

`run_next_thread_and_wait` keeps the "if nothing is runnable, wait for an event"
form (upstream threw there). A more thorough rewrite - giving the runtime an
explicit "the emulated CPU is idle" state so delivery can wake a parked thread
directly - was prototyped and reverted: it needs the guest execution model
reworked, and the defensive set above already unblocks this game.

**Verified.** 60-second run: the Ubi Soft splash gives way to the S.C.A.R.S
copyright screen, then the **LANGUAGE SELECT** menu (English/Francais/Deutsch,
"A ACCEPT") with its animated wireframe background. ~1060 audio tasks and ~1060
VI retraces in 20 s; `ai_len` reads back 2152-2200 bytes, i.e. the AI FIFO model
is pacing the music driver. Screenshots: `%TEMP%\scars-t30.png`,
`%TEMP%\scars-t55.png`, `%TEMP%\scars-now.png`.

**Still open**

- The menu waits for A. Keyboard Z is mapped to A (`sdl_frontend.cpp`), but a
  key posted to an unfocused window did not advance the menu, so input needs a
  focus check (Phase 5.6). No input is a correct reason to sit on this screen.
- Audio is silent: the audio ucode (`0x80271BB0`) is still the tracing stub, so
  the buffers are queued with whatever the CPU left in them.
- PAL pacing: VI still runs at 60 Hz for a 50 Hz title.

**New diagnostics worth keeping**

- `SCARS_QUEUES=803C93C8,803FF970,...` (hex) makes the status line dump
  `OSMesgQueue` state: valid/msgCount, waiter count and thread ids.
- `minidbg --dump-every <seconds> <exe>` prints every thread's symbolized stack
  on that interval while the process runs.

---

### Session 3 (cont.) - save type determined: Controller Pak

User input carried the game past LANGUAGE SELECT (input path verified end to end:
SDL keyboard/gamepad -> `osContGetReadData` -> game). The next screen is the save
probe:

```
NO CONTROLLER PAK IN CONTROLLER 1
  CONTINUE WITHOUT SAVE
  RETRY
(A) ACCEPT
```

**Answer to open question 4 (save type): Controller Pak.** The cartridge has no
EEPROM/SRAM/Flash path in use; the game saves to a Controller Pak in port 1 and
degrades cleanly when none is present ("CONTINUE WITHOUT SAVE").

**Why our stubs are the cause.** The game does *not* call the replaced
`osPfsInitPak` API - the corpus calls only `osPfsFindFile`, `osPfsAllocateFile`,
`osPfsDeleteFile`, `osPfsFreeBlocks`, `osPfsChecker`, `osPfsRepairId`,
`osPfsIsPlug` and `osMotorInit`. Its PFS implementation is its own translated
libultra code (`contpfs_text_0078`, `FUN_80282e10`, `FUN_802843e0`, ...), which
calls the low-level primitives this port currently stubs as "no pak":
`__osPfsSelectBank`, `__osPfsRWInode`, `__osCheckId`, `__osContRamRead/Write`,
`__osPfsRequestOneChannel`, `__osPfsGetOneChannelData`, `__osPackRequestData`,
`__osSiRawStartDma`.

**Implementation plan** (Phase 5.4): emulate the pak at the SI/Joybus layer so the
game's own PFS code works unchanged. `__osSiRawStartDma` is the single choke
point: on the CPU->PIF block copy record the 64-byte request, on the PIF->CPU copy
execute it and fill the answers, then post the SI completion message. Commands
needed (n64brew Joybus, as implemented in Kyujo's `src/ultra/hw_pif.c`):
- `0x00` info: answer `05 00 01` (standard controller, pak present);
- `0x02` read pak: 32 bytes at a 32-byte aligned address + CRC-8/0x85;
- `0x03` write pak: 32 bytes + data CRC, answered CRC;
- address checksum: XOR table over bits 15..5, 5 bits in the low byte.
The pak is 32 KiB of host-backed storage (`<user>/SCARS.pak`), which the game
formats itself with `osPfsInitPak`.
Reference: `D:\Personal\C++\Kyujo\src\ultra\hw_pif.c` (protocol, checksums, the
"commands run on the read DMA" subtlety, and the ares-compatible CRC rejection
behaviour). The game exposes `__osContAddressCrc`/`__osContDataCrc` in its own
translated code, so those CRCs must match libultra exactly.

**Interim:** "CONTINUE WITHOUT SAVE" reaches the title/menus, which is what the
next phase needs; saving stays unimplemented until the SI pak layer lands.

---

### Session 3 (cont.) - Controller Pak storage layer (caveat resolved)

**The CRC caveat is void.** `__osContAddressCrc` and `__osContDataCrc` are named in
the symbols file but the corpus has **zero call sites** for either (checked across
all 15 `funcs_*.c`). The game never computes a Joybus CRC itself: its translated
contpfs code calls the replaced primitives, so the checksum layer lives on our
side of the boundary and there is nothing to match byte-for-byte.

**What was added** (`src/runtime/guest_pak.cpp`, `guest_pak.h`):

| Symbol | Behaviour |
|---|---|
| `__osContRamRead` / `__osContRamWrite` | 32-byte block copy to/from a 32 KiB image at `<exe>/user/SCARS.pak` |
| `__osPfsSelectBank`, `__osCheckId` | succeed; the game's own code validates the header it reads |
| `__osPfsRWInode` | one 256-byte inode page; writes mirror into `minode_table` |
| `__osPackRequestData` | zero-fills the unused SI request block |
| `__osSiRawStartDma` | posts the SI completion (the storage layer answers directly) |
| `osPfsIsPlug` | reports a pak in port 1 when enabled |
| `__osPfsRequestOneChannel` / `__osPfsGetOneChannelData` | status answer `05 00 01` (pak) / `05 00 02` (none) for the probed port |

Gated by `SCARS_CONTROLLER_PAK=1` and **off by default**: with the layer enabled
the game still refuses the pak, because its next calls go to the *public* API
(`osPfsFindFile`, `osPfsAllocateFile`, `osPfsChecker`, `osPfsRepairId`), which is
still librecomp's silent `PFS_ERR_NOPACK` stub. Reporting a pak therefore turns a
clean "CONTINUE WITHOUT SAVE" into a save error, so the default keeps the previous
behaviour.

**Also fixed: the guest-scheduler stall.** Runs now survive indefinitely instead of
parking after a few seconds. `do_recv`/`do_send` drain host event messages on
every iteration of their blocking loop rather than only when a guest thread
happens to run, which was the remaining lost-wake-up window. Three consecutive
22 s runs: ~700 VI retraces and ~700 audio tasks each, no stall.

**Next for saving** (Phase 5.4): implement the public PFS API over the same image,
matching libultra's on-disk layout so the game's own contpfs code and our API agree:

- header page 0: `id`/`label`/`version`/`dir_size`/`inode_table`/`minode_table`/
  `dir_table`/`inode_start_page`, with `__osIdCheckSum`/`__osSumcalc` checksums
  (both translated in the corpus, so the game can verify what we write);
- `__OSInodePage` chain (128 two-byte entries per page) and `__OSDirEntry`
  (32 bytes: file type/number, company code, game code, ext name, game name,
  ext length, blocks used, timestamp);
- then `osPfsAllocateFile`/`FindFile`/`ReadWriteFile`/`DeleteFile`/`FileState`/
  `FreeBlocks` on top.

Until that lands, the game must be driven with "CONTINUE WITHOUT SAVE".

#### pak=1 hangs: black screen, all threads parked

Reported by the user: `SCARS_CONTROLLER_PAK=1` gives a black screen. Reproduced under
`minidbg --dump-every 8` with `SCARS_AUTO_CONFIRM=1`: the pak image is created
(`osPfsIsPlug` ran), then every guest thread parks in `do_recv` and the game stops
submitting graphics/audio work - the VI thread keeps retracing, the display shows
the cleared framebuffer.

Stacks at the hang: thread 1 in `pause_self` -> `wait_for_external_message`;
threads 3/4 in `do_recv` -> `wait_for_resumed`. All four waiting for messages that
are sitting in the host queue.

So the pak storage layer is not the failure: reporting a pak merely moves the game
onto a path that parks every thread at once, which exposes the runtime's remaining
scheduler gap (a parked thread cannot be woken by a host delivery; see the session 3
note above). With the pak reported as absent the game always keeps a thread that
polls, so it does not hit this.

**Conclusion:** keep `SCARS_CONTROLLER_PAK` off (the default) and use "CONTINUE
WITHOUT SAVE". Saving needs both, in this order:

1. the delivery fix: when `enqueue_external_message_src` targets a queue with a
   blocked thread and no guest thread is executing, wake that thread (or let the
   parked thread pump messages without breaking the one-thread-at-a-time model);
2. the public PFS API over the same image (layout notes above).

---

### Session 4 - 2026-11-26 - audio ucode: identified, recompiled, wired; ABI input still hangs

Goal was to finish the audio microcode. Progress is real but **the ucode does not
run a task yet**; it is gated behind `SCARS_RECOMP_AUDIO=1` and the default build
still uses the tracing stub, so the game behaves as before (video, no sound).

#### Identified and recompiled

The runtime task says everything needed: `type=M_AUDTASK`, `ucode=0x80271BB0`
(size `0x1000`), `ucode_data=0x802ADA28` (size `0x2C0`). With ROM 0x1000 -> VRAM
0x80200400 that is ROM `0x727B0` (text) and `0xAE628` (data). The text opens with
`addi $24,$zero,0x360` / `addi $23,$zero,0xF90` (aspMain's prologue) and the data
holds the 16-entry ABI handler table at offset 0x10:

```
0x1118 0x1470 0x11DC 0x1B38 0x1214 0x187C 0x1254 0x12D0
0x12EC 0x1328 0x140C 0x1294 0x1E24 0x138C 0x170C 0x144C
```

`recomp/rsp/aspMain.toml` + the `generate-rsp` target produce
`build/generated_rsp/aspMain.cpp` (`scarsAspMain`, 99 labels). The CMake side
compiles it when present (`SCARS_HAVE_RECOMP_ASPMAIN`), and
`get_trace_rsp_microcode` returns it for `M_AUDTASK`.

#### Three real bugs found and fixed on the way

1. **RSPRecomp address space.** Instruction addresses are link-space (0x1000+)
   while `jal/beq` immediates in this ucode are physical (0x000-0xFFF), so direct
   branch labels came out undefined. The tool already normalises *indirect*
   targets with `| 0x1000`; the same is now applied to direct targets
   (`get_branch_targets` and the per-instruction target). Plus `text_address =
   0x1000` so the 4 KiB blob covers the whole IMEM image.
2. **`osSpTaskLoad` was a no-op.** libultra converts every OSTask address to
   physical (the RSP's DMA engine is physical) on a *private* copy, and
   `osSpTaskStartGo` starts that copy (which is why it takes no argument). Doing
   it in place on the caller's struct broke the audio driver (it stopped after
   8 tasks); a private buffer at guest 0x80880000 fixes both.
3. **`recomp::rsp::run_task` copied 0xF80 bytes of ucode data** regardless of
   `ucode_data_size` (0x2C0 here), spilling into the ABI's I/O buffers at 0x360.
   It now uses the task's size, and preloads the ACMD list into DMEM 0x380
   (capped at 0xC00 so the 4 KiB ring cannot wrap over the ucode data).

After those, DMEM holds the correct handler table and the real ACMD stream
(`07000000 00000000 02000440 ...`).

#### Where it still fails

With `SCARS_RECOMP_AUDIO=1` the first audio task never returns; the SP Task
Thread sits inside `scarsAspMain` and no further audio task is submitted.

Measured facts for the next attempt:
- the dispatcher reads commands from DMEM 0x380 upwards, 8 bytes per step, with
  `r30 = data_size` (`0x1790`) as the remaining-size counter;
- the ABI input ring is therefore at most 0x380..0xF8F (`0xC10`), smaller than
  the list, so aspMain must be intended to consume it in chunks (the first
  handler, 0x1118, is the DMA-read helper) - our single 0xC00 preload is not the
  chunking the microcode expects;
- entry registers set `r24 = 0x360` (output buffer) and `r23 = 0xF90` (input end),
  which is the pair that should bound the refill logic.

Next steps, in order: decode the disarm/refill path of the 0x1064 dispatcher
against `r23`/`r24`, and check whether the ABI expects the *caller* to write the
first chunk length somewhere (e.g. DMEM 0x370 or the task yield buffer) instead
of a full preload.

The rest of the session's audio plumbing is sound and independent of that: the
ucode is compiled and selected, the task addresses are physical, and DMEM setup
matches libultra's.

#### aspMain dispatcher decoded - and why recompiling it is the wrong tool

Disassembly of the ucode text (base 0x1000, addresses are link-space) settled the
control flow:

```
0x1064  lw   r26,0x0(r29)      ; command word
0x1068  lw   r25,0x4(r29)
0x106C  srl  r1,r26,23
0x1070  andi r1,r1,0xFE       ; index = opcode*2
0x1074  addi r28,8            ; data_ptr += 8
0x1078  addi r27,-8           ; remaining -= 8
0x107C  addi r29,8            ; DMEM cursor += 8
0x1080  addi r30,-8           ; chunk remaining -= 8
0x1084  add  r2,r0,r1
0x1088  lh   r2,0x10(r2)      ; handler from the table in aspMainData
0x108C  jr   r2               ; NOTE: jump, not call - ra is not set
0x1090  nop
0x1094  break
0x1098  bgtz r30,0x1064       ; more in this chunk
0x10A0  blez r27,0x10B8       ; nothing left -> signal done
0x10A8  jal  0x1150           ; flush the output buffer
0x10B0  j    0x10D4           ; refill
0x10B8  ori  r1,0x4000 ; mtc0 SP_STATUS ; break   (Broke)
0x10D4  r2 = r28 ; r3 = r27 ; r4 = r3-0x140
0x10E0  blez r4 -> 0x10EC else r1=0x380, r3=0x140
0x10EC  r30 = r3              ; chunk size
0x10F0  jal  0x1184           ; DMA r3-1 bytes from r2 to DMEM 0x380
0x10F8  r29 = 0x380
0x10FC  jr   a1               ; returns to the dispatcher via a1 (r5)
```

Two conventions break the recompiled path, and neither is a bug in our wiring:

1. **`jr r2` without setting `ra`.** Handlers such as ACMD 0x07 (`0x12D0: nop;
   j 0x1118`) tail-jump into the DMA helper at 0x1118, which ends in `jr ra`.
   For that to resume at the dispatcher, `ra` must already be 0x1098, but nothing
   in the reachable entry path sets it (the entry sets `r5` from `mfc0 DPC_STATUS`
   and never touches `ra`). Executing the entry the way the recompiler lays it out
   therefore loops: helper -> `jr ra` -> 0x1040 -> init -> dispatch -> helper...
2. **`jr a1` in the refill.** `a1` is only set at 0x10D0 (`addi a1, ra, 0`), which
   sits *between* the `beq r0,r0` trap loop and the refill, and `0x10B0` jumps to
   0x10D4, skipping it. So the refill also depends on a register the boot
   establishes, not on anything the recompiled body computes.

In other words the microcode is written for the real RSP boot handshake (the boot
leaves `ra`/`a1` pointing at the dispatcher), and a static recompilation of the
*body* cannot reproduce it without also modelling that handshake. Feeding DMEM
0x380 directly (as tried) only dispatches an uninitialised handler; leaving it
zero dispatches handler 0, which is the DMA helper, and loops.

**Recommended way forward** (a decision, not more guessing):
- replace the recompiled aspMain with an **RSP interpreter** for the audio task -
  `D:\Personal\C++\Kyujo\src\rsp\rsp_cpu.c` is a complete RSP CPU used against real
  ucode (GPL-3.0, see the licensing note above), and it sidesteps the boot
  handshake because it executes the ROM's own instructions from the true entry;
- or write the boot shim by hand: set `ra = 0x1098` for handlers and `a1 = 0x1064`
  for the refill before entering, which means patching the generated function's
  prologue rather than the ucode;
- an HLE audio engine (decode ACMD in C) is the third option and the most work.

State: `scarsAspMain` is compiled, wired and gated behind `SCARS_RECOMP_AUDIO=1`
(default off, game unchanged). The DMEM address fixes, the private task buffer and
the RSPRecomp branch-space fix all stay - they are correct independent of this.

## Session 5 - the audio stall is a completion-message deadlock

### Reproduction
Run `scars.exe` with `SCARS_AUTO_CONFIRM=1` and no other env vars. The game boots
to the menus and then freezes at a random point inside the first second
(`rsp` sticks at 7-8 audio tasks, `ai_len=0`, display lists stop). Any
perturbation (stderr tracing, a 1-line ring buffer per event) hides it, so it is
a race, but a deterministic one once it lands.

### Evidence (in-memory ring + stall dump, see below)
Stall dump at the moment the RSP counter stopped for 120 VIs:

```
running queue:                       (empty - nothing scheduled)
SP queue      803C93C8 valid=0/1 recv_waiters=2
SI queue      803E3300 valid=1/1 recv_waiters=0
AI queue      8038D9C0 valid=1/1 recv_waiters=0
VI queue      803FF970 valid=2/2 recv_waiters=0
DP queue      803BF7F8 valid=1/1 recv_waiters=0
PRENMI        803DDBD8 valid=0/1 recv_waiters=1
```

So every completion queue is **full of messages nobody consumed**, while both
game threads wait on the SP queue, which is empty. The game cannot submit the
next task (both its threads are waiting for an SP completion), so no further
completion is produced: `rsp` sticks at 8 forever.

The same run records ~37 million failed delivery attempts (the idler retrying
undeliverable messages), i.e. 100% of a core is burned while the guest is dead.

### Root cause
Completion messages are the only thing that can wake a thread blocked in
`do_recv`. `do_send` refuses to insert into a full queue, and the runtime either
drops the message (`requeue_if_blocked == false`, the default for AI/VI/PI) or
re-queues it and retries later (default for SP/DP/timer). With queue capacity 1
and several completion sources, a completion can therefore be lost or deferred
while the thread that needs it is already blocked; the guest then waits for a
completion that will never be produced again.

Two aggravating factors:
- `pause_self` retries undeliverable messages in a tight loop with no yield, so
  a stuck guest also pegs a CPU (37M attempts in ~6 s).
- `schedule_running_thread` marks a thread QUEUED but never signals it; only
  `run_next_thread`/`resume_thread` signal. That makes the wake-up path depend
  on a third thread reaching a dispatch point.

### Fix direction (not implemented yet)
A completion is a count, not a payload: when the target queue is full, a
completion must *replace* an outstanding entry rather than be refused, so a
waiter is always woken and a queue can never wedge with unconsumed completions.
That is a semantic change to `do_send` in
`ultramodern/src/mesgqueue.cpp` (shared runtime), so it needs a decision before
implementation.

### Diagnostics now in the tree (all behind `SCARS_SCHED_TRACE` except the dump)
- `sched_record()` keeps the last 512 scheduling events in memory and prints
  them only on a stall; `SCARS_SCHED_TRACE=1` also streams them live.
- Stall detector in `trace_backend.cpp::on_vi` dumps the ring, the running
  queue, and every registered event queue (valid/msgCount/waiters) once, when
  the RSP task counter stops advancing.
- `scars_dump_running_queue()`, `scars_dump_event_queues()`,
  `scars_note_event_queue()` live in `ultramodern/src/scheduling.cpp`.

### Also fixed this session (real, committed)
- `thread_queue_pop` dereferenced null on an empty queue (crash).
- `pause_self`/`yield_self` only swapped to higher-priority threads; the idle
  loop now runs anything runnable.

### Update: the lost-wakeup window is closed, the deadlock is not

`do_recv` used to check the queue, then register as a waiter, then park. A
delivery landing between the check and the registration inserted the message
with nobody to wake. `do_recv`/`do_send` in `ultramodern/src/mesgqueue.cpp` now
share a recursive mutex for "check + register" and "insert + wake", so one side
always observes the other. That is a genuine fix and it stays.

The stall still reproduces (~2 in 10 runs). The dump is unchanged in shape:

```
running queue:                       (empty)
SP    803C93C8 valid=0/1 recv_waiters=2
SI    803E3300 valid=1/1 recv_waiters=0
AI    8038D9C0 valid=1/1 recv_waiters=0
VI    803FF970 valid=2/2 recv_waiters=0
DP    803BF7F8 valid=1/1 recv_waiters=0
```

Both game threads wait on the SP queue, which is empty, while VI/DP/AI/SI each
hold an unconsumed completion. No task is in flight, so no further SP completion
can be produced: the guest is dead.

The open question is now narrow and specific: why do two threads wait on the SP
completion queue at the same time when four other completion queues still hold
messages they would normally drain first? Either the runtime delivers a
completion to the wrong queue, or one of the two threads is waiting for a
completion belonging to the other. Next step is per-thread tracing of which
queue each thread parks on and which messages it consumes over the whole run
(the ring already records park-recv/recv with thread ids - dump it *before* the
stall, not only at the end).

### Update 2: three real bugs fixed, stall reduced to ~1 in 5

The stall dump now prints waiter thread ids and a thread table, which exposed
two more defects:

1. **`thread_queue_remove` was broken.** It re-resolved the head on every
   iteration instead of walking the links, so it could only remove the head and
   looped forever on any list whose head had a successor. A thread could
   therefore never be removed from the middle of a blocked list.
2. **Blocked-recv registrations were never cleared** when a thread was resumed
   by something other than a delivery to that queue. The dump caught the proof:
   `T4` registered on both the SP queue and the PRENMI queue at the same time -
   impossible by construction. A stale entry at the head makes the next delivery
   wake the wrong thread, and the real waiter sleeps forever. `do_recv` now
   always deregisters when the wait ends.
3. **`MessageQueueControl`'s documented defaults were never applied.**
   `requeue_enabled` started all-zero and only `set_message_queue_control()`
   wrote it, so nothing retried and a completion could be silently discarded
   while its queue was momentarily full - losing the only wake-up a blocked
   thread was waiting for. It is now initialised from the default-constructed
   control struct (sp/dp/si/timer retry; ai/vi/pi drop).

Measured effect: before these, 4 of 8 runs stalled. After, 4 of 5 runs reach
700+ audio tasks and the fifth still stops. (The machine was at 100% CPU from
unrelated processes, so treat the ratio as indicative, not precise.)

The residual stall still shows the same dump: 2 messages pending in the host
queue, `SP valid=0/1 recv_waiters=2`, and SI/AI/VI/DP each holding one
unconsumed completion.

### The architectural hole that is left
Delivery of an external message only happens when a *guest* thread runs
(`wait_for_external_message` / `dequeue_external_messages`). If the last running
guest thread parks while messages are pending, nobody delivers them, and the
message that would wake someone sits in the host queue forever. That is the
"known limitation" comment in `threads.cpp::run_next_thread_and_wait`.

Now that guest-queue mutation is under `guest_mq_mutex`, a *host* thread can
safely pump: e.g. the VI thread (always alive) draining the external queue into
the guest queues. That would make delivery independent of guest scheduling and
is the next change to make.

### Update 3: the stall is gone (host pump + guaranteed re-check)

Delivery of host-queued completions no longer depends on a guest thread running:

1. **Host pump.** `vi_thread_func` (the one thread that is always alive) now calls
   `ultramodern::dequeue_external_messages()` every retrace, so completions reach
   the guest queues even when every guest thread is parked.
2. **One lock for all guest scheduler state.** The message-queue structures and
   the thread queues now share `ultramodern::guest_state_mutex()`; the queue
   primitives take it themselves, so the host pump and guest threads can mutate
   the same state safely.
3. **Parked threads re-check.** `run_next_thread_and_wait` waits 2 ms instead of
   blocking forever, so a thread that parks still pumps and re-checks its own
   queue. Any conceivable missed wake-up is now a 2 ms delay, not a deadlock.

Measured: 14 of 14 default runs reached 573-587 audio tasks (previously ~50%
stalled), and two 20-second runs with `SCARS_AUDIO_HLE=1` reached
`vis=1080 rsp=1067 audio=1067` with real peaks (31958, 15665) - one task per VI,
no drift.

Cumulative history of this stall: check-then-park window, broken
`thread_queue_remove`, stale blocked-recv registrations, unapplied requeue
defaults, and finally delivery depending on a guest thread. Each was a separate
defect; the last one was the architectural hole.

### Update 4: audio actually reaches the speakers

Until now the port was silent even with a working engine, for two independent
reasons:

1. **No output path.** `audio_queue_samples` only counted and printed peaks;
   `audio_frames_remaining()` returned 0 and nothing ever opened a device. The
   samples stayed in memory. Added `src/runtime/audio_out.cpp`: an SDL audio
   device (48 kHz S16 stereo) plus an `SDL_AudioStream` converting from the game
   rate (48000 during boot, then 22050), wired into the three audio callbacks.
   `SDL_Init` in the frontend now requests `SDL_INIT_AUDIO`.
2. **No backpressure.** A frame is 1984 samples (~45 ms at 22050 Hz) but the game
   submitted one per VI (16.7 ms), i.e. ~2.7x realtime. On hardware the AI FIFO
   makes the driver wait. `guest_hw_audio_queued` now waits while the *device*
   queue exceeds 60 ms (bounded by a 200 ms timeout so a bad guest cannot wedge
   the SP thread). Pacing on the real device queue matters: the clock-based
   estimate reported a drained AI while the host queue was 250 ms deep.

Measured after both: 0 dropped frames over 25 s, one audio frame per ~45 ms
(`rsp=589` at `vis=1440`), device open at 48 kHz, no crashes. HLE audio is now
the default; `SCARS_AUDIO_HLE=0` selects the silent tracing stub.

### Update 5: the "choppy / weird pitch" is hard clipping, not a pitch error

Measured, not guessed:

- **Tempo is correct.** Beat period 2.090 s in both the port and a reference
  recording, identical to the sample.
- **Pitch is essentially correct.** Measuring how far spectral peaks sit from
  the semitone grid gives +13 cents (A440), i.e. in tune, not transposed. The
  earlier "1.46x too high" reading came from a spectral *centroid* comparison
  against a reference clip that later turned out to be a different passage
  (rhythm envelope correlation 0.246), so it was invalid. The speculative
  pitch scale (0.689) was reverted; `SCARS_AUDIO_HLE_PITCH_SCALE` stays as an
  override.
- **16% of frames were garbage**: 64 of 80 frames had zero discontinuity
  outliers, a handful had 100-400. Correlating captured frames with per-task
  logs (`SCARS_AUDIO_HLE_DEBUG=1`, which prints command count, unknown-opcode
  count and the opcode sequence) showed 0 unknown opcodes in 274 tasks - no
  command desync - and every bad frame peaked at 32767/30000+. They are
  **hard-clipped**, not corrupt.
- **The clipping is the reverb return.** POLEF is stubbed, so the aux send is
  mixed back unfiltered and unattenuated. Measured over ~220 frames:

  | aux return | clipped frames | median peak | p90 |
  |---|---|---|---|
  | 1.0 (raw) | 12.3% | 27628 | - |
  | 0.5 | 0% | 15358 | 21133 |
  | 0.25 | 0% | 9652 | 13970 |
  | 0 (dry only) | 0% | 6020 | - |

  Default is now 0.5 (`SCARS_AUDIO_HLE_AUX_GAIN` overrides). Verified after the
  change: 269 frames, 0 clipped, median peak 16270, p90 22763.

Still open: POLEF itself (real 1-pole reverb), SETVOL ramping, ADPCM loop
points. Implementing POLEF properly would let the return go back to full level
without clipping.

Tooling added for this: `SCARS_AUDIO_CAPTURE=1` writes the exact PCM plus
per-frame sizes; `SCARS_AUDIO_HLE_DEBUG=1` logs each task's opcode sequence.

### Update 6: output stage and resampler aligned with the finished DKR port

Checked how the DKR port (`..\dkr-n64recomp`, `runtime-recomp/src/game/`) does
audio, and adopted the two parts that explain our symptoms:

1. **Open the device at the game's own rate.** DKR sets `desired.freq` to the
   frequency the game requested and reopens on a change. We were opening at
   48 kHz and converting with `SDL_AudioStream` (linear resampler) - an extra
   distortion stage for no benefit. `audio_out.cpp` now opens at the game rate,
   reopens on a rate change, and primes ~120 ms before unpausing (DKR's
   cushion/`SDL_PauseAudioDevice` trick), so a drain is a pause rather than a
   gap. The stream conversion is gone entirely.
2. **Resampler quality.** DKR runs the real aspMain ucode, so its voices are not
   resampled by hand. Our HLE resampler used linear interpolation, which folded
   images into the audible band: measured HF(>4 kHz)/LF of 0.496 against 0.314
   for a recording of the real game. Switched to Catmull-Rom cubic: 0.466.

Measured after both changes: device opens at 48000 then 22050 (matching the
game), playback starts after 134 ms primed, 0 queue-cap hits, RMS 1831 against
the reference's 1870 (level matches), no clipping.

The remaining HF excess is the HLE engine itself (ADPCM decode / no DAC
filtering); part of the gap may also be the reference recording's own
analogue/emulator filtering, so this is now diminishing returns rather than a
defect.

### Update 7: POLEF implemented from the ucode; pitch 0.689 confirmed by spectrum

Decoded the real POLEF handler at `0x170C` in the aspMain blob: command length 7
words, then a per-16-bytes loop that loads per-channel filter state from the DMEM
work area at `0x4C0`, does an 8-lane vector multiply-add, stores back, and
advances the output pointer by 8 stereo samples. That is a one-pole IIR per
channel, which the engine had stubbed out entirely.

Implemented it as `y[n] = x[n]*(1-a) + y[n-1]*a` with unity DC gain restored, pole
0.82 by default (`SCARS_AUDIO_HLE_POLEF` overrides). The reverb return is back on
at 0.5.

Measured, with pitch scale 0.689 and POLEF on: **HF(>4 kHz)/LF = 0.312** against
**0.314** for a recording of the real game - the spectral balance now matches,
where the un-scaled pitch gave 0.466. That independently confirms the pitch scale
the ear preferred: the game's pitch word is relative to a 32 kHz font rate, so at
a 22050 AI the correct factor is 22050/32000 = 0.689.

Remaining: overall level is ~37% above the reference (RMS 2559 vs 1870), and
`SCARS_AUDIO_HLE_AUX_GAIN` is unreliable because the send gain is derived from
`vol[0x8]`, which is zero in passages that do not set it - so the same scale
produces different reverb levels depending on the music. Fixing that properly
means scaling the aux contribution rather than the gain, or taking the send level
from the POLEF command's own coefficients.

### Update 8: the output path is clean - residual noise is engine-side

Built `tools/wasapi_loopback.cpp` (WASAPI shared-mode loopback recorder, compiled
out of tree with cl.exe) and recorded the default render device for 8 s while the
game ran, then compared band energies against the exact PCM we queued in the same
window:

| band | queued PCM | device output |
|---|---|---|
| 0-300 Hz | 12.3% | 11.2% |
| 300-1000 | 20.2% | 19.2% |
| 1000-3000 | 54.7% | 55.8% |
| 3000-6000 | 10.5% | 11.7% |
| 6000-12000 | 2.2% | 2.2% |

Spectral shape matches within a percentage point, so SDL/WASAPI/the mixer add no
noise and the device rate is correct (drain test: 22071 Hz measured for a 22050
request). The noise the ear hears is in the HLE engine's own samples - ADPCM
decode, cubic resampler, and the un-implemented DAC-output filtering. That is
engine fidelity work, not an output bug; parked here deliberately.

Diagnostics kept: `SCARS_AUDIO_RATE_TEST=1` (device drain test),
`SCARS_AUDIO_CAPTURE=1` (exact queued PCM + per-frame sizes),
`SCARS_AUDIO_HLE_DEBUG=1` (per-task opcode sequence),
`tools/wasapi_loopback.cpp` (device capture).

Next: Controller Pak.

## Session 6 - Controller Pak file system implemented

The pak-enabled black screen is gone: with the scheduler fixes from session 5, the
game boots and runs with `SCARS_CONTROLLER_PAK=1` (verified 4 runs, ~240 audio
tasks each). What remained was that every public PFS call returned
`PFS_ERR_NOPACK`, so saving could never work.

Implemented in `src/runtime/guest_pfs.cpp` (the librecomp stubs in
`librecomp/src/pak.cpp` are removed - it now only carries a comment):

- osPfsInitPak, osPfsChecker, osPfsNumFiles, osPfsFreeBlocks,
  osPfsRepairId, osPfsAllocateFile, osPfsFindFile, osPfsReadWriteFile,
  osPfsDeleteFile, osPfsFileState;
- all ten run over the 32 KiB image owned by `guest_pak.cpp`, with a private
  layout that leaves the low 4 KiB looking like the real one (ID sector, inode
  tables) for the low-level `__osContRamRead/Write` paths:
  `0x1000` header ("SCPF", version, file count), `0x1010` 16 x 40-byte entries
  (company, game, name[16], ext[4], size, start, used), `0x1400` data area of
  256-byte blocks with first-fit contiguous allocation;
- allocation/delete/read-write go through `guest_pak_commit()`, so the image is
  written straight back to `SCARS.pak`;
- `guest_pak.cpp` now exposes `guest_pak_data()` / `guest_pak_commit()`.

Status: builds and the game runs with the pak present, but nothing calls the API
during boot - the game only touches the pak when the player saves. So the next
step is to reach an in-game save and check the `controller pak:` log lines
(allocate / delete / read-write) and that `SCARS.pak` grows. Until that is
verified, `SCARS_CONTROLLER_PAK` stays opt-in.

### Update 9: the reported crash was our own stall diagnostic

Windows recorded two crashes at 15:31 - an access violation at
`scars.exe+0x1f4b49` and a `0xc0000409` abort in ucrtbase. Resolving the offset
against the PDB:

```
scars_dump_running_queue(void)
thirdparty/N64ModernRuntime/ultramodern/src/threadqueue.cpp:36
```

`scars_dump_running_queue()` added an unmasked 32-bit guest pointer (0x803xxxxx)
to the RDRAM base instead of masking it into the window, so the *stall dump*
dereferenced far outside the allocation. The sibling function had already been
fixed for exactly this; this one was missed. Fixed, and the stall detector now
only arms after the first RSP task so a healthy boot no longer triggers a dump at
vis=120 (which is what made it reachable so often).

Verified: 6/6 runs, no crashes, 239 audio tasks each.

Still open (and unrelated to the pak): the game submits only 2-4 display lists
after boot, so the picture stops updating. `fb_avg` in the status line is not a
usable signal with RT64 (the RDP is HLE'd, so the N64 framebuffer in RDRAM is
never written) - it reads 0 even when RT64 is presenting correctly.

### Update 10: graphics/audio halt - root cause was the audio backpressure sleep

Thread dump at the moment graphics had stopped:

```
scars-thread-4: osAiSetNextBuffer -> audio_queue_samples -> guest_hw_audio_queued
                -> wait_for_ai_room -> sleep_for
scars-thread-3: osRecvMesg -> check_running_queue -> wait_for_resumed
```

The runtime runs exactly one guest thread at a time, so the audio backpressure
added in session 5 (sleeping until the device queue drained) **stalled the whole
emulated CPU**: the graphics thread never got to run again (3 display lists, then
nothing), and audio eventually halted too.

Root cause of needing backpressure at all: the AI completion event was fired once
per retrace in `vi_thread_func`, but hardware fires it when a buffer finishes
(~45 ms). That made the game submit a buffer every 16.7 ms while each is ~45 ms -
about 2.7x realtime.

Fixes, all in this commit:

- `guest_hw` now models the AI as a **queue of buffer end offsets** and counts one
  completion per buffer boundary (`guest_hw_ai_completions()`), with `AI_LEN`
  reported from the front buffer.
- `events.cpp` sends one AI event per completion, polled every 2 ms while waiting
  for a retrace, and ticks the model on the same poll (2 ms accuracy instead of
  one frame).
- the guest-context sleep is **gone**; nothing blocks the emulated CPU.

Measured after: no stalls across runs, framebuffer brightness (`fb_avg`) changes
on every status line (9 -> 25 -> 22 -> 13 -> 20), audio runs continuously.

Remaining, separate: the game submits exactly one audio buffer per 3 VIs
(20/s) while a buffer is 1984 samples = 45.3 ms, so it produces ~0.9x realtime;
measured throughput 19,840 frames/s against the 22,050 the device consumes, with
underruns accumulating at ~13/s. Either the HLE engine's frame is ~10% short of
what the ucode would produce (2205 samples would be 50 ms) or the game is meant
to double-buffer and does not because our AI_LEN/event timing differs. That is
the next audio item; it is audible as occasional gaps, not a halt.

### Update 11: tests 1 and 2 - the residual audio gaps are single-buffered submission

Instrumented both hypotheses (`SCARS_AUDIO_PACING=1`).

**Test 1 - is the frame short?** No. Every submission is exactly 1984 samples /
3968 bytes and the guest passes exactly those bytes to `osAiSetNextBuffer`. The
HLE engine fills what the guest asks for; nothing is under-written.

**Test 2 - does the guest double-buffer?** No. At all 60 instrumented
submissions the AI was already idle:

```
AI queue #n: +3968 bytes, buffers in flight=0, remaining=0, rate=22050
in-flight distribution: {0: 60}
```

VI deltas between submissions: 3 VIs x45, 2 VIs x13, 5 VIs x1 (average ~2.8).
So each cycle is `buffer + prep time`, and the prep time is silence. That is the
gap, not a rate mismatch.

**Rate scaling does not fix it.** Tried SCARS_AUDIO_RATE_SCALE 0.90 (device
19,845 Hz) and 0.875 (19,293 Hz) with the AI model scaled to match. Underruns
kept accumulating at every rate (5 -> 130 over ~12 s), because the queue is empty
*by design* when the guest submits - it waits for the buffer to end. The scale is
therefore left at 1.0 (correct pitch) and remains as an override.

Next step for this: trace the device queue depth over time and drive the
completion/AI_LEN from the real device queue instead of a wall clock, so the
guest submits while the previous buffer is still playing.

### Update 12: AI completion now tracks real device playback - gaps gone

`guest_hw` no longer estimates playback with a wall clock. Bytes played are
derived from the host queue:

```
played_bytes() = queued_total - (audio_out_frames_remaining() * 4)
```

so a buffer only counts as finished once the device has actually played it, and
`AI_LEN` reports what is really left. That makes the guest submit its next buffer
while the previous one is still playing - the overlap the wall-clock model could
never provide (in-flight was 0 at every submission before).

One deadlock had to be fixed with it: the output device was primed with 120 ms
before unpausing, but the guest now legitimately waits for the device to play
before submitting again, so priming could never complete. Priming is now 40 ms,
below a single 45 ms buffer.

Measured over a 32 s run (and repeated):

| | before | now |
|---|---|---|
| frames submitted | 19,840/s (0.90x) | 21,300-23,000/s (1.0x) |
| host queue depth | 44 ms, always draining | 65-190 ms, stable |
| frames dropped (cap) | - | **0** |
| underruns | climbing continuously | plateau (103) after priming |
| boots | 3 of 5 hung early | 5 of 5 booted |

Cost: ~100-190 ms of output latency, the price of the overlap. Buildup is
self-limiting (the completion only fires when the queue drains to the oldest
buffer), so it settles instead of creeping to the drop cap.

### Update 13: the save-run crash was RT64 following a bad display list

The user's save attempt crashed. Windows event log: 0xc0000005 at
`scars.exe+0x20576d`, which resolves to
`RT64::Interpreter::processDisplayLists` (`rt64_interpreter.cpp:176`, reading
`dl->w0`). The game submits display lists whose branch target resolves outside
RDRAM, so RT64 dereferences a wild pointer.

RT64 must not be modified, so the call is now guarded with `__try/__except` and a
thread-local flag that makes our *vectored* crash handler step aside while the
guard is active (otherwise the VEH terminates the process before `__except` can
recover).

Measured: 4/4 runs with 0 crashes, each skipping 0-2 bad lists:

```
RT64 faulted interpreting display list 0x003314F0 (size 0x3330); skipping this frame
RT64 faulted interpreting display list 0x00360C50 (size 0x199A8); skipping this frame
```

Those are the two boot display lists (logo/copyright), which is consistent with a
black boot screen; later menus render (`fb_avg` = 20).

Open question: why those two lists fault. Their fault address masks to a low
offset, so the likely cause is a branch into a region RT64 cannot address (e.g.
the cartridge ROM alias the runtime maps at guest 0xB0000000), not a wild game
pointer. Skipping them is safe but means those frames are not drawn.

### Update 14: the pak made the game freeze - osPfsIsPlug posted to the wrong queue

Symptom: with `SCARS_CONTROLLER_PAK=1` the game froze at `vis=120` (one status
line, nothing drawn); with the pak off it ran to `vis=960` with the framebuffer
cycling. So the *pak path* blocked the game, not the renderer.

Cause: libultra's `osPfsIsPlug(mq, pattern)` performs an SI transfer and posts the
completion to the queue it was handed. Our implementation returned the pattern but
posted nothing to that queue (it used the runtime's SI event path, which reaches a
different queue), so the caller blocked on its own queue waiting for a completion
message that never came.

Fixed: `osPfsIsPlug` now enqueues the completion to `mq` (arg 0).

Verified with the pak enabled: `fb_avg` cycles 9 -> 31 -> 15 -> 13 -> 17 -> 24 and
settles at 24, `vis=1440`, 562 audio tasks - identical to pak-off.

Note: in a 25 s run the game never called `osPfsIsPlug` or opened the pak image at
all, so it only touches the pak when the player reaches a save/options flow. The
file system itself remains unverified until a save is attempted.

### Update 15: boot deadlock after the device-truth change, and the 2 ms poll

Two regressions from the device-truth work, both fixed:

1. **AI completions were gated on `is_game_started()`.** The audio driver waits for
   its first completion before the game is "started", so gating the send on that
   flag deadlocked the boot (5/5 runs stopped after the first display list). The
   send now happens every retrace unconditionally.
2. **The 2 ms completion poll is gone.** It fought the Windows timer granularity
   (~15 ms) and dropped the retrace rate from ~55/s to ~9/s, which looked like the
   game freezing after the title. Completions are derived from the real device
   queue now, so one check per retrace is sufficient.

Verified with `SCARS_CONTROLLER_PAK=1`: 4/4 runs boot, `vis=960` in 18 s (~53
VI/s), audio tasks climbing 213 -> 364, `fb_avg` cycling 9 -> 36 -> 15 -> 13 -> 18
-> 24.

At the title the game is alive and idles on a static frame (`fb_avg` 24,
`rsp` climbing), i.e. waiting for input. `SCARS_AUTO_CONFIRM` pulses **A** once a
second, which is what drives it past that screen - so the button to press is A
(Z on the keyboard or the pad's A), not Start.

### Update 16: the pak is detected from the controller status, not the file system

Checked libultra's real `osPfsIsPlug` (`dkr-n64recomp/extern/dkr-decomp/libultra/src/io/pfsisplug.c`):

```c
if ((contData[channel].errno == 0) && ((contData[channel].status & CONT_CARD_ON) != 0))
    bits |= (1 << channel);
*pattern = bits;
```

So presence comes from the **controller status byte**, which the runtime builds in
`ultramodern/src/input.cpp:__osContGetInitData`:

```cpp
data[controller].status = device_info.connected_pak != ultramodern::input::Pak::None;
```

Our `input_device_info` always returned `Pak::None` (and `ControllerPak` was
commented out of the enum), so the controller itself always reported "no card" -
the game showed "unable to use the pak for controller 1" no matter what the PFS
layer did.

Changes:
- `input.hpp`: `ControllerPak` added to `Pak`.
- `trace_backend.cpp`: `input_device_info` returns `ControllerPak` when the pak is
  enabled.
- The pak is now present by default (`SCARS_CONTROLLER_PAK=0` disables): the game's
  "no pak" dialog path dereferences an uninitialised pointer in its own code
  (`FUN_8025838c`, crash at `0x897382`) and takes the process down, so a pak-less
  run is unstable.
- Every public PFS call now logs its return value (`pfs InitPak -> 0`, ...).

Status: the game still probes (`osPfsIsPlug` x4) and has not yet called
`osPfsInitPak`, so the message may still appear. Next step is the *raw SI* path:
the PIF response for the status request must carry `CONT_CARD_ON`, which is
separate from `__osContGetInitData`.

### Update 17: why the game saw no Controller Pak - three separate faults

Traced the whole path with logs at each layer, using the user's screenshot
("NO CONTROLLER PAK IN CONTROLLER 1") as the failing end state.

1. **The SDL input callback reported no pak.** This build wires
   `input_callbacks.get_connected_device_info` to `sdl_device_info`
   (sdl_frontend.cpp), not to `input_device_info` (trace_backend.cpp) - patching
   the latter changed nothing. `sdl_device_info` hardcoded
   `{Device::Controller, Pak::None}`, and `Pak` did not even have a
   `ControllerPak` member. libultra decides presence from the controller status
   byte (`CONT_CARD_ON`), so this alone was fatal.
   - `Pak::ControllerPak` added to `input.hpp`.
   - `sdl_device_info` now returns it when the pak is enabled; verified with
     `cont init data: port=0 device=1 pak=2 status=1`.
2. **`osPfsIsPlug` wrote the pattern through a raw pointer.** Guest memory is
   word-swapped, so `*pattern = 0x1` landed at `address^3`. Now `MEM_B(0, ...)`;
   readback verified `wrote=0x01 readback=0x01` at `0x802B8730`.
3. **The pak is present by default** (`SCARS_CONTROLLER_PAK=0` disables), because
   the game's pak-less dialog path dereferences an uninitialised pointer in its
   own code `FUN_8025838c` and crashes.

Measured after all three: a 28 s run makes **zero** `osPfsIsPlug` calls and no
"no pak" dialog; the game proceeds (`fb_avg` 9 -> 28 -> 16 -> 13 -> 17, `vis=720`).
The file API still has no calls because no save has been attempted yet.

### Update 18: the pak-path crash was our own pointer arithmetic

`osPfsIsPlug` crashed the process (`0xc0000005` in `osPfsIsPlug_recomp`,
guest_pak.cpp:299) right after "osPfsIsPlug called (call 1, pak enabled=1)".

Cause: `MEM_B(offset, reg)` expands to

```c
*(int8_t*)(rdram + ((((reg) + (offset)) ^ 3) - 0xFFFFFFFF80000000))
```

which only works when `reg` is a **sign-extended 64-bit** guest address
(`0xFFFFFFFF802B8730`). We passed a value truncated to 32 bits (`0x802B8730`), so
the subtraction underflowed and the pointer went far outside the allocation. The
same truncation is why the *earlier* version wrote the pattern to the wrong byte
while the readback looked consistent.

Fixed by doing the swap explicitly on a masked offset:

```cpp
rdram[((pattern & 0x1FFFFFFFu) ^ 3u)] = present ? 0x1 : 0x0;
```

and by rejecting pattern pointers outside the 8 MiB RDRAM window before touching
them.

Verified: 3/3 runs, **0 crashes**, `osPfsIsPlug: mq=0x803E3300
pattern=0x802B8730 -> 1`, game proceeds (`vis=960`, `fb_avg` 20/13/8).

### Update 19: the game ignores osPfsIsPlug's pattern entirely

With the write verified correct (`pattern=0x802B8730 -> 1`, masked^3 addressing),
and then with **all four port bits set (0x0F)** as an experiment, the game still
shows "NO CONTROLLER PAK IN CONTROLLER 1". So it never consumes that pattern.

Also observed in the same runs:

- `osPfsIsPlug` is called 4x, `osPfsInitPak` never.
- `__osSiRawStartDma` is never called (instrumented with direction/status/cmd).
- `cont init data` reports `pak=2 status=1` for port 0 (the runtime side is right).

So the game decides pak presence from a path that neither `osContInit` (runtime
status) nor `osPfsIsPlug` (our HLE) feeds: most likely it polls the SI registers
directly (PIF status response) - the runtime's `__osSiRawStartDma` is a stub that
only posts a completion message and fills nothing.

Next step: implement the PIF response for the controller-status command in the
SI path so `CONT_CARD_ON` is present in the response bytes, then re-test.

### Update 20: pak detection - what the game does NOT use (all ruled out by measurement)

Instrumented every candidate path in one build:

| Path | Observed |
|---|---|
| `osContInit` status | `port=0 device=1 pak=2 status=1` (correct) |
| `osContStartReadData` | called (pads work) |
| `osPfsIsPlug` | called 4x, pattern write verified, returns success |
| `__osSiRawStartDma` | never called |
| SI registers 0xA48000xx | **never written** (`SCARS_SI_WATCH=1` watch: 0 changes) |
| `osContStartQuery` / `osContGetQuery` | never called |
| `osPfsInitPak` and all other PFS calls | never called |

Pattern conventions tested: `0x01` (libultra semantics), `0x0F` (all ports), and
the inverse (`0x00` = present). The "NO CONTROLLER PAK IN CONTROLLER 1" message is
unchanged in all three, so **the game does not consume `osPfsIsPlug`'s pattern**.

Conclusion: a PIF/SI responder would not help - the game never drives the PIF. Its
"no pak" decision comes from a path not yet identified; the next step is to locate
the code that displays that message (the string is not plain ASCII in the ROM, so
it needs a code/xref pass rather than a string search).

Note: the game offers "CONTINUE WITHOUT SAVE", so this blocks saving only.

### Update 21: the pak detection condition, traced in the recompiled code

Found the caller of `osPfsIsPlug` (`FUN_80215f08`, `build/generated/funcs_1.c`)
and read the decision:

```c
*(0x80316188) = 1;              // optimistic "pak present" flag
osRecvMesg(mq, NULL, OS_MESG_BLOCK);
osPfsIsPlug(mq, sp + 0x20);     // pattern written at sp+0x20
v0 = MEM_BU(sp, 0x20) & 1;      // bit 0 = controller 1
if (v0 == 0) goto L_802163D8;   // -> *(0x80316188) = 0  (no pak)
```

So the detection condition is exactly `pattern & 1` after `osPfsIsPlug`, and the
result is mirrored into the global flag at `0x80316188` (1 = present, 0 = absent).

Our write satisfies that condition (`pattern=0x802B8730 -> 1`, verified through the
same masking the guest uses), and forcing the flag to 1 from the HLE did not
change the screen either. That means the "NO CONTROLLER PAK" screen the user sees
is **not** selected by this check - it must come from a later failure (the pak
subsystem calls `osPfsFindFile` / `osPfsAllocateFile` / `osPfsRepairId` /
`osPfsFreeBlocks` / `osPfsDeleteFile` / `__osPfsSelectBank` / `__osPfsRWInode`
elsewhere, and never `osPfsInitPak`).

Next: find the function that renders that message and what it tests; the string is
not plain ASCII in the ROM, so it needs an xref pass or a runtime dump of the
message table.

### Update 22: full call chain traced; where it stops

Traced from the main loop into the pak subsystem:

```
FUN_802012f0 (main loop)
    v0 = *(0x80316188)                    ; "pak present" flag
    if (v0 == 0) FUN_80214b88()           ; pak menu / "no pak" screen
    ...
    if (*(int16*)0x8038D850 != 0) FUN_80215f08()   ; probe
```

`FUN_80215f08`:
```c
*(0x80316188) = 1;                       ; optimistic present
osRecvMesg(mq, NULL, OS_MESG_BLOCK);
osPfsIsPlug(mq, sp + 0x20);              ; our HLE writes bit 0
if ((MEM_BU(sp,0x20) & 1) == 0) {        ; -> detection condition
    *(0x80316188) = 0;                   ; absent
    ...
}
```

Ruled out by measurement this session:

- pattern write: correct (`0x802B8730 -> 1`, verified with the guest's own masking)
- all-ports (0x0F) and inverted (0x00=present) conventions: no change
- forcing `0x80316188 = 1` at probe time and every VI frame: no change
- `__osPfsSelectBank` / `__osPfsRWInode` / `__osCheckId` / `__osPackRequestData`:
  none are called at runtime (instrumented)
- `osPfsFindFile` / `AllocateFile` / `RepairId` / `FreeBlocks` / `DeleteFile`:
  call sites exist in the ROM but never execute
- the message text is not in RDRAM as ASCII (bitmap font), so a string search
  cannot locate it

So the screen is produced by `FUN_80214b88` (the pak menu) without any file-system
call: the game decides the pak is unusable purely from state it maintains itself
after the probe, and the flag alone is not the gate (forcing it changed nothing).

New diagnostics available: `SCARS_DUMP_RDRAM=<ms>` (RDRAM snapshot),
`SCARS_SI_WATCH=1`, `SCARS_FORCE_PAK_FLAG=1`, controller API logging, PFS result
logging.

Next step needs a debugger, not more reading: set a watchpoint on the flag and on
the pattern stack slot to see exactly which store clears them, or patch
`FUN_80214b88` to log its entry condition. Both require editing generated code or
single-stepping, which is the remaining work.

## HANDOVER - resume here (session 6 end)

### Where the port stands

Working: boots to the menus, renders (RT64), plays audio (HLE engine, no gaps),
Controller Pak reported present (no crash, no boot freeze). `master` is clean at
`0467358`; both submodules are committed (`thirdparty/N64ModernRuntime` and
`thirdparty/n64recomp` have our local commits on branch `scars/port`).

Open: **the game still refuses to use the Controller Pak** ("NO CONTROLLER PAK IN
CONTROLLER 1"). The game offers "CONTINUE WITHOUT SAVE", so it is playable but
cannot save.

### What is already ruled out (do not re-test)

| Hypothesis | How it was tested | Result |
|---|---|---|
| `osContInit` status reports no pak | log in `__osContGetInitData` | now `pak=2 status=1`, correct |
| wrong device-info callback patched | build wires `sdl_device_info`, not `input_device_info` | both fixed |
| `osPfsIsPlug` pattern wrong | read back through guest masking | correct (`0x802B8730 -> 1`) |
| game wants all-port bits | wrote `0x0F` | no change |
| game reads pattern inverted | wrote `0x00` = present | no change |
| pak-present flag `0x80316188` is the gate | forced at probe time AND every VI frame | no change |
| game drives the PIF itself | `__osSiRawStartDma` log + SI register watch | never called, registers never written |
| low-level pak path decides it | logged `__osPfsSelectBank`/`RWInode`/`CheckId`/`PackRequestData` | never called |
| FS path decides it | logged all ten `osPfs*` | never called; `osPfsInitPak` never called at all |
| message text findable in RDRAM | `SCARS_DUMP_RDRAM=8000` + search | bitmap font, not ASCII |

### Traced code (generated corpus)

```
FUN_802012f0 (main loop)                       funcs_0.c ~1360-1530
    v0 = *(0x80316188);  if (!v0) FUN_80214b88();      // pak menu / no-pak screen
    if (*(int16*)0x8038D850 != 0) FUN_80215f08();      // probe

FUN_80215f08 (probe)                           funcs_1.c 16893+
    *(0x80316188) = 1;
    osRecvMesg(mq, NULL, OS_MESG_BLOCK);
    osPfsIsPlug(mq, sp + 0x20);
    if ((MEM_BU(sp,0x20) & 1) == 0) { *(0x80316188) = 0; ... }

FUN_80214b88 (pak menu)                        funcs_1.c 13559+
```

### The next concrete step (needs a debugger, not more reading)

The game decides "no pak" inside `FUN_80214b88` / the probe path without any
file-system call, and the flag is not the only gate. Options, in order:

1. Temporarily patch `build/generated/funcs_1.c` (it is regenerated by
   `--target recompile`, so a patch is disposable) to log at `FUN_80214b88`'s
   entry and at every `MEM_B(0X6188, ...)`/`MEM_BU(..., 0X6188)` site, then run and
   see which store/read actually drives the screen.
2. Or set a write watchpoint on `0x80316188` and on the `sp+0x20` pattern slot.
3. Or trace `FUN_80201ea0` (called just before the flag test) and the
   `0x802A5D99/9A/9B` bytes, which the menu also tests.

### Build / run

```
cmake --build --preset windows-x64-release        (MSVC: vcvars64.bat first)
cd build\windows-x64-release\bin && scars.exe    (log: scars-log.txt here)
```

Diagnostic switches already in the tree: `SCARS_AUDIO_CAPTURE`, `SCARS_AUDIO_HLE_DEBUG`,
`SCARS_AUDIO_RATE_TEST`, `SCARS_RSP_TRACE`, `SCARS_SCHED_TRACE`, `SCARS_QUEUES`,
`SCARS_DUMP_RDRAM=<ms>`, `SCARS_SI_WATCH`, `SCARS_FORCE_PAK_FLAG`,
`SCARS_AUDIO_PACING`, `SCARS_CONTROLLER_PAK=0` (pak is on by default now).

### Constraints

- RT64 (`thirdparty/rt64`) must not be modified; changes there are forbidden.
- `thirdparty/N64ModernRuntime` and `thirdparty/n64recomp` are our forks and are
  meant to be edited; commit there first, then the superproject.
- Every "fix" this session that was based on an untested assumption was wrong -
  measure first (the log has hooks for everything used above).

---

## Session 7 - 2026-11-26 - Controller Pak accepted, and saving round-trips

### Result

The "NO CONTROLLER PAK IN CONTROLLER 1" dialog is **gone**, and the game now
creates, writes and reloads a save file through its *own* translated PFS code.
Verified over multiple runs: with a fresh image the game allocates file 0,
writes 8 KiB to blocks 160+, and keeps running; on the next boot it finds the
file and reads the same blocks back. No dialog, no boot freeze caused by the
pak.

### The exact condition the game tests (root cause)

The probe chain is:

```
FUN_802012f0 (main loop)
  -> FUN_80215f08 (probe)
       *(0x80316188) = 1
       osRecvMesg(mq, ...)                  ; drain the previous SI completion
       osPfsIsPlug(mq, sp+0x20)             ; our HLE writes bit 0
       if ((MEM_BU(sp,0x20) & 1) == 0) -> flag = 0
       FUN_80283A70(...)                    ; the game's own osPfsInitPak
         -> FUN_802843E0(...)               ; the game's own __osPfsGetStatus
              __osPfsRequestOneChannel(...)
              __osSiRawStartDma(WRITE); osRecvMesg
              __osSiRawStartDma(READ);  osRecvMesg
              __osPfsGetOneChannelData(ch, &status)
              test: (status.status & CONT_CARD_ON) and status.errno == 0
```

`FUN_802843E0` reads an `OSContStatus` at `sp+0x10`:

```c
v1 = MEM_BU(sp, 0x12);                 // data->status
if ((v1 & 1) == 0) goto nopack;        // CONT_CARD_ON
if ((v1 & 2) != 0) return 2;           // CONT_CARD_PULL -> NEW_PACK
v0 = MEM_HU(sp, 0x12) & 0x1FF;         // status + errno
if (v0 != 0x100) return 1;             // -> PFS_ERR_NOPACK
if ((data[2] & 4) != 0) return 4;
```

Our HLE `__osPfsGetOneChannelData` wrote three raw host bytes `05 00 01` at the
guest pointer. RDRAM is word-swapped, so the guest actually read
`guest = 00 01 00 05` (measured in the log): `status = 0`, `errno = 5`. The
check therefore returned `PFS_ERR_NOPACK`, `osPfsInitPak` failed, the probe set
`0x80316188 = 0`, and the menu (`FUN_80214b88`) drew the dialog.

**The game never consumed `osPfsIsPlug`'s pattern because it never needed to:
the pattern was correct all along (bit 0 set). The rejection happened one layer
later, in the controller-status structure that `osPfsIsPlug` does not fill.**

### Corrections to the session-6 ruled-out list (measured)

| Old claim | Measurement |
|---|---|
| `__osSiRawStartDma` is never called | **false**: 4 write+read pairs at boot (one per probe) |
| `osPfsInitPak` is never called | **false by name only**: `FUN_80283a70` *is* `osPfsInitPak`, translated (`__osGetId` inlined); the HLE symbol is simply unused |
| the low-level pak path never decides it | **false**: `__osPfsSelectBank`, `__osContRamRead`, `__osCheckPackId`, `__osPfsRWInode` all run inside `FUN_80283a70` / `FUN_802843e0` |
| forcing `0x80316188 = 1` changes nothing | consistent: the menu is entered from the same main-loop pass that sees the failed probe; forcing later cannot leave the loop |

### Fixes (all in `src/runtime`, no submodule changes)

1. **`ultra_stubs_scars.cpp`, `__osPfsGetOneChannelData`** - write the
   `OSContStatus` in guest byte order: `05 00 <status> 00`, i.e. type `0x0500`,
   `status = CONT_CARD_ON` (`0x01`) when the pak is enabled, `errno = 0`.
2. **`guest_pak.cpp`, `__osContRamRead` / `__osContRamWrite`** - libultra passes
   a **32-byte block number**, not a byte address. The image offset is
   `block * 32`; the old code used the block number directly.
3. **`guest_pak.cpp`, factory ID header** - `ensure_loaded()` now writes a valid
   `__OSPackId` to the four ID areas (`1, 3, 4, 6`) if none validates:
   `deviceid = 1` (single bank), `banks = 1`, `version = 1`, and the
   `__osIdCheckSum` pair over bytes 0..27. A blank image otherwise fails
   `__osGetId` -> `__osCheckPackId` -> `PFS_ERR_ID_FATAL`.
4. **`guest_pak.cpp`, `__osCheckPackId`** - real implementation: find a valid
   ID among areas 1..3, copy it over the others, return it to the caller;
   `PFS_ERR_ID_FATAL` if none (the stub returning `PFS_ERR_NOPACK` was wrong).
5. **`guest_pak.cpp`, `__osPfsRWInode`** - address the inode page as
   `(inode_table + bank*8) * 32`, not `page * 256`, **and fix the flag**:
   `PFS_READ = 0`, `PFS_WRITE = 1`. The old `kPfsWrite = 0` made every inode
   *read* overwrite the table with the caller's uninitialised buffer.
6. **`guest_pfs.cpp`, `osPfsChecker`** - signature is `osPfsChecker(OSPfs*)`;
   the old code read `a1` as `int *corrupted_files` and could write through a
   wild pointer (the caller leaves `a1` stale).
7. **`guest_pfs.cpp`, real-layout mirror** - the game's own translated
   `osPfsReadWriteFile` (`FUN_80282E10`) walks libultra's on-disk layout, while
   the HLE `osPfsAllocateFile`/`FindFile` keep a private index at `0x1000`.
   Allocate/Delete now also write the real `__OSDir` (at `dir_table + slot`) and
   the `__OSInode` chain (at `inode_table`/`minode_table`), so both views agree.
   This is what turned "allocation succeeds" into "the game can actually save".

### Verification (measured)

Fresh image, `SCARS_AUTO_CONFIRM=1`:

```
channel probe: ch=0 -> type=0x0500 status=0x01 errno=0
pfs Checker -> 0
pfs FindFile -> 5
controller pak: allocated file 0 (8192 bytes at 0x1400)
pfs AllocateFile -> 0
pfs FindFile -> 0
__osContRamWrite #1 block=160 ... #10 block=169
pak low: RWInode call 1
__osContRamWrite ... block=168,169 ... (second 4 KiB at offset 0x1000)
status: vis=1080 rsp=363 ... vi_origin alternates, fb_avg 34-35
```

Next boot with the same image:

```
pfs FindFile -> 0                    ; existing save
__osContRamRead block=24             ; directory entry
__osContRamRead block=160..166       ; file data
pak low: RWInode call 1              ; inode chain
status: vis=1080 rsp=413 ...         ; game keeps running
```

Pak image inspection (guest byte order):

```
dir0 = 4E 43 53 50 34 31 00 14 02   ; "NCSP", company 0x3431, start page 20, OCCUPIED
inode[20..] = 00 15 00 16 00 17 ...  ; chain 20 -> 21 -> 22 ...
data @0x1400 = 39 62 94 76 ...       ; real save bytes
```

### Still open (not the pak)

- **Intermittent black-screen boot stall.** In ~2 of 4 attempts the game never
  reaches the probe: the window stays black, `vi_origin` never alternates and
  `rsp` freezes shortly after boot, while the VI thread keeps retracing. A
  `minidbg --dump-every` dump shows the game main/graphics thread parked in
  `osRecvMesg` (`FUN_802118f0`) with the audio thread alive. This is a
  scheduler/message-delivery problem of the same family as session 5, not a
  consequence of the pak work (the probe is never reached in those runs). The
  boot is reliable enough to test with retries; it deserves its own session.
- **`SCARS_AUTO_CONFIRM` is timing-sensitive.** It pulses A for 120 ms per
  second; some runs sit on the language screen. Retry the run, or widen the
  pulse, before concluding a regression.
- **Save durability through the game's UI** is not exercised end to end. The
  file-system round trip is verified; a full in-game save/options save and a
  cold load of actual progress still needs a play test.
- **A foreign (emulator-made) `SCARS.pak` would be damaged.** `ensure_format()`
  zeroes `0x1000..0x7FFF`, which overlaps real PFS data pages (they start at
  page 5). The private index at `0x1000` is fine for images this port creates;
  importing a real pak needs a layout migration.
- The game's `osPfsReadWriteFile` (translated, `FUN_80282E10`) is used for file
  data; the HLE `osPfsReadWriteFile_recomp` is dead code today. Keep them
  consistent if the symbol map ever starts replacing the former.

### Build / run

```
cmd /c 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build --preset windows-x64-release'
run build\windows-x64-release\bin\scars.exe     ; log next to the exe
SCARS_AUTO_CONFIRM=1 drives A; SCARS_CONTROLLER_PAK=0 reports no pak.
```

---

## HANDOVER - resume here (session 7 end)

Master is at the commit that carries this entry. The Controller Pak is accepted
and saving works at the file-system level.

**Do not re-open:** the pak-present flag `0x80316188`, `osPfsIsPlug`'s pattern,
the SI/PIF responder, or `__osSiRawStartDma` "never called" - all were measured
again this session. The condition was the byte order of the `OSContStatus`
returned by `__osPfsGetOneChannelData`, plus the real-layout mirror needed after
that.

**Next, in order:**

1. Play-test an actual in-game save and a cold load of it (progress/settings),
   not just the boot-time file creation. The pak image and the game's own
   `osPfsReadWriteFile` now agree on the layout.
2. Investigate the intermittent black-screen boot stall (separate from the pak).
   `minidbg --dump-every 4 .\scars.exe` plus `SCARS_QUEUES=<queues>` gives the
   guest stack and queue state; the dump seen this session had the main/graphics
   thread in `osRecvMesg` at `FUN_802118f0` and the audio thread alive.
3. If a real/foreign pak must be importable, migrate the private HLE index out
   of the real data-page range (currently `0x1000..0x7FFF` is wiped on format).

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks may be
edited but were not needed this session; measure before fixing.

---

## Session 8 - 2026-11-26 - the black-screen boot stall: a self-wake duplicate

### Symptom

Roughly 1 in 3 cold starts showed a black window: the VI thread kept retracing
and the audio thread kept submitting, but `vi_origin` never alternated and the
pak probe (which normally runs at ~11 s) was never reached. The process stayed
alive; killing it was the only way out.

### Measurement

The stall detector (extended this session) dumped at the first 2 s without a VI
origin change:

```
running queue:                        (empty)
threads: T1(pri=0,RUNNABLE) T3(pri=10,RUNNABLE) T4(pri=11,RUNNABLE)
host message queue: 229 pending
SP   valid=1/1  recv_waiters=0
SI   valid=1/1  recv_waiters=0
AI   valid=0/1  recv_waiters=1 [T4]
VI   valid=2/2  recv_waiters=0
DP   valid=1/1  recv_waiters=0
PRENMI valid=0/1 recv_waiters=1 [T4]
```

All guest threads were in `wait_for_resumed`, the running queue was empty, and
229 host messages were pending: a lost dispatch, not a missing completion.

### Root cause

`do_recv()` registers the calling thread on the queue, then pumps host messages.
A delivery for the message it is already waiting for pops that registration and
calls `schedule_running_thread()` on the **current thread** — which is running,
not blocked. That inserts a duplicate entry into the priority-sorted running
queue. The thread then consumes the message and continues; the duplicate stays.

When the audio thread (T4, pri 11) later blocks, `run_next_thread()` pops the
duplicate **T4** entry instead of T3 (the main thread, pri 10) that
`swap_to_thread()` had queued. T4 resumes itself, works, and blocks again; the
cycle repeats. T3 never leaves `wait_for_resumed`, so the game loop never runs
while audio and VI continue. The trace made it unambiguous:

```
[sched] queued T4 pri=11          <- duplicate from the receive pump
[sched] T3 -> T4                  <- T3 queues itself and waits
[sched] T4 parking (rq=set)
[sched] run_next T4               <- pops itself, not T3
```

### Fix (`thirdparty/N64ModernRuntime`, commit `1cda514`)

`schedule_running_thread()` now ignores a delivery aimed at the current thread
when that delivery is pumped from inside a receive (`do_recv` / `osRecvMesg`),
because the receive rechecks the queue immediately after the pump. The guard is
a thread-local depth (`in_recv_pump()`) set by a small RAII guard around those
two pumps. The parked 2 ms wait in `run_next_thread_and_wait()` is deliberately
**not** covered: there the queued entry is the wake-up.

Diagnostics added with it:
- the scheduling ring is 8192 entries and is printed in full on a stall (96 was
  too short to see the last handoff of the starved thread);
- `wait_for_resumed` logs entry/exit (`wait-resumed` / `resumed`);
- `trace_backend.cpp` dumps on "VI origin unchanged for 120 retraces", which is
  the signature of this failure (the old RSP-counter detector cannot see it).

### Verification

| Runs | Result |
|---|---|
| 10 x 20 s | 10/10 reached the pak probe, 3 VI origins, no crash |
| 10 x 20 s (repeat) | 10/10 reached the probe, no stall |
| 1 x 42 s | probe at ~11 s, `FindFile -> 0` (existing save), `rsp` 215 -> 964, VI origin rotating, `fb_avg` 34-35 |

The earlier fairness experiment in `run_next_thread_and_wait()` was reverted:
the self-wake removal alone fixes it, and the smaller diff is preferable.

### Also observed (not fixed): a rare PI DMA crash

One traced run crashed in `recomp::do_rom_read` (`pi.cpp:72`, wild source
pointer) called from `osPiStartDma_recomp`:

```
FUN_80214958 -> osPiStartDma_recomp -> do_dma -> do_rom_read
```

The DMA source address was `0x1D04D941000`-scale garbage. This is separate from
the scheduler stall (the process died rather than showing a black window) and
did not reproduce in the 20+ runs after it. It needs its own pass over the
game's PI load path (`FUN_80214958` / `FUN_80214a20` / `FUN_8021d8f4`) and the
`devAddr` it passes.

### Next

1. In-game save play-test (cold load of real progress), still outstanding.
2. The rare PI DMA crash above.
3. Foreign-pak layout migration, if it matters.

---

## HANDOVER - resume here (session 8 end)

Master carries the pak fix (session 7) and the scheduler fix (session 8); both
runtime forks are committed on `scars/port`.

**Do not re-open:** the Controller-Pak detection chain (session 7) or the
black-screen stall (session 8). The stall was a duplicate running-queue entry
created by `schedule_running_thread()` waking the thread that was already
running inside `do_recv`'s pump; it is fixed and measured 20/20 + a 42 s run.

**Next, in order:**

1. Play-test an actual in-game save and a cold load. The file system round-trip
   is verified; the game's own save/load UI is not.
2. Chase the rare PI DMA crash (`FUN_80214958` -> `osPiStartDma` ->
   `do_rom_read`, wild source address). It was seen once under tracing and not
   since; run long traces with `SCARS_SCHED_TRACE` off and capture the `[scars]
   crash:` block when it lands.
3. Optional: move the private PFS index out of the real data-page range so a
   foreign `SCARS.pak` can be imported without being wiped.

**Diagnostics added this session:** the VI-origin stall detector, the 8192-entry
scheduling ring printed in full, and `wait-resumed`/`resumed` trace lines.
`SCARS_SCHED_TRACE=1` still streams the ring live.

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks may be
edited (commit there first, then the superproject); measure before fixing.

---

## Session 9 - 2026-11-26 - car-select tire offset: measured, not fixed

### Symptom

At the car-select screen (and the body-material menu reached from it) the two
tires render as flat discs floating at the car's sides. The user reports their
offset is wrong. The race scene's wheels are visibly 3D and attached.

### Reproduced under control

The auto-confirm hook needed Start at the title; with that, the sequence
language -> title -> PLAYER SELECT -> body-material menu -> car select is
reproducible. Screenshots and a display-list/RDRAM dump were taken at the
body-material menu and at the race (`k25`/`dumpframe`/`race35` under
`%TEMP%\scars-seq\`).

### Measured

The display list for the car-select/material frame is built at
`0x3314F0`/`0x360C50` (two alternating buffers) and was dumped with the new
environment hooks:

```
SCARS_DL_DUMP_AT=22000 SCARS_DL_DUMP_COUNT=2 SCARS_DUMP_RDRAM=22000
```

Decoding it needs RT64's actual matrix layout: `FixedMatrix` is **16 int16
integer halves followed by 16 uint16 fractional halves**, and the halfword
index is XORed with 1 when combining a cell. Reading it as 16 consecutive
32-bit words (the first attempt) produces plausible-looking garbage. With the
correct layout:

- projection: `(1.811, 2.414, -1.020)` diagonal, standard perspective;
- car root: translate `(-84,-51,0)`, then a yaw rotation
  `[-0.208,0,-0.978; 0,1,0; 0.978,0,-0.208]`;
- front wheels: `T=(+87,-23,44)` and `(-87,-23,44)`;
- rear wheels: `T=(+94,-24,-65)` and `(-94,-24,-65)`;
- every wheel is followed by a matrix equal to the **transpose of the car's
  yaw** (a billboard/counter-rotation);
- the body model at `0x290F28` has bbox `x[-64,64] y[-19,65] z[-112,103]`;
- the car-select wheel model at `0x353090` is a **flat disc in the XY plane**
  (`z == 0`, radius 40), i.e. a 2D wheel sprite;
- the race's car uses the same ±87/±94 offsets but a different, visibly 3D
  wheel model.

### Ruled out (measured)

| Hypothesis | Result |
|---|---|
| matrix data corrupted / wrong endianness | no: correct RT64 `FixedMatrix` decode gives a valid projection and rotations |
| `guMtxCatF` argument order | translated code matches `res[i][j] = sum_k m[i][k]*n[k][j]` |
| wheel translations asymmetric | no: ±87 (front) and ±94 (rear) are symmetric about the car root |
| projection or camera broken | no: standard perspective; ±87 maps to the tires' screen positions |
| counter-rotation moves the tires | identity-patching the four wheel matrices did **not** move them (the disc is circular, so orientation is invisible); the position comes from the translation |
| race path shares the bug | no: race wheels are 3D and attached; car select uses a flat disc model |

### Most likely cause / next step

The car-select path selects the **flat 2D wheel sprite** (`0x353090`) while the
race selects the **3D wheel model**. Two possibilities remain:

1. the original car select intentionally uses the 2D wheel sprites, and the
   offset is a sprite-position/LOD selection bug in the game code; or
2. the car select should use the same 3D wheel model as the race, and a
   model/part index is selecting the wrong entry.

To decide, get a **reference frame of the car select from the real game**. A
Project64 3.0 install exists at
`C:\Program Files (x86)\Project64 3.0` with the ROM configured and a Controller
Pak save at
`Save\SCARS-088D8B9F67FB1640815AFAD4775A5C78\SCARS_Cont_1.mpk`. It can render
the scene; driving it is the only manual part (the recomp auto-confirm hook
cannot be used there).

If the reference shows 3D wheels, find what chooses `0x353090` in the
car-select display-list builder (the model/part table) and compare it with the
race's wheel model address. If it shows 2D sprites, the offset is a sprite
transform bug and the next measurement is the sprite's screen-space placement
against the reference.

### Tooling added (this session, uncommitted until the entry is committed)

- `src/runtime/rt64_renderer.cpp`: `SCARS_DL_DUMP_AT=<ms>` +
  `SCARS_DL_DUMP_COUNT=<n>` writes the next N display lists to
  `dl_dump_<i>.bin` (with addresses/sizes logged); `SCARS_DUMP_RDRAM` already
  exists.
- `tools/parse_f3dex2_dl.py`: follows F3DEX2 `G_MTX`/`G_DL`/`G_VTX` and decodes
  RT64's `FixedMatrix` layout (integer halves, fraction halves, xor-1 column).
  Usage:
  `python tools/parse_f3dex2_dl.py dl_dump_0.bin rdram_dump.bin 0x3314F0`.

### Session 9 handover

No behaviour change was committed for the tires; the port is still at the
session-8 state plus diagnostics. Start the next block by capturing the
Project64 car-select reference, then compare the wheel model address and
placement. Do not modify RT64.

---

## HANDOVER - resume here (session 9 end)

Working: boot, menus, car select, race, audio, Controller Pak read/write,
scheduler fixed (sessions 7-8). `master` is at the session-8 fix; this session's
diagnostics are in the working tree.

Open: **car-select tire offset** (flat 2D wheel sprites at the car's sides;
race wheels are 3D and correct). Measured data and the two candidate causes are
above. The next concrete step is the Project64 reference frame, then the
model/part selection comparison.

**Do not re-open:** the pak detection chain, the scheduler stall, or the matrix
decode (the fixed-layout findings above are the reference).

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks may be
edited (commit there first, then the superproject); measure before fixing.

---

## Session 10 - 2026-11-26 - cup start asks for a Rumble Pak

### Symptom

After choosing a cup the game shows:

```
IF YOU WISH TO USE THE RUMBLE PAK
PLEASE INSERT IT NOW
DO NOT REMOVE RUMBLE PACK DURING GAME
```

and sits there. The save file is fine; this is the Controller Pak being
mistaken for "not a rumble pak".

### Cause

The race-start rumble setup is the game's `FUN_80201ba4` (generated
`funcs_0.c`, around `0x80201C7C`). It calls `osMotorInit(mq, pfs, channel)` and
tests the return; a non-zero result displays the notice (error code `0x70`).
The runtime's `osMotorInit`:

```cpp
if (device_info.connected_pak != Pak::RumblePak) return PFS_ERR_DEVICE;
```

and `sdl_device_info` correctly reports `Pak::ControllerPak` so the PFS layer
works. A Controller Pak is therefore rejected as a rumble pak.

### Fix (fork `4552ba1`)

`osMotorInit` now accepts **either** `RumblePak` or `ControllerPak`: this port
presents one emulated pak that serves both roles. Rumble output stays optional
(`__osMotorAccess` calls the `set_rumble` callback if one is installed and is a
no-op otherwise; none is wired in SDL today). The first eight calls are logged
as `osMotorInit: channel=N pak=M -> ok`.

Diagnostics:
- `SCARS_FORCE_NO_RUMBLE=1` forces the old `PFS_ERR_DEVICE` return to A/B the
  notice;
- `SCARS_AUTO_START_AT=<ms>` is a new test hook that sends one Start pulse
  (the title screen needs Start, which the A-only auto hook cannot provide).

### Verification

With the fix, a cold run still finds the save at boot
(`channel probe -> status=1`, `pfs Checker -> 0`, `pfs FindFile -> 0`) and the
auto path reached CUP SELECT and then a race. The auto path did not log an
`osMotorInit` call, so it took a non-rumble route; the exact championship/cup
path the user chose still needs a manual retest. The code path is
`FUN_80201ba4` -> `osMotorInit`, and it now returns 0 for channel 0 instead of
`PFS_ERR_DEVICE`.

One `SCARS_FORCE_NO_RUMBLE` run also showed a **noise-corrupted title frame**
(`PRESS START` readable over coloured static, all frames identical). That is
not the rumble path (the game was still at the title) and is recorded as an
observation; it did not reproduce in the subsequent normal runs.

### Next

1. Retest the cup with the fixed build. If the notice is gone, the runtime
   change is sufficient.
2. If it persists, instrument `FUN_80201ba4` (generated code, disposable) to
   log the `osMotorInit` return per channel; ports 1-3 report `Device::None`
   unless a gamepad is connected, and the game may check them too.
3. Optional: wire `set_rumble` to `SDL_GameControllerRumble` so the emulated
   pak actually rumbles.

---

## HANDOVER - resume here (session 10 end)

Working: boot, menus, cup select, race, audio, Controller Pak saving, scheduler.
Session 10 fixes the cup-start Rumble Pak notice by making the emulated
Controller Pak rumble-capable in `osMotorInit`.

Open: manual confirmation of the cup path; car-select tire offset (session 9,
needs a reference frame); rare PI-DMA crash (session 8).

**Do not re-open:** the Controller Pak detection chain (session 7), the
scheduler stall (session 8), the rumble `PFS_ERR_DEVICE` (session 10).

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks may be
edited (commit there first, then the superproject); measure before fixing.

---

## Session 11 - 2026-11-26 - audio verification attempt against Project64

### Goal

Verify the HLE audio against a reference now that the game is playable.

### No Project64 MCP

The MCP debugger available here is **PCSX2** (PS2); there is no Project64 MCP
server. Project64 can still be used as a *reference recorder*, not as a live
debug target.

### Method

- `build/windows-x64-release/bin/wasapi_loopback.exe <seconds> out.wav` records
  the default render device (shared-mode loopback).
- `tools/audio_compare.py ref.wav ours.wav` aligns two 48 kHz recordings with a
  12-bin chroma fingerprint (robust to gain/filter differences), then prints
  level, per-band balance and tempo.

### Measured result

| Recording | RMS | 0-300 Hz | 1-3 kHz |
|---|---|---|---|
| Project64 (language select) | 0.028 | 68% | 5% |
| our HLE device output | 0.078 | 12% | 53% |

The Project64 capture is dominated by narrow bass peaks at **84/92 Hz** and does
not resemble the game mix; our HLE matches the earlier reference recording from
session 5 (0-300 Hz ~12%, HF/LF 0.312 vs 0.314). Chroma alignment only found
edge/coincidental matches (no reliable same-passage overlap), because the two
runs were not on the same screen/track.

Conclusion: the Project64 loopback capture is **not a trustworthy reference**
until its audio plugin is verified and both runs are on the same screen. The
session-5 reference remains the better evidence for the HLE engine.

### Better ways to verify (next)

1. **Matched-screen recording**: put Project64 on a known screen (language
   select or title) and keep it focused; record 30 s; then record our port on
   the same screen (no input keeps it on language select) and compare with
   `tools/audio_compare.py`. This requires the emulator's audio plugin to be
   checked first (the 84/92 Hz capture suggests it may be outputting a hum or a
   different stream).
2. **Ground truth without an emulator**: run the ROM's real `aspMain` ucode on
   the same ACMD list in an RSP interpreter (`D:\Personal\C++\Kyujo\src\rsp\rsp_cpu.c`),
   then compare its samples directly with `audio_hle.cpp` for the same task.
   This eliminates the audio plugin, device mixer and recording path, and is the
   definitive engine comparison.

### Tooling

`tools/audio_compare.py` (new) and `wasapi_loopback.exe` (existing). Recordings
were left under `build/windows-x64-release/bin/` (`ref_pj64*.wav`,
`ref_scars*.wav`).

---

## Session 12 - 2026-11-26 - audio ground truth: real aspMain on the same task

### Goal

The user chose the RSP-interpreter ground truth over a Project64 reference.
Run the ROM's real `aspMain` on one captured audio task and compare it with the
HLE engine sample for sample.

### Capture

`SCARS_DUMP_AUDIO_TASK=<n>` (new, `audio_hle.cpp`) writes, at the entry of task
`n` and again after `process_acmd`: the 4 KiB DMEM, the 8 MiB RDRAM before and
after the HLE task, the ACMD list, and the OSTask fields. Task #5:

```
type=2  ucode_boot=0x00271AE0 (0xD0)  ucode=0x00271BB0 (0x1000)
ucode_data=0x002ADA28 (0x2C0)         data_ptr=0x00026900 (0x1A00)
```

### Interpreter

`tools/rsp_verify/` runs Kyujo's RSP interpreter (`rsp_cpu.c`, GPL-3.0, dev
tool only, not linked into `scars.exe`) on that task. It loads
`OSTask::ucode_boot` into IMEM at PC `0x04001000`; the boot DMAs the main
`aspMain` from RDRAM and jumps to it. Kyujo lacks five instructions aspMain
uses, added in a local dev copy only: `LBV`/`SBV` (op 0), `LLV`/`SLV` (op 2),
and `VSUBC` (vector op 21). The task then reaches BREAK in **121,249
instructions**.

### Measured result (task #5)

| buffer | HLE vs real |
|---|---|
| voice buffers `0x465A0`..`0x484A0` | correlation **0.99**, level within 1% |
| final mix `0x3A980`..`0x3B880`, default aux | correlation **0.19-0.33**, HLE ~2x RMS |
| final mix with `SCARS_AUDIO_HLE_AUX_GAIN=0` | correlation **~0.0**, RMS 2700 vs 3026 |

The **ADPCM decode, resampler and per-voice ENVMIXER are verified**: the saved
voice buffers match almost exactly. The **final MIXER / INTERLEAVE / POLEF
path is not**: muting the reverb send fixes the level but not the waveform, so
the dry master mix itself differs in content/phase. The session-5
recording-based spectral match was therefore a coarse check, not proof of
sample accuracy.

### Why this matters

The HLE sounds plausible but is not a faithful reproduction of the hardware
mix. The interpreter now gives an exact per-task reference to fix it.

### Root cause of the final-mix error (measured further)

Dumping the HLE's internal DMEM (`audio_engine_dmem_before/after.bin`) and
comparing the **dry master** at `0x440`/`0x580` with the interpreter's final
DMEM:

```
left  0x440: corr 0.128, rms HLE 6109 vs real 2324
right 0x580: corr 0.187, rms HLE 4617 vs real 2324
```

The real master is **L/R balanced and ~2.6x quieter**; the HLE is loud and
asymmetric. HLE `SETVOL` state at task #5 (only even slots ever set):

```
05AA 0000 05BC 0000 0E48 0000 0E75 0000 7FFF
```

The real ABI handlers explain the gap:

- **`SETVOL` (`0x1328`)** does not store a scalar: it copies a **DMEM volume
  table** (`lwc2`/`swc2` loop, 16-byte blocks) and writes several values into
  the mixer parameter block. The HLE stores only `w0 & 0xFFFF` and ignores
  `w1` and the table.
- **`ENVMIXER` (`0x1B38`)** reads per-voice volumes from the DMEM parameter
  block at `t8+4/0xA/0xC/0xE`; the HLE ignores the block and guesses gains from
  `vol[2]/vol[4]/vol[6]`.
- **`MIXER` (`0x1E24`, body at `0x19F0`)** is a vector volume-ramp routine
  (per-16-byte block loads, vector MACs, `swc2`); the HLE is a scalar
  constant-gain MAC.

So the voice path (ADPCM, resample, saved buffers) is verified; the **volume
model and final mix** are approximations. A gain/pan tweak cannot fix a 0.13
correlation: the ABI's table/parameter-block/ramp semantics must be
reimplemented.

### Next (decision)

1. **Fix the final mix** (recommended if sample fidelity matters): decode the
   real `ENVMIXER` (ABI handler `0x1B38`), `MIXER` (`0x1E24`) and `POLEF`
   (`0x170C`) semantics from the ucode and replace the HLE approximations; use
   the interpreter output as the regression target. Start with the dry MIXER,
   since muting aux still leaves the dry waveform wrong.
2. Or accept the audible result and move to the car-select tire offset
   (session 9) / the rare PI-DMA crash (session 8).

### Tooling

- `tools/rsp_verify/{main.c,platform.h,README.md}` (our harness; the patched
  GPL interpreter stays in `build/rsp_verify/`, untracked).
- `build/windows-x64-release/bin/rsp_verify.exe`, `rsp_rdram.bin`,
  `verify_task5_{hle,real,hle_aux0}.wav`.
- `tools/audio_compare.py` (session 11) remains for device recordings.

---

## Session 13 - 2026-11-29 - exact-ucode verdict; SETVOL/ENVMIXER evidence

### Exact-ucode route: not usable yet

The ROM boot ucode (`0x271AE0`, 0xD0 bytes) was disassembled: it DMAs the main
`aspMain` (0xF80 bytes) into IMEM at `0x80`, DMAs `ucode_data` to DMEM 0, and
jumps to the main entry. The generated `scarsAspMain` prologue already carries
the `ra=0x1098 / a1=0x1064` shim, but starts at the main body without the boot's
entry registers/state. A test patch that preloaded the first ACMD chunk and set
`r30` did **not** complete; the task still stops in the DMA helper (and the
generated prologue is build output, not a durable place to patch). Verdict:
the exact route needs real boot/prologue integration in RSPRecomp/runtime, not
a shim; it is not a quick path and the HLE remains the shipping engine.

### SETVOL / ENVMIXER evidence from the interpreter

A dev-only hook in the patched Kyujo interpreter dumped DMEM+registers at the
ENVMIXER entry (IMEM `0xBB8`). With `t8 = 0x360`, the parameter block is:

```
+0x0 0x5C0   +0x2 0xA00   +0x4 0x140
+0xA 0xB40   +0xC 0xC80   +0xE 0xDC0
```

Those are exactly `sample_ptr(0)` / `(0x440)` / `(0x580)` / `(0x6C0)` /
`(0x800)` after the HLE's `+0x5C0` work-area base. So the HLE's **buffer
selection is correct**; the missing part is the **volume table**.

At task #5 the HLE's `SETVOL` slots are `05AA 05BC 0E48 0E75 7FFF`, and the
second words are `0000FF8F` for slots 0/2 (pointer/state, not a scalar target).
The real `SETVOL` handler (`0x130C`/`0x1328`) copies a **DMEM table** for the
ramp; the HLE's scalar gains are only a fragment.

### Implemented (opt-in) and measured

`audio_hle.cpp` now stores the SETVOL second word and can interpolate the dry
gains per sample (`SCARS_AUDIO_HLE_RAMP=1`, `..._RAMP_SHIFT`, default 16; off by
default). Task #5 dry master, same real reference:

| | left corr / RMS | right corr / RMS |
|---|---|---|
| baseline | 0.128 / 6109 | 0.187 / 4617 |
| ramp, word1>>16 | 0.200 / 5181 | 0.222 / 4448 |
| real | — / 2324 | — / 2324 |

The ramp moves in the right direction but is **not** the ABI's table copy, so
it stays opt-in.

### Continuation: SETVOL slot map decoded and applied

The true SETVOL handler entry is IMEM **`0x328`** (the earlier `0x3A8` hit was
the shared copy loop 0x80 into it). Hooking `0x328` for task #5's SETVOLs
(cmd 408-412) shows the handler writing the **parameter block at `t8=0x360`**:

```
flags 6 -> block +6  (0x0955)   left dry volume
flags 4 -> block +8  (0x0937)   right dry volume
flags 8 -> block +?  (0x7FFF)   aux volume
flags 0/2 -> block +0x14/16, value 0xBDAF / 0xFF8F
```

**The slot 0/2 values are not table pointers.** `0xBDAF` is a signed Q15 value
(`-0x4251`, about -0.52) and `0xFF8F` is `-113`; RDRAM at `0xBDAF`/`0xFF8F` is
`FFFE` (no ramp) and the DMEM tables at the block's buffer addresses are zero.
They are aux/ramp state, not a ramp table to copy.

The HLE had used `vol[2]` as the left dry gain; slot 2 is that aux/state value,
which is why the left was wrong/asymmetric. Applying the decoded map:

- left dry = `vol[6]`, right dry = `vol[4]`, aux = `vol[8]`;
- the real dry product is half the naive Q15 `>>15` (slot 4 = 0x0E48 measures
  2324 RMS in hardware vs 4616 with `>>15`), so the dry product shifts 16;
- the setvol **second word** is the per-sample ramp target; using slot 6's
  target for the left (not slot 2) and slot 4's for the right is now on by
  default (`SCARS_AUDIO_HLE_RAMP=0` disables).

Measured task #5 dry master (same real reference):

| | left corr / RMS | right corr / RMS |
|---|---|---|
| before | 0.128 / 6109 | 0.187 / 4617 |
| slots 6/4 + >>16 | 0.167 / 5162 | 0.205 / 4396 |
| + SETVOL ramp, aux 0.5 | 0.209 / 4731 | 0.221 / 4364 |
| + aux return 0.24 | **0.200 / 2504** | **0.222 / 2138** |
| real | — / 2324 | — / 2324 |

The aux return was bracketed against the real master: 0.2 gives ~1995 combined
RMS, 0.3 gives ~2838, and 0.24 gives **2326 vs 2324** — the level now matches
within 0.1%. The L/R balance is still ±8% (left +8%, right -8%) and correlation
~0.2, so the remaining issue is the per-voice/aux **content**, not level. The
0xBDAF value is signed Q15 aux/ramp state, not a table address. The exact-ucode
runtime route is still not viable without boot/prologue integration.

### Next

Use the real ENVMIXER per-voice input/output to derive the per-voice gain
envelope and correct the L/R balance/content; the dry-master RMS gate is now
met, correlation is the remaining gate.

---

## Session 14 - boot capture; recompiled path needs the boot+main image

### Captured boot/main-entry state

A hook at IMEM `0x80` (main entry) in the working interpreter gives the state
the ROM boot leaves:

```
r1=0x0FC0  r2=0x271BB0 (ucode)  r3=0x0F7F  r5=0  r31=0x0034
DMEM 0x000: ucode_data / handler table
DMEM 0x380: zero
DMEM 0xFC0: OSTask
```

The boot DMAs the main text to **IMEM 0x80** and `ucode_data` to DMEM 0. The
runtime already copies `ucode_data` and the OSTask; it does not load the main
text or establish the entry registers. The generated function's registers are
locals, so `run_task` alone cannot set them; a generated prologue initialization
(or running the boot) is required.

### Recompiled comparison

Test patch: set `r2=ucode`, `r3=0xF7F` in the generated prologue and subtract
0x80 from the handler-table entries. Result: the recompiled path still crashes
in `DO_DMA_READ`. A direct-branch experiment (`-0x80` on every target) produced
undefined labels `L_0FB4`, `L_0FA8`, etc.

Reason: the main ucode **branches into the boot text** (e.g. `0x34`), but the
generated `aspMain` contains only the main image. The boot (`0x0..0xD0`) and
main (`0x80..`) are one IMEM image, and the handler table is 0x80 above the
generated labels. A global `-0x80` is wrong for the prologue's link targets;
the correct fix is to generate the **combined boot+main text image** (or run
the boot) and use a base-aware handler-table mapping.

### Comparison result

| route | result |
|---|---|
| Kyujo interpreter (boot + main, full IMEM/DMEM) | completes, 121,249 steps |
| generated `scarsAspMain` (main only) | crashes at the first DMA |

The exact-ucode route is still the right way to avoid the MIXER approximation,
but it needs the combined boot+main image and correct base plumbing, not a
`run_task`-only state setup. The HLE remains the default.

---

## Session 15 - in-game IMEM backend (optional Kyujo GPL)

### Implemented

- `thirdparty/kyujo_rsp/` vendors Kyujo's `rsp_cpu.c` (GPL-3.0) with the five
  aspMain instructions (LBV/LLV/SBV/SLV/VSUBC) plus the clip group
  **VCL/VCH/VCR**, ported from cxd4's CC0 `select.c` (VCC/VCO/VCE, accumulator
  low half).
- `src/runtime/rsp_interp.cpp`: loads the boot from
  `OSTask::ucode_boot`, runs it on a real 4 KiB IMEM/DMEM with 12-bit PC, and
  maps the 8 MiB RDRAM through a big-endian shadow (the runtime stores native
  words).
- Build option `SCARS_KYUJO_RSP` (default **OFF**). The `rsp_cpu.c` object is
  built with clang-cl (/MD) and linked; the default build stays GPL-free.
- Runtime selection: `SCARS_RSP_INTERPRETER=1` (and `SCARS_AUDIO_HLE=0`).
  Enabling/distributing the backend makes the distribution GPL-3.0.

### Measured

The first version copied the whole 8 MiB RDRAM to a big-endian shadow and back
per task (16 MiB/task). That was the real cost: 127 tasks / 10 s, ~11.7k
frames/s, 64 under-runs.

The DMA in `sp_shared.h` is now **byte-swapped in place**: the guest byte at
address A is the runtime host byte at `A ^ 3`, so the shadow and both copies are
gone. Same 10 s focused run:

- **220 audio tasks** in 10 s, no interpreter fatal;
- interpreter time **0.4-1.1 ms/task**, **60k-126k steps** (`SCARS_RSP_PROFILE=1`);
- throughput **21,480 frames/s** vs the 22,050 Hz device, 44 ms queued;
- `audio_capture.pcm` 872,960 bytes;
- **109 under-runs remain** — with the interpreter at ~1 ms/task, these are the
  AI/audio-output queue pacing, not the interpreter or the shadow.

I then added an 8 ms AI-completion lead and stopped resetting `queued_total`
while a tail is still in the host queue. The count stayed **109**. The reason is
that `audio_out` counts `SDL_GetQueuedAudioSize() == 0` **before** queueing the
next frame; that is the **host SDL queue**, not the device. SDL's own
512-sample device buffer still holds ~23 ms of audio, so this is a queue-level
diagnostic, not necessarily an audible device underrun.

The measured supply is 21,824 frames/s vs the device's 22,050 (~1.0% short);
that is the game's AI task rate, not the interpreter. The HLE path has the same
class (44-88). A true fix would resample/rate-match the last 1% or change the AI
task pacing; the counter itself is not the interpreter gap.

### Notes

- The audio is the ucode's own MIXER/ENVMIXER/POLEF output by construction.
- The shadow swap is removed; only the 4 KiB DMEM is swapped per task.
- The next step for under-runs is `audio_out`/AI queue pacing, not the RSP.

---

## HANDOVER - resume here (session 15 end)

Working: boot, menus, cup select, race, Controller Pak saving, scheduler, and
HLE audio that is audibly plausible. The real-aspMain comparison proves the
saved voice buffers match (ADPCM/resample/ENVMIXER voice path) but the dry
master and final mix do not.

Open: the exact IMEM backend is implemented and runs (session 15), but its
8 MiB shadow + interpreter cost causes AI under-runs; optimize before making it
the default. The HLE still has the 0.2 mix correlation (level matched). Also
open: car-select tire offset (session 9, needs a reference frame); rare PI-DMA
crash (session 8).

**Do not re-open:** the Controller Pak detection chain (session 7), the
scheduler stall (session 8), the rumble `PFS_ERR_DEVICE` (session 10), or the
session-5 HLE tuning as if it were sample-accurate (session 12 supersedes it
with the interpreter measurement). Do not retry the generated-aspMain boot shim
without the combined boot+main image (session 14).

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks may be
edited (commit there first, then the superproject); measure before fixing.

---

## Session 16 - 2026-11-29 - exact audio paced by a real playback clock

### Root causes (measured, not guessed)

1. **AI completions were delivered on the VI cadence.** `send_pending_ai_completions()`
   ran only from the 60 Hz retrace thread, so a completion whose threshold fell
   just after a retrace waited up to 16.7 ms. With a 45 ms AI buffer and an 8 ms
   completion lead, about half the submissions saw an empty host queue:
   21,824 frames/s submitted, 109 under-runs in 10 s. Raising the lead to 24 ms
   removed the under-runs but grew the queue to 219 ms, confirming the
   delivery latency (not the sample rate) was the defect.
2. **`SDL_GetQueuedAudioSize()` is not the playback position.** SDL removes a
   chunk from the app queue when it hands it to WASAPI; those frames are still
   going to be played. The AI model over-estimated `played` by that hidden
   buffer, fired completions early, and the game answered by parking a
   150-220 ms cushion. Queued audio could not be paced correctly from that
   counter.
3. **SDL drains queued audio in `want.samples` chunks.** At 512 frames (23 ms)
   the callback could pull the whole app queue dry at the 8 ms completion point
   and pad the rest of the chunk with silence.

The device was **not** the problem. `SCARS_AUDIO_RATE_TEST=1` drained 5 s of
silence at 22050 Hz in 4.997 s: **22,062 Hz effective vs 22,050 requested
(0.05%)**. No resampling or device-rate change was needed.

### Implemented

- `audio_out.cpp`: callback device with an 8192-frame SPSC ring and an explicit
  `frames_written - frames_consumed` clock. The callback takes 128-frame chunks
  (5.8 ms at 22050); under-run frames are counted, not inferred. A 250 ms cap
  rejects a buffer instead of overwriting unread audio. `audio_out_queue()`
  returns the frames actually accepted.
- Runtime fork (`N64ModernRuntime`): a 1 ms AI-completion thread (VI pump kept
  as a backup), with `timeBeginPeriod(1)` so the sleep does not round to
  Windows' ~15.6 ms.
- `guest_hw.cpp`: queue the buffer **before** advancing the AI model, account
  only for accepted frames, protect the model with a mutex (AI thread, VI
  thread, RSP task thread), and use a 16 ms completion lead. The stale
  "buffers in flight / remaining" pacing log no longer re-locks the model.
- `rsp_interp.cpp`: per-task start/completion logs and a yield-loop watchdog
  (`SCARS_RSP_PROFILE`), so a task that never reaches BREAK is visible.

### Measured (exact backend, SCARS_RSP_INTERPRETER=1 SCARS_AUDIO_HLE=0)

68 s menu/music run, 1720 tasks, `SCARS_AUDIO_CAPTURE=1`:

| metric | value |
|---|---|
| captured audio | 1,498,208 frames / 67.95 s |
| supply | **22,048.5 frames/s** (22,050 = -0.007%) |
| task time (coverage on) | 0.39-2.88 ms, avg 1.28 ms |
| task time (shipping) | 0.4-1.1 ms |
| under-runs | 241 events, **all** in the 1.33 s Controller Pak load; none for the last 50 s |
| queue | 55-70 ms, 150-180 ms after the pak load |
| fatal / unsupported | none |

A second clean run reached VI 4080 (68 s), 1720/1720 tasks completed, no stall.
The supply over the active period matches the device; there is no pitch or
tempo drift, and no sample-rate conversion was added.

### Vector-op coverage

Runtime histogram from the 68 s run (COP2 low 6 bits): `VMULF, VMUDL, VMUDM,
VMUDN, VMUDH, VMACF, VMADL, VMADM, VMADN, VMADH, VADD, VSUBC, VSAR, VGE, VCL,
VAND, VXOR`; loads/stores `LSV, LLV, LDV, LQV, LRV` (and their store forms).
**VCL** was executed 448k times and **VCH** 807k times. **VCR** is implemented
(ported from cxd4) but the audio ucode did not reach it in this music. No
unsupported instruction, no crosscheck failure.

### Default decision

`SCARS_KYUJO_RSP` stays **OFF** by default. The exact backend is now real-time
stable in menu/long runs, but (a) enabling/distributing Kyujo makes the binary
GPL-3.0, and (b) a full race/cup play-through has not been driven end to end
(the menu input path is timing-sensitive). The default build remains the HLE
fallback, which also runs on the new callback clock. Run the exact path with
`-DSCARS_KYUJO_RSP=ON` + `SCARS_RSP_INTERPRETER=1 SCARS_AUDIO_HLE=0`.

### Still open (not introduced by this session)

- The game performs a synchronous Controller Pak load at ~10 s; the guest stops
  producing audio for ~1.33 s. The host ring is empty for that time. This is the
  guest's own stall, not an interpreter or pacing failure. Do not re-open the
  Pak chain (session 7/10).
- An intermittent guest stall still appears in some runs: VI origin static for
  >120 retraces, `T3` runnable in the running queue, `T4` waiting on the empty SP
  queue. Clean 66-68 s runs and early stalls (2-58 s) were both observed with
  and without the exact backend; it is the session-8 family, not an audio
  regression. Do not re-open it as part of audio work.

---

## HANDOVER - resume here (session 16 end)

Working: boot, menus, cup select, race, Controller Pak saving, scheduler, the
HLE fallback (default), and the optional exact-aspMain IMEM backend. The exact
backend now runs at the device rate with a true host playback clock: 68 s runs
show 22,048.5 frames/s supply and no steady-state under-runs or drift.

Open: driving a deterministic full race/cup with the exact backend (input
automation is timing-sensitive); the ~1.33 s Controller Pak load silence; the
intermittent session-8 guest stall; the HLE's remaining 0.2 mix correlation
(level matched); car-select tire offset (session 9); rare PI-DMA crash.

**Do not re-open:** the Controller Pak detection chain (session 7), the
scheduler stall (session 8), the rumble `PFS_ERR_DEVICE` (session 10), the
session-5 HLE tuning as if it were sample-accurate (session 12), or the
generated-aspMain boot shim without the combined boot+main image (session 14).
The AI interrupt is not a VI event: keep it off the retrace cadence.

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks are
committed first, then the superproject; measure before fixing. Enabling
`SCARS_KYUJO_RSP` makes the distribution GPL-3.0.

---

## Session 17 - 2026-11-29 - deterministic input script; race-length audio validation

### Input script

`SCARS_INPUT_SCRIPT` schedules controller pulses on the **game's retrace
counter**, not host time, so a sequence lands at the same point in every run:

```
<start>[-<end>]/<period>:<controls>:<hold-frames>
<start>:<controls>:<hold-frames>
```

Controls are case-insensitive and joined with `+`: `START`, `A`, `B`, `Z`,
`L`, `R`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `CUP`, `CDOWN`, `CLEFT`, `CRIGHT`,
plus analogue pseudo-names `SL/SR/SU/SD`. Holds under ~10 frames can fall
between the guest's input polls; use a repeating entry for menus. The runtime
exports `scars_vi_count()` for this (`N64ModernRuntime` commit `a0cffe8`).
`SCARS_INPUT_DEBUG=1` logs the button/stick value the guest actually read.

The stable cup sequence found by calibration is:

```
1200-1900/60:START:10          # title -> language -> cup, Start only
2400-20000/60:A:50             # A only once the race is running
```

**Do not press A during the cup/menu transition.** Every run that mashed A in
the menus had a high chance of an ACCESS_VIOLATION at the race load; the
Start-only path reached the race repeatedly. Start at/after ~frame 1200 is
needed (the title is not up earlier), and a single short Start pulse is often
missed, hence the repeat.

### Exact-backend race validation (measured)

159 s run with the script above, `SCARS_RSP_INTERPRETER=1 SCARS_AUDIO_HLE=0
SCARS_AUDIO_CAPTURE=1`:

| metric | value |
|---|---|
| captured audio | 3,505,808 frames / 158.99 s |
| supply | **22,050.49 frames/s** (22,050 = +0.002%) |
| buffers | 3956 (3737 x 1760 samples, 219 x 1984) |
| under-runs | **16 events / 1856 frames (84 ms)**, all in the first ~6 s |
| queue cap / fatal | 0 / 0 |
| capture | `build/windows-x64-release/bin/audio_capture.wav` (peak 32768, RMS 11644) |

This is the full race-length audio result: no drift and no steady-state
under-runs. A separate exact cup-race capture ran 107.87 s / 2625 buffers with
no fatal.

### Missing function fixed (game side)

The cup path called `0x80252160`; the recompiler answered `Failed to find
function at 0x80252160`. The address is the start of a real function that
Ghidra missed because it is reached only through a pointer. A ROM disassembly
shows the gap `0x80252160..0x80252D30` holds three functions, with prologues at
`0x80252160`, `0x802527C0`, `0x80252C58` and matching `jr $ra` returns at
`0x802527BC`, `0x80252C54`, `0x80252D28`:

| function | vram | size |
|---|---|---|
| `FUN_80252160` | 0x80252160 | 0x660 |
| `FUN_802527C0` | 0x802527C0 | 0x498 |
| `FUN_80252C58` | 0x80252C58 | 0x0D8 |

`tools/patch_symbols.py` adds these to the symbols TOML (idempotent); both
`tools/generate_aot.ps1` and the CMake `recompile` target run it before
N64Recomp. That fixed the first failure (function count 841 -> 844), but a
resumed cup run then hit a **second** missed handler at `0x80250048`.

The handlers are entries in a state table at ROM `0x802AC200` (found by
searching the ROM for the pointer values). The same table lists four more
functions Ghidra missed:

| function | vram | size |
|---|---|---|
| `FUN_802494F4` | 0x802494F4 | 0x29C |
| `FUN_80250048` | 0x80250048 | 0x1D8 |
| `FUN_80250688` | 0x80250688 | 0x5DC |
| `FUN_80250C64` | 0x80250C64 | 0x2B4 |

With all seven entries the function count is **848**; a 450 s rerun completed
with no `Failed to find function` and no crash.

### Exact run after the patch (measured)

| metric | value |
|---|---|
| captured audio | 10,792,320 frames / 489.45 s |
| supply | **22,050.00 frames/s** |
| buffers | 12,236 (12,016 x 1760 samples, 220 x 1984) |
| under-runs | 86 events / 10,240 frames (0.46 s), all early; none later |
| queue cap | 1 drop, no fatal |

The race was still running at 8 minutes (the no-steer car does not finish its
laps), so this validates the audio and the missing-function path, not a
completed race yet.

### Remaining blockers (game side)

1. **Random race-load ACCESS_VIOLATION.** About half of the runs that press A
   through the menus crash in generated game code at race start (different
   call sites each time). Start-only menus avoid it most of the time.
2. **The car does not finish without a real driving line.** Holding A keeps
   the clock and engine audio going, but with no steering the car never
   completes the laps. A first analogue steering entry
   (`2400-60000/180:SR:120,2520-60000/180:SL:60`) is supported but was not
   tuned to a track. A race that never finishes also never reaches the results
   screen, so a cup cannot advance by finishing yet.
3. **Retire works.** Pause then `DOWN x3`, `A`, `A` selects RETIRE; with the
   symbol patch the next round now loads instead of exiting. This is the
   deterministic way to walk the cup rounds until a driving line exists.

### Earlier blockers (kept for the record)

- `0x80252160` missing function: fixed above.
- VI-origin-only stall dump freezing healthy static screens: fixed by
  requiring the RSP counter to be static too and gating the dump behind
  `SCARS_STALL_DUMP=1`.

### Diagnostic fix

The VI-origin stall detector used to dump and then freeze a healthy game on a
static screen (the race results/pause screen keeps the same framebuffer while
music continues). It now requires the RSP counter to be static as well, logs a
single line, and only performs the heavy scheduler dump when
`SCARS_STALL_DUMP=1`. This is what allowed the 159 s and 10-minute runs to
finish instead of hanging at the first static screen.

---

## HANDOVER - resume here (session 17 end)

Working: boot, menus, cup select, race, Controller Pak saving, scheduler, HLE
fallback, exact-aspMain audio. Exact audio is validated over a 489 s run at
22,050.00 frames/s with 0.46 s of under-run (all early) and no drift. The
missing function `0x80252160` is fixed (three added symbols; 841 -> 844
functions). The deterministic input script reaches Carbon Cup/Aztec and drives
with A; retire advances cup rounds.

Open (game side, blocking a completed cup):
- a track-following steering entry (analogue stick support is in place) so the
  car finishes laps; a no-steer car runs indefinitely and never reaches the
  results screen;
- the random race-load ACCESS_VIOLATION when A is pressed through the menus.

Open (audio side): the HLE's 0.2 mix correlation (level matched); the exact
backend's post-load queue cushion is ~200 ms (no under-runs).

**Do not re-open:** the Controller Pak detection chain (session 7), the
scheduler stall (session 8), the rumble `PFS_ERR_DEVICE` (session 10), the
session-5 HLE tuning as if it were sample-accurate (session 12), the
generated-aspMain boot shim without the combined boot+main image (session 14),
or the AI interrupt as a VI event.

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks are
committed first, then the superproject; measure before fixing. Enabling
`SCARS_KYUJO_RSP` makes the distribution GPL-3.0.

---

## Session 18 - 2026-11-29 - audio content: exact backend collapses L/R

### Correction to session 17

Steering **does** work with W/A/S/D (the keyboard fallback maps them to the
analogue stick), **C** uses an item and **E** jumps. Races finish and the cup
progresses. The "the car never finishes" result was my no-steer automation,
not the game; a full cup was not reached because the script did not drive.

### Measured: the exact output is mono and clipped

Same deterministic run (`1200-1900/60:START:10,2400-60000/60:A:50`), first
60 s of exact audio versus 44 s of HLE audio:

| | exact | HLE | reference |
|---|---|---|---|
| RMS | 0.268 | 0.067 | 0.079 |
| peak | 1.000 (0.47% clipped) | 0.829 | 0.540 |
| L/R correlation | **1.000** | 0.321 | 0.600 |
| spectral flatness | 0.518 | 0.546 | 0.026 |
| zero-crossing rate | 0.162 | 0.186 | 0.090 |

The exact L/R are effectively the same signal (mean |L-R| = 50, ~0.15% FS)
and the mix is ~12 dB hotter than the HLE. That is the "wrong sounds": mono,
overloaded and clipping.

### Where it collapses

The aspMain command list is correct. The state table/decoded commands show:

- `ENVMIXER` sources at DMEM `0x0A00` (R) and `0x0B40` (L) are **stereo**:
  correlation 0.68-0.71, right RMS ~40% higher (the real mix).
- The `INTERLEAVE` command (`0x0D`) has `inR=0x440`, `inL=0x580` — distinct
  buffers, so the game asks for stereo.
- The **interleaved output** at DMEM `0x700` (SETBUFF out = 0x140) is already
  **mono**: L/R correlation 0.995-0.9997, equal RMS.

So the exact ucode's INTERLEAVE stage is collapsing the two source buffers
under the interpreter, before the RDRAM DMA or the host playback. The scalar
store trace of that handler shows an initial SSV clear of `0x5C0..`; the
interleave's own writes are vector stores (not yet captured in the trace).
The next step is to trace/compare those vector stores (SQV/SDV/SSV) in the
0x0D handler and fix the interpreter's access form, then re-measure.

`tools/audio_compare.py` cannot prove this alone because the 40 s reference is
a different passage; the exact-vs-HLE comparison and the DMEM dumps are the
evidence above.

### Diagnostics left in the tree

`rsp_cpu.c`, behind environment variables and off by default:

- `KYUJO_RSP_HOOKS=1`: command log + DMEM dumps.
- `SCARS_RSP_DUMP_INTERLEAVE=1`: dumps the two 0x0D source buffers and the
  interleaved 0x700 chunk.
- `SCARS_RSP_TRACE_STORES=1` / `SCARS_RSP_TRACE_VSTORES=1`: scalar/vector
  store traces after a 0x0D command.

---

## HANDOVER - resume here (session 18 end)

Working: boot, menus, cup, race (WASD steering, C item, E jump), Controller
Pak, scheduler, HLE audio, and the optional exact-aspMain backend. The missing
state-handler functions are recompiled (function count 848). Exact audio is
paced correctly (489 s at 22,050.00 frames/s, 0.46 s of under-run, no drift)
but is **not content-correct yet**: the exact interleave output is mono and
~12 dB hot/clipped versus the HLE.

Next: trace the 0x0D INTERLEAVE handler's vector stores (addresses 0x700+),
compare its output to the two ENVMIXER buffers (0xA00/0xB40), fix the
interpreter's vector load/store form, then re-run the exact-vs-HLE capture.
The HLE remains the default/plausible path.

**Do not re-open:** the Controller Pak detection chain (session 7), the
scheduler stall (session 8), the rumble `PFS_ERR_DEVICE` (session 10), the
session-5 HLE tuning as if it were sample-accurate (session 12), the
generated-aspMain boot shim without the combined boot+main image (session 14),
or the AI interrupt as a VI event.

**Constraints:** unchanged - `thirdparty/rt64` untouched; runtime forks are
committed first, then the superproject; measure before fixing. Enabling
`SCARS_KYUJO_RSP` makes the distribution GPL-3.0.

---

## Session 19 - 2026-11-29 - exact audio: interleave is correct; the 0x700 dump was wrong

### Correction to session 18

The `0x0D` INTERLEAVE handler is **not** writing at DMEM `0x700`. Its SETBUFF
`out` is `0` for the AI chunks (`08 08000000 000000xx`), so the handler writes
at `0x5C0 + out = 0x5C0`; the following `SAVEBUFF` copies `0x5C0` to the AI
buffer (`0x38980`, ...). The old diagnostic read `0x700` (the *next* chunk's
staging area / stale data), which is why it looked mono. Dump the output after
the handler returns (IMEM `0x404`), not at `0x700`.

### The interleave, LQV/SSV and DMA are correct

- Handler: ROM text `0x30C`..`0x384` -> IMEM `0x38C`..`0x404`; table entry
  `0x138C` for opcode `0x0D` (verified live at the dispatcher, IMEM `0x108`).
- The two `LQV`s load `0x5C0+inR = 0xA00` and `0x5C0+inL = 0xB40`; a run with
  non-silent, distinct sources produced a correct stereo output at `0x5C0`
  (L/R correlation 0.65-0.76, out even/odd identical to the sources).
- The 16 `SSV`s alternate `vt=1/vt=2`, elements `0,2,..,14`, offsets `0..15`:
  `out[2i]=R[i]`, `out[2i+1]=L[i]`. `sp_dma_copy` then copies `0x280` bytes to
  RDRAM (`dram=038980..039880`), and `osAiSetNextBuffer` receives exactly those
  buffers (`0x36980/0x38980/0x3A980`, 3968 bytes). Nothing is misplaced.
- The two loaded vectors are identical only when `0xA00` and `0xB40` are
  identical: the collapse is upstream of INTERLEAVE.

### Where the collapse really is

The exact mix arrives at the interleave already near-mono:

- The entry param block (`t8=0x360`) is `in/out/count` plus `aux_in/aux_L/aux_R`.
  For the race voice: `out=0x0A40`, `aux_L=0x0CC0`, `aux_R=0x0E00`, dry
  `+6=0x0955`, `+8=0x0937` (1.3% apart).
- The `0x0A` window-copy handler (ROM text `0x38C`, IMEM `0x40C`) copies
  `aux_R -> aux_L` (`0A000800 06C00040`): it makes the two main-bus inputs
  equal before the two `0x0C` MIXERs read them. Skipping this handler raises
  the captured L/R correlation from **0.9999 to 0.9292** (same deterministic
  script), so it is a major contributor to the mono image.
- The dry L/R leave the `ENVMIXER` only ~0.02-0.03% apart even though the
  parameter block's left/right dry amounts differ by ~1.2%, i.e. the exact
  envelope/mix path is also collapsing the two channels. The HLE does not use
  that parameter block at all: it applies the SETVOL slots (`0x955/0x937`) and a
  fixed 0.24 reverb return, so it stays stereo.

The interpreter's load/store decode is not the fault. Verified against the
reference (cxd4 `su.c`) and the ROM's actual forms: `LSV/SSV` (e=14),
`LLV/SLV` (e=0, off*4), `LDV/SDV` (off*8), `LQV/SQV` (off*16, byte element),
`LRV/SRV` (off*16, right-aligned `addr&15`; the POLEF state uses `base-2`
steps, e.g. `0x4DE`, so it is not a no-op). The live dispatch table maps
`0x0D -> 0x138C` (interleave), `0x09 -> 0x1328` (SETVOL), `0x0A -> 0x140C`
(window copy), which is consistent with the ROM text.

### Tooling fixed

`tools/rsp_verify/main.c` was byte-swapping RDRAM before handing it to the
interpreter, but `sp_dma_copy` expects the runtime's host word-swapped layout
(`guest byte A = host byte A^3`). With RDRAM double-swapped, the boot ucode
DMA loaded garbage and the verifier aborted at IMEM `0x080`. RDRAM now stays
in the host layout and the verifier runs the real task to BREAK (~121k steps).
The same task then shows the exact DMEM `0xA00/0xB40/0xC80/0xDC0` all equal
(near-mono) while the HLE's four buffers are distinct.

### Status (honest)

Not fixed yet. The interleave, the 16 SSV stores, the DMA and the
`osAiSetNextBuffer` buffer all check out; the mono image is produced by the
game's own `0x0A` window copy plus the `ENVMIXER` envelope/mix. The next step
is the `ENVMIXER` envelope arithmetic (the parameter block at RDRAM
`0x58090/0x580E0`; its last quad holds the dry/aux amounts), not the vector
load/store forms. The HLE was the default/plausible path at that time; session 20
supersedes it: the recompiled real `aspMain` is the default and the HLE is
fallback-only (it has known pitch/aux bugs).

---

## Session 20 - 2026-11-29 - recompiled aspMain is the default; HLE is fallback-only

### RULE: do not use the HLE

The HLE is a re-implementation, not the real ucode, and it has two known content
bugs:

- `SCARS_AUDIO_HLE_PITCH_SCALE=0.689` makes the music flat/slow; the real ucode
  uses the game's pitch word verbatim.
- `SCARS_AUDIO_HLE_AUX_GAIN=0.24` (a fixed reverb return) reads as a second,
  slightly delayed copy of the music ("two audio playing through each other").

Its stereo image is synthetic. Do not use the HLE for listening, validation, or
as the reference. It is kept only as a last-resort fallback if the recompiled
task fails.

### The recompiled aspMain is the default (and stable)

The audio now runs the real microcode through RSPRecomp (`scarsAspMain`), the
same route DKR uses. DKR is **not** an HLE game: it recompiles the real
`aspMain` (`runtime-recomp/RecompiledRSP/aspMain.cpp` + `GetRspMicrocode`).

Root cause of the earlier race crash/artifacts: the main aspMain branches into
the boot ucode's low 0x80 bytes (DMA-wait/refill/halt at hardware
`0x028/0x02C/0x03C/0x058/0x064/0x07C`). Recompiling the main alone left those
targets undefined, and the label workaround made them exit with
`UnhandledJumpTarget`; at the race load that aborted the audio task and
corrupted the shared RDRAM.

Fix:

- `tools/build_rsp_image.py` builds the post-boot IMEM image: boot low page at
  file `0x000..0x07F`, main at `0x080..0xFFF`, with file `0x00` patched from the
  boot cold entry `j 0x064` to `j 0x080`.
- `recomp/rsp/aspMain.toml` uses `text_address = 0x1000` (link = 0x1000 +
  hardware PC), so the entry is the main at `0x1080` and every boot-page branch
  resolves to real code.
- The runtime has DKR's zero-command guard (`data_size == 0` -> empty task ->
  `Broke`).
- `get_trace_rsp_microcode` (`src/runtime/trace_backend.cpp`) prefers the
  recompiled ucode by default. `SCARS_AUDIO_HLE=1` or `SCARS_RECOMP_AUDIO=0`
  selects the HLE fallback; `SCARS_RSP_INTERPRETER=1` selects the Kyujo
  interpreter.

### Measured

Deterministic script `1200-1900/60:S:10,2400-60000/60:A:50`, recompiled default,
75 s:

| metric | value |
|---|---|
| crash / ACCESS_VIOLATION | none |
| captured | 1,623,360 frames |
| RMS | 0.0787 |
| peak | +20030 / -20970 (no clipping) |
| L/R correlation | 0.9976 |

The recompiled output is near-mono for this game state. That is what the real
ucode computes here; the HLE's wider stereo is synthetic. Do not "fix" this by
switching to the HLE. If the retail mix should be wider, the remaining work is
the per-voice `ENVMIXER` parameter block / SETVOL timing feeding the ucode, not
the recompiler.

### Commits

- `4e56c5b` recompiled aspMain runs (main-only 0x1080, default).
- `080bdf0` temporary HLE default (reverted).
- `ded2a60` restore the recompiled default (the good-sounding config).
- `382e977` boot-page + main combined image (ABI fix; no more race crash).

### Do not re-open

The Controller Pak chain (session 7), scheduler stall (session 8), rumble
`PFS_ERR_DEVICE` (session 10), session-5 HLE tuning as sample-accurate
(session 12), or the AI interrupt as a VI event.

---

## Session 21 - 2026-11-29 - Nintendo Switch target builds and boots under Eden

### Result

- `cmake --preset switch && cmake --build --preset switch` produces
  `build/switch/scars.nro` (21.1 MB; the exact size varies with the git-describe version string) on Windows, natively: no WSL/Linux
  host is needed for RT64's shaders any more.
- The NRO boots under Eden v0.2.1 to the game loop: ROM accepted, guest
  threads 1/3/4 running, recompiled graphics and audio tasks, VI cycling
  framebuffers, 22050 Hz AI audio. This is the **headless (trace renderer)**
  path; NXVK cannot run on Eden.
- Console/RT64 validation is still open (no console was used in this session).

### What changed

Build system:

- The NRO packaging command moved from the root `CMakeLists.txt` into
  `src/runtime/CMakeLists.txt`; `add_custom_command(TARGET scars)` must live in
  the directory that creates the target. The `elf2nro` arguments are unquoted:
  `--nacp=${...}` / `--icon=${...}` (CMake's `VERBATIM` quotes them; embedded
  quotes made elf2nro fail with "Failed to open input icon!").
- Switch SDL2 resolved with `find_package(SDL2 REQUIRED MODULE)`; devkitPro's
  toolchain prefers config packages and its switch SDL2 config hard-codes
  `/opt/devkitpro`.
- Host tools: `cmake/SwitchPlatform.cmake` builds `file_to_c` with the host
  generator into `build/switch/switch-host-tools` and RT64 imports it;
  `cmake/switch/HostShaders.cmake` selects the host DXC for RT64/plume.
- RT64 window/backend: `RT64_SDL_WINDOW_VULKAN` is off on Switch. A project TU
  (`src/runtime/switch/switch_rt64_window.cpp`) replaces
  `rt64_application_window.cpp` and presents into `nwindowGetDefault()`.
- `cmake/ScarsRt64.cmake` patches the RT64 target after `add_subdirectory`:
  plume sees `VK_USE_PLATFORM_VI_NN`, links `nxvk::nxvk`, and the window TU
  replaces the desktop one.
- `cmake/ScarsGeneratedPayload.cmake` repeats `ultramodern librecomp
  scars_generated` for GNU ld (strict archive order); `SCARS_GENERATED_OPTFLAGS`
  keeps implicit `_recomp` declarations a warning under GCC 14+.
- n64recomp: the host executables and `LiveRecompTest` are not cross-built for
  Switch; `LiveRecomp` still builds because librecomp links it.

Runtime:

- `src/runtime/switch/` adds the applet/VI glue, the platform compat shim
  (`mmap`/`mprotect`, `timegm`, `dlfcn`, POSIX gaps, EGL stubs), the NFD stub,
  and the RT64 VI window.
- `guest_mmio.cpp` maps the guest MMIO windows on Switch too (the allocation is
  already read/write), and preloads the KSEG1 ROM alias.
- Fixed profile `sdmc:/switch/scars`; the ROM is looked up there and in
  `data/`.
- Input: libnx pad API; SDL is initialised with audio+events only, because its
  Switch joystick driver is tied to the video subsystem and crashed in
  `padUpdate` (null HID state). A deterministic script can be supplied in
  `sdmc:/switch/scars/input-script.txt` (same syntax as `SCARS_INPUT_SCRIPT`).
- Audio: on Switch the device is opened lazily at the game's real rate. Opening
  the dummy 48000 Hz and then closing/reopening at 22050 stalled the console
  audio driver under Eden.
- Null renderer: `SCARS_RENDERER_NULL` or `sdmc:/switch/scars/headless.txt`
  selects the trace renderer. It is the only renderer Eden can run.

Runtime fork (`thirdparty/N64ModernRuntime`, commit `8084d6e`):

- `addresses.hpp`: 800 MiB allocation window on Switch. The game reads AI_LEN
  inline (`0xA4500004` -> RDRAM offset `0x24500000`) and the KSEG1 cart alias
  (`0xB0000000` -> `0x30000000`), so the mapping must cover those windows even
  though the emulated console has 4 MiB. 64 MiB (the reference port's choice)
  aliases the windows and corrupts the AI model.
- `mods.cpp`: no dynamic loader on Horizon; data-only mods still load.
- `lightweightsemaphore.h`: `__SWITCH__` is a POSIX platform.
- `error_handling.cpp`: `_Exit` instead of `std::quick_exit`.
- `threads.cpp`: no-op thread name/priority.
- `timer.cpp`: **do not call `pthread_detach` on Switch**. It blocks under Eden
  while the timer thread is already running; the thread is left joinable for
  the process lifetime. This was the difference between "stuck after gfx
  thread initialised" and a full boot.

RT64: `patches/rt64/switch-rt64.patch` (applied by
`tools/prepare_switch_rt64.ps1`, marker `thirdparty/rt64/.scars-switch`).
It covers RT64's SDL2 module lookup, `file_to_c` import, thread API, RGBA8 VI
swapchain and VI pipeline, ImGui display size/null window guard, the nfd stub
platform, and plume's VI surface / `volkInitializeCustom` / surface capability
handling.

### Eden findings (traps)

1. **`[Debugging] use_gdbstub=true` pauses every launch at the entry point.**
   The UI stays on "Launching...", no constructors run, and no guest log
   appears. Set it to `false`. Connecting GDB and `continue` also releases it.
2. `eden-cli.exe` on this install prints nothing (even `-v`/`-h`) and its
   frontend stalls; `eden.exe -g <nro>` works.
3. NXVK cannot run under Eden (it drives the real Tegra GPU via Horizon
   ioctls). The RT64 path therefore stalls at `CreateVulkanInterface` under
   Eden; use the null renderer there.
4. The `-Wl,--wrap=pthread_create` class of experiments still crash before
   `main`; do not revisit.

### Verified evidence

- Configure/build on Windows, exit 0: `build/switch/scars.nro` 21,141,701 B from a clean build.
- Eden v0.2.1, `scars.nro` + `scars.z64` + `headless.txt` on the emulated SD
  card. `scars-log.txt` shows:

```text
[scars] validating ROM 'sdmc:/switch/scars/scars.z64' (XXH3-64 0x4C035BA764A51971)
[scars] renderer: headless trace (no GPU)
[scars] osTvType = 0 (PAL Europe release)
[scars] mapped SP/DP/MI/VI/AI/PI/SI registers ... offset 0x24000000
[scars] cart ROM alias preloaded with 1048576 bytes
[scars] guest thread start: id=1 ... id=3 ... id=4 ...
[scars] guest AI sample rate = 22050 Hz
[scars] display list #1: type=1 ucode=0x8026F5C0 ...
[scars] status: vis=960 gfx=756 rsp=207 audio=207 ai_len=4032 ai_done=205 fb_avg=42
```

- With `input-script.txt` = `1200-1900/60:S:10,2400-60000/60:A:50`, the Start
  pulse at VI 1200 produced a new RSP task; A pulses are logged. The full race
  sequence was not confirmed under Eden (audio task counters stop after the
  transition; see open items).

### Commands

```powershell
powershell -ExecutionPolicy Bypass -File tools/prepare_switch_rt64.ps1
cmake --preset switch
cmake --build --preset switch

# Eden (GUI; the CLI frontend is broken on this install)
$dest = "$env:APPDATA\Eden\sdmc\switch\scars"
Copy-Item build\switch\scars.nro $dest -Force
Copy-Item data\scars.z64 $dest -Force
Set-Content "$dest\headless.txt" "1"
# qt-config.ini: [Debugging] use_gdbstub=false
& "C:\Program Files\Eden\eden.exe" -g "$dest\scars.nro"
```

### Open items

- Console run: RT64/NXVK first frame, dock/undock swapchain rebuild, pad
  mapping, audio output.
- Audio after menu transitions under Eden: RSP/AI counters stop; needs a
  console run to separate emulator timing from a defect.
- Sparse RDRAM window instead of committing 800 MiB.
- Frame pacing (60 Hz VI vs 50 Hz PAL game) is still the Phase 5 item.
- `tools/prepare_switch_rt64.ps1` is generated against the RT64 tree the PC
  build uses (commit `6f1c2d9` + the reference port's changes); a pristine
  upstream RT64 checkout needs re-basing the patch.

### Commits

- `thirdparty/N64ModernRuntime` `8084d6e` Switch address space, thread API,
  semaphores, timer detach.
- `thirdparty/n64recomp` `6e25f7f` do not cross-build host tools for Switch.
- Superproject 53af511: build-system/platform/port changes, patch +
  preparation script, docs.

### Do not re-open

The session 20 audio verdict. The Switch port does not change the PC audio
route: the recompiled `aspMain` remains the default.

---

## Session 21 addendum - 2026-11-29 - first console launch: sparse guest mapping

The first console run of `sdmc:/switch/scars/scars.nro` logged:

```text
[scars] switch memory: total=3285 MiB used=3281 MiB heap=0x4+0 MiB aslr=0xC+0 MiB applet=0
[scars] validating ROM 'sdmc:/switch/scars/scars.z64' (XXH3-64 0x4C035BA764A51971)
[scars] SDL 2.0.14 ready
[scars] starting recomp: allocating guest memory
[scars] MESSAGE BOX: Failed to allocate memory!
```

and `mmap.log`:

```text
reserved 0x32000000 bytes at 0x48c6850000
map region 0x0+0x2000000 FAILED (svcMapMemory 0xDC01)
```

`0xDC01` = `MAKERESULT(1, 110)` = **KernelError_InvalidMemoryRange**. The
800 MiB flat `aligned_alloc` cannot be satisfied by the applet heap, and
`svcMapMemory` only accepts destinations in the **stack region** (libnx mirrors
thread stacks there). The ASLR region is rejected.

Fix (`thirdparty/N64ModernRuntime` `300067d` and superproject `2d51fe1`):

- `mmap` reserves the 800 MiB span with `virtmemFindStack` (not
  `virtmemFindAslr`) and backs only:
  - 32 MiB at offset 0 (RDRAM + librecomp heap),
  - 16 MiB at `0x24000000` (SP/DP/MI/VI/AI/PI/SI registers),
  - 8 MiB at `0x30000000` (KSEG1 cart alias).
- `recomp::mem_size` is 32 MiB on Switch, so `init_heap` stays inside the
  backed window.
- `mmap.log` records the reservation and each region; `scars-log.txt` starts
  with the applet memory layout and the status line includes `dev_frames`.

The same sparse mapping boots under Eden (mmap.log shows all three regions
mapping at a stack-region base). The console retest is pending: the FTP server
was refusing connections when the new NRO was ready to upload.

### Eden audio note (not port-specific)

The AI audio task chain can stop at RSP task #3 under Eden
(`ai_done=0`, `dev_frames` frozen). This reproduces with the old flat 800 MiB
build too, so it is an Eden SDL-audio timing issue; it does not track the
mapping change. Console audio is still unvalidated.

### Addendum 2 - NXVK crash: pkg-config link order

With the sparse mapping fixed, the console reached RT64/NXVK and crashed inside
`RT64::Application::setup`. Atmosphère crash reports
(`/atmosphere/crash_reports`) pointed at:

```text
PC = 0x0
LR = wsi_device_init
Stack: nvk_init_wsi -> nvk_physical_device_create ->
       nvk_enumerate_physical_device -> enumerate_physical_devices ->
       vk_common_EnumeratePhysicalDevices ->
       plume::VulkanInterface::VulkanInterface ->
       plume::CreateVulkanInterface -> RT64::Application::setup
```

`nvk_init_wsi` stores `get_fence_syncpt`/`get_scanout_params` callbacks into
`wsi_device`, but `wsi_device_init` branched to NULL while the dispatch
trampolines (`vk_tramp_GetPhysicalDeviceProperties`, ...) sat in registers.
`stderr.log` showed NXVK starting normally, then nothing.

Cause: `cmake/switch/FindNXVK.cmake` split the `nxvk.pc` `Libs:` into
`target_link_options` and `target_link_libraries`. `--whole-archive`,
`--start-group` and `-u vk_icdGetInstanceProcAddr` were emitted **before** the
objects/libraries, so `libnvk.a` was linked selectively and the ICD dispatch
table had null entries. The reference port keeps the `.pc` sequence as one
ordered link list; ours now does the same:

```text
-Wl,--whole-archive -lnvk -Wl,--no-whole-archive
-Wl,--start-group -lnvk_support -lz -lexpat -Wl,--end-group
-Wl,-u,vk_icdGetInstanceProcAddr -Wl,--gc-sections
```

`scars.nro` grows from 21,141,701 to 21,235,909 B (more NXVK objects pulled from
the archive), which is the expected effect of `--whole-archive`.

Also added for diagnosis: RT64 setup progress lines and `stdout.log`/
`stderr.log` mirrors on the SD card. `stderr.log` confirms NXVK loads:

```text
WARNING: NVK is not a conformant Vulkan implementation, testing use only.
MESA: info: shader cache: sdmc:/switch/.mesa_shader_cache/....bin, 410 entries
```

Console retest of the ordered link is pending (FTP drops when the crashed
process leaves the homebrew loader).

---

## Session 22 - 2026-12-13 - the last missed handler: a delay-slot off-by-four

### Direction

The Switch port is on hold: the game will be streamed to the console from the PC
build instead. The Switch diagnostics from the last session are committed
(`c5163df` plus the runtime submodule `adaf662`). Work returns to the PC
corpus, with "the whole game playable" as the goal.

### Audit of the recompiled function map

The corpus covers every direct branch and `jal` target: N64Recomp fails the
build on any branch outside a listed function, and it builds. The only way a
game function can be missing is an indirect call through a pointer table that
Ghidra did not follow. Auditing the ROM for every 32-bit word that points into
the code section, and for every `lui`/`addiu` materialisation of a code
address, leaves only one such table in use by the game: the state-handler table
at `0x802AC200`.

The handlers that mattered were already added by `tools/patch_symbols.py`
(`FUN_802494F4`, `FUN_80250048`, `FUN_80250688`, `FUN_80250C64`,
`FUN_80252160`), but the last two entries were four bytes early:

| table entry | had been listed as | real entry |
|---|---|---|
| `0x802AC25C` = `0x802527C4` | `FUN_802527C0` (a `nop` delay slot) | `0x802527C4` |
| (next handler) | `FUN_80252C58` (a `nop` delay slot) | `0x80252C5C` |

The word at `0x802527C0` is the delay slot of `FUN_80252160`'s final
`jr $ra`; `0x80252C58` is the delay slot of `FUN_802527C4`'s return. The main
loop (`FUN_8024e8f0`) loads each queued handler and calls `FUN_802535f4`, which
is `jalr $a0` and therefore `LOOKUP_FUNC`; the runtime lookup is an exact
address match (`librecomp/src/overlays.cpp`, `get_function`). With the old
boundaries the game would exit with `Failed to find function at 0x802527C4`
when state 6 pushed that handler:

```c
// funcs_7.c, around 0x8024EF20 (inside FUN_8024ec00)
FUN_80247a1c(rdram, ctx);
ctx->r16 = 6;                     // addiu $s0, $zero, 0x6
...
ctx->r3 = MEM_W(ctx->r1, -0X3DBC); // table[17 + 6] = table[23] = 0x802527C4
MEM_W(0X0, ctx->r2) = ctx->r3;     // push onto 0x802BD998
```

### Fix

`tools/patch_symbols.py` now lists `FUN_802527C4` (`0x498`) and
`FUN_80252C5C` (`0xD4`) and migrates a TOML produced by the old script instead
of adding a second copy. `FUN_80252160` grew to `0x664` so its own delay slot
is inside the function. Regenerating gives the same 848 functions with:

```text
{ .func = FUN_802527C4, .offset = 0x000523C4, .rom_size = 0x00000498 },
{ .func = FUN_80252C5C, .offset = 0x0005285C, .rom_size = 0x000000D4 },
```

Verified on the PC build: `N64Recomp` reports 848 functions, `scars.exe`
relinks, and a 22 s headless run (`SCARS_RENDERER_NULL=1`) reaches VI 1200 with
no `Failed to find function` and a healthy status line.

### Code that is still not in the function map (and why it is not a call target)

- `0x8026F5C0..0x802729D0`: the RSP microcode images (F3DEX2 graphics at
  `0x8026F5C0`, `aspMain` at `0x80271BB0`), not CPU code.
- `0x80275240..0x80275B90`: libultra's exception handler (`__osException`
  prologue/restore). The runtime owns exceptions; the game never calls it.
- `0x8020043C..0x802011A8`: boot data (float/constant tables, display-list
  pointers).
- `0x8020E898`, `0x8023A3C0`, `0x80277460`, `0x8027781C`, `0x8027AF18`,
  `0x8027E060` and the tiny 4-16 byte gaps: unreferenced leaf code or
  epilogue/alignment fragments. No literal pointer, `lui`/`addiu` pair, branch
  or `jal` in the ROM reaches them.

### Next

Play through with the patched build: finish a race, walk the cup rounds with
RETIRE, and check the new handlers run. Any remaining miss still surfaces as
`Failed to find function at 0x...` in `scars-log.txt`; the address is the first
thing to add to `patch_symbols.py`.

---

## Session 23 - 2026-12-13 - 1920x1080 / 16:9 presentation

The PC build becomes the thing that is streamed, so the presentation defaults
moved from a 960x720 window rendering at 1x to 1920x1080 with RT64 expanding
the 4:3 source to 16:9.

### Changes

- `sdl_frontend.cpp`: window defaults to **1920x1080** (`SCARS_WINDOW_WIDTH` /
  `SCARS_WINDOW_HEIGHT`), optional borderless fullscreen (`SCARS_FULLSCREEN=1`),
  and `SDL_HINT_WINDOWS_DPI_AWARENESS=permonitorv2` before `SDL_Init` so the
  client area really is 1920x1080 physical pixels on a scaled desktop.
- `rt64_renderer.cpp`, new `configure_video()` (called from `main` before
  `recomp::start`): sets `ar_option = Expand` and `res_option = Auto`.
  - Expand makes RT64 widen the projection (x row) instead of stretching the
    image; a 16:9 window therefore shows a wider field of view.
  - Auto maps to `WindowIntegerScale`, which renders at least one pixel per
    window line from the real VI height (5x for a 240-line PAL frame at 1080p,
    i.e. 2133x1200 internal, downsampled to the 1920x1080 swapchain).
- Overrides: `SCARS_ASPECT=original` (4:3), `SCARS_RES_SCALE=<n>` (exact RT64
  manual multiplier), `SCARS_MSAA=2|4|8` (default off; the integer-scale render
  already supersamples).

`apply_config` honours `SCARS_RES_SCALE` as RT64 `Manual` resolution; unset
keeps the ultramodern option.

### Verified

```text
[scars] video: 16:9 expand, window integer scale, window 1920x1080, msaa=0
[scars] window created (1920x1080 windowed, pixels 1920x1080), SDL window id 1
[scars] RT64 config: api=0 msaa=0 res=2 ds=0 ar=1 hpfb=0 rr=0 rr_manual=0 wm=0 hr=0
```

A DPI-aware `GetClientRect` on the game window returns **1920x1080** (window
1944x1144 including the title bar). Screenshot captured at
`%TEMP%\opencode\scars-1080p.png`. The Switch target is untouched: its window is
the libnx VI window and the same Expand/Auto config is correct for 16:9.

---

## Session 24 - 2026-12-14 - presentation locked to 60 with interpolation

### Decision

The PC build is streamed at 60, so presentation is locked to 60 fps rather than
following the monitor. The guest keeps its own tick (30 Hz today; one frame per
2 VI retraces, `osViSetEvent(..., 2)` at `0x80213960`); the extra frames are
RT64's interpolated 3D transforms, so physics, timers, race clock, audio and
saves are untouched.

### Changes

- `configure_video()` (rt64_renderer.cpp) now sets `rr_option = Manual`,
  `rr_manual_value = 60`. `SCARS_FPS=display` follows the monitor,
  `SCARS_FPS=original` restores the old game-rate presentation (no
  interpolation), and `SCARS_FPS=<n>` locks another rate.
- `apply_config` maps `RefreshRate::{Original,Display,Manual}` through instead
  of hardcoding `Original`/50.
- Interpolation itself needs no switch: RT64 enables `lerpDesc` for every draw
  call by default and turns on `generateInterpolatedFrames` when the target rate
  is above `workload.viOriginalRate`. With the 60/2 divider that is 30, so a
  60 target produces the in-between frames.

### Verified

Log:

```text
[scars] video: 16:9 expand, window integer scale, window 1920x1080, msaa=0, fps=60 (interpolated frames)
[scars] RT64 config: api=0 msaa=0 res=2 ds=0 ar=1 hpfb=0 rr=2 rr_manual=60 wm=0 hr=0
```

PresentMon 2.6.1 console capture (12 s, 689 presents):

| metric | value |
|---|---|
| presents | 689 / 12.1 s |
| median `MsBetweenPresents` | 16.607 ms -> **60.22 fps** |
| mean | 16.725 ms -> 59.79 fps |
| middle-80% bucket | 577 of 579 in 12-20 ms |
| present mode | `Composed: Flip`, `SyncInterval=0`, `AllowsTearing=0` (no tearing) |

PresentMon was installed for the measurement (`winget install
Intel.PresentMon.Console`); it is a diagnostic only, not a build dependency.

### Notes

- 2D/HUD/menu-transition content still updates at the game's 30 Hz tick; only
  matched 3D draw calls get sub-frame motion.
- The base rate is still the port's 30, not the PAL 25. Fixing that
  (`ultramodern` VI thread at 50 Hz and RT64's `// TODO: PAL support` in
  `VIHistory::logicalRateFromFactors`) is a separate change; interpolation would
  then run 25 -> 60.
- The same default applies to the (on-hold) Switch build; if it resumes, the
  extra frames at 2133x1200 internal are likely too heavy for the Tegra and
  should be PC-only.

---

## Session 25 - 2026-12-17 - RT64 interpolation bounds guards; race-length check

### Race test findings (60 fps lock)

The race test (`SCARS_INPUT_SCRIPT` title Start, then A; and a pause/DOWN x3/A/A
RETIRE run) confirmed:

- the race renders at 1920x1080 / 16:9 (`final_race.png`), and a RETIRE advances
  the cup round (transition screens, then the next track) without
  `Failed to find function` - the Session 22 handler fix holds;
- with interpolation on (default 60), RT64 crashed with an ACCESS_VIOLATION in
  its frame-matching/interpolation code. With `SCARS_FPS=original` the same
  85 s session ran to completion with no crash.

### Crash 1 - ProjectionProcessor::processScene

`prevTransformIndex` from `frameMap.workloads[...].viewProjections` was
dereferenced into `prevWorkload.drawData.{view,proj}Transforms` after the
previous workload had been recycled with fewer transforms. Guard: skip
interpolation for that projection when the index is out of range (logs
`RT64: interpolation skipped, prevTransformIndex ...` once, up to 8 times).
This guard did fire in practice (`prevTransformIndex 2 out of range (view 1,
proj 1)`), so it is a real OOB, not a theoretical one.

### Crash 2 - GameFrame::matchScene

The scene map is sized from the scene's first workload but indexed with
`curProj.transformsIndex` / `prevProj.transformsIndex` from every projection in
the scene. A scene spanning workloads with different transform counts wrote past
the vector (0xC0000005 write in `RigidBody::updateDecomposition`). Guard the
three accesses with the map's size; skip projections that fall outside.

### Delivered

- `patches/rt64/interpolation-bounds-guard.patch` (both files; applies cleanly
  to clean RT64 `6f1c2d9`).
- `tools/patch_rt64.ps1` - idempotent apply script (checks both guards; refuses
  a partially guarded tree). RT64 is fetched/gitignored, so this is how the fix
  survives a re-fetch.
- README: PC requirement mentions `tools/patch_rt64.ps1`.

### Verified

- Patch applies to a clean `6f1c2d9` worktree (`git apply --check` exit 0).
- Rebuilt `rt64.lib` + `scars.exe`; three 70 s sessions at the default 60 fps
  lock (title, race with held A) exited with `exited_early=False`, no crash
  stack, no lookup failure; only the guard's skip lines appeared.
- Screenshot of the race at 1920x1080 (16:9 HUD/cars/lap counter).

### Note

One isolated HEAP_CORRUPTION (0xC0000374) in `dxcompiler.dll` during shader
linking was seen once after the first guard and before the second; it did not
recur in the three subsequent runs. Watch for it in longer soaks - it looks
unrelated to the projection/matching indices.
