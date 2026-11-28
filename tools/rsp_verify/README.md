# RSP verifier for the SCARS audio task

Development-only ground truth for `src/runtime/audio_hle.cpp`: it runs the
ROM's real `aspMain` microcode on a captured audio task with an RSP
interpreter, then compares the interpreter's RDRAM with the HLE engine's.

`rsp_cpu.c` is from Kyujo (`D:\Personal\C++\Kyujo`) and is **GPL-3.0**. It is
compiled into this standalone verifier only; it is never linked into
`scars.exe`, and a copy is not committed here. The harness (`main.c`,
`platform.h`) is part of this project.

## Capture a task

```bat
set SCARS_DUMP_AUDIO_TASK=5
build\windows-x64-release\bin\scars.exe
```

writes next to `scars.exe`:

| file | contents |
|---|---|
| `audio_dmem.bin` | 4 KiB DMEM as the HLE saw it, including the OSTask at `0xFC0` |
| `audio_rdram_before.bin` | 8 MiB RDRAM before the HLE task |
| `audio_rdram_hle.bin` | 8 MiB RDRAM after the HLE task |
| `audio_acmd.bin` | the ACMD list |
| `audio_task.txt` | OSTask fields |

## Patch Kyujo's interpreter

Kyujo does not implement every RSP vector load/store that `aspMain` uses. Copy
its `src/rsp/rsp_cpu.c` to `build/rsp_verify/rsp_cpu_patched.c` and add:

* `vload` / `vstore` case `0`: `LBV` / `SBV` (16 bytes, byte offset, element
  wrap).
* case `2`: `LLV` / `SLV` (4 bytes, offset scaled by 4, element wrap).
* `vector_op_simd` case `21`: `VSUBC` (unsigned subtract, borrow into
  `VCO[0..7]`, not-equal bits cleared, result = low 16 bits; mirror of `VADDC`).

The comments in the patched copy record the exact semantics.

## Build and run

```bat
clang -O2 -I tools\rsp_verify -I "D:\Personal\C++\Kyujo\src\platform" ^
  tools\rsp_verify\main.c build\rsp_verify\rsp_cpu_patched.c ^
  -o build\windows-x64-release\bin\rsp_verify.exe
```

Run it in `build\windows-x64-release\bin` (where the `audio_*.bin` files are).
It loads the small boot ucode (`OSTask::ucode_boot`, DMEM `0xFC8`) into IMEM,
executes from `PC=0x04001000`, lets the boot DMA the main `aspMain`, and writes
`rsp_dmem.bin` and `rsp_rdram.bin` back in the runtime's host word layout.

A healthy task ends with `rsp stopped: ... status=0x...203` (HALT|BROKE) in
about 120k instructions for the session-12 capture.

## Comparing

The SAVEBUFF destinations in the ACMD give the buffers to compare. The
session-12 task #5:

* voice buffers `0x465A0`..`0x484A0`: correlation ~0.99 with the HLE;
* per-chunk final mixes `0x3A980`..`0x3B880`: correlation 0.19-0.33
  (default aux) and ~0.0 with `SCARS_AUDIO_HLE_AUX_GAIN=0`, although the dry
  RMS then matches (2700 vs 3026).

So the ADPCM/resample/ENVMIXER voice path is verified; the final MIXER /
INTERLEAVE / POLEF path is the remaining divergence.
