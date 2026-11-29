#!/usr/bin/env python3
"""Add functions that Ghidra's static analysis missed to a symbols TOML.

S.C.A.R.S reaches three routines only through function pointers, so the Ghidra
export leaves the range 0x80252160..0x80252D30 out of the function table.
N64Recomp then has no code for the targets and the game exits with
"Failed to find function at 0x80252160" (seen ~4.5 minutes into a cup race and
during round transitions).

The boundaries below come from the ROM image itself: a MIPS disassembly of that
range shows a stack-frame prologue at each start and the matching `jr $ra`
returns at 0x802527BC, 0x80252C54 and 0x80252D28. Sizes are chosen so the three
functions tile the gap exactly up to the next Ghidra function at 0x80252D30.

The script is idempotent and only adds entries that are absent. It is run by
tools/generate_aot.ps1 between the name merge and N64Recomp.

Usage: patch_symbols.py <symbols.toml>
"""

import sys
import tomllib

FUNCTIONS = [
    # name, vram, size
    # State-handler table at 0x802AC200 (found by searching the ROM for the
    # pointer values). Three more handlers are in the gap 0x80252160..0x80252D30.
    ("FUN_802494F4", 0x802494F4, 0x29C),
    ("FUN_80250048", 0x80250048, 0x1D8),
    ("FUN_80250688", 0x80250688, 0x5DC),
    ("FUN_80250C64", 0x80250C64, 0x2B4),
    ("FUN_80252160", 0x80252160, 0x660),
    ("FUN_802527C0", 0x802527C0, 0x498),
    ("FUN_80252C58", 0x80252C58, 0x0D8),
]


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: patch_symbols.py <symbols.toml>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    with open(path, "r", encoding="utf-8") as handle:
        text = handle.read()

    it = tomllib.loads(text)
    names = {
        function["name"]
        for section in it.get("section", [])
        for function in section.get("functions", [])
    }

    missing = [entry for entry in FUNCTIONS if entry[0] not in names]
    if not missing:
        print("symbols patch: nothing to add")
        return 0

    blocks = "".join(
        f'\n[[section.functions]]\nname = "{name}"\nvram = 0x{vram:08X}\nsize = 0x{size:X}\n'
        for name, vram, size in missing
    )

    # Keep the table ordered by vram: insert before the next known function.
    anchor = '[[section.functions]]\nname = "FUN_80252D30"'
    if anchor in text:
        text = text.replace(anchor, blocks + "\n" + anchor, 1)
    else:
        text = text.rstrip() + "\n" + blocks

    # Fail early if the result cannot be parsed, rather than in N64Recomp.
    parsed = tomllib.loads(text)
    parsed_names = {
        function["name"]
        for section in parsed.get("section", [])
        for function in section.get("functions", [])
    }
    if any(name not in parsed_names for name, _, _ in missing):
        print("symbols patch: insertion did not produce a valid function table", file=sys.stderr)
        return 1

    with open(path, "w", encoding="utf-8") as handle:
        handle.write(text)

    print("symbols patch: added " + ", ".join(name for name, _, _ in missing))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
