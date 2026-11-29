#!/usr/bin/env python3
"""Build the combined RSP IMEM image that RSPRecomp recompiles.

The audio task uses a boot ucode and a main aspMain. The main's handlers
branch into the boot's low 0x80 bytes (the DMA-wait / refill / halt helpers at
hardware 0x028, 0x02C, 0x03C, 0x058, 0x064, 0x07C). The main body is loaded at
IMEM 0x80 and overwrites the boot from 0x80 up, but the boot's low page
0x00..0x7F survives and is the target of those branches.

This builds the post-boot image:

    file 0x000..0x07F  = boot 0x00..0x7F   (branch targets)
    file 0x080..0xFFF  = main aspMain 0xF80

and patches the image's first instruction from the boot's cold entry
`j 0x064` to `j 0x080`, so the recompiled function starts at the main entry
(link 0x1080) instead of re-running the boot's cold DMA/refill path. The
runtime has already copied the OSTask and ucode_data, which the boot's cold
path would otherwise do.

Run from the repository root; writes build/rsp_combined.bin.
"""
from __future__ import annotations

import pathlib
import sys

ROM = pathlib.Path("data/scars.z64")
OUT = pathlib.Path("build/rsp_combined.bin")
BOOT_SIG = bytes.fromhex("0900041920010FC08C2200102003")
BOOT_SIZE = 0xD0
MAIN_OFFSET = 0x727B0
MAIN_SIZE = 0xF80
LOW_PAGE = 0x80
# `j 0x080` (J opcode 2, target word = 0x080 >> 2 = 0x20).
ENTRY_JUMP = bytes.fromhex("08000020")


def main() -> int:
    rom = ROM.read_bytes()
    boot_offset = rom.find(BOOT_SIG)
    if boot_offset < 0:
        print("build_rsp_image: boot ucode signature not found", file=sys.stderr)
        return 1
    if boot_offset + BOOT_SIZE > len(rom) or MAIN_OFFSET + MAIN_SIZE > len(rom):
        print("build_rsp_image: ucode extends past the ROM", file=sys.stderr)
        return 1
    boot = rom[boot_offset : boot_offset + BOOT_SIZE]
    main_text = rom[MAIN_OFFSET : MAIN_OFFSET + MAIN_SIZE]

    image = bytearray(0x1000)
    image[0:LOW_PAGE] = boot[0:LOW_PAGE]
    image[LOW_PAGE : LOW_PAGE + MAIN_SIZE] = main_text
    image[0:4] = ENTRY_JUMP

    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(image)
    print(
        f"build_rsp_image: boot@0x{boot_offset:06X} ({BOOT_SIZE} bytes), "
        f"main@0x{MAIN_OFFSET:06X} ({MAIN_SIZE} bytes) -> {OUT} (0x1000 bytes)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
