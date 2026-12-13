#!/usr/bin/env python3
"""Add functions that Ghidra's static analysis missed to a symbols TOML.

S.C.A.R.S reaches several routines only through function pointers, so the Ghidra
export leaves them out of the function table. N64Recomp then has no code for
the targets and the game exits with "Failed to find function at 0x..." (seen
during cup races and round transitions).

The handlers are entries in a state table at ROM `0x802AC200`; searching the
ROM for the pointer values finds them. The boundaries below come from the ROM
image itself: a MIPS disassembly shows the prologue of each handler and the
matching `jr $ra` return. A handler entry is the exact value stored in the
table, which is *not* the `nop` delay slot of the preceding function's
`jr $ra`.

The script is idempotent and only adds entries that are absent. It is run by
tools/generate_aot.ps1 and by the CMake `recompile` target before N64Recomp.

Usage: patch_symbols.py <symbols.toml>
"""

import re
import sys
import tomllib

FUNCTIONS = [
    # name, vram, size
    # State-handler table at 0x802AC200 (found by searching the ROM for the
    # pointer values). Three more handlers are in the gap
    # 0x80252160..0x80252D30.
    ("FUN_802494F4", 0x802494F4, 0x29C),
    ("FUN_80250048", 0x80250048, 0x1D8),
    ("FUN_80250688", 0x80250688, 0x5DC),
    ("FUN_80250C64", 0x80250C64, 0x2B4),
    # Size includes the `nop` delay slot of the final `jr $ra` at 0x802527BC.
    ("FUN_80252160", 0x80252160, 0x664),
    # The table calls 0x802527C4, not 0x802527C0: the word at 0x802527C0 is
    # the delay slot of the preceding function's `jr $ra`. An earlier version of
    # this script used 0x802527C0, so the exact-address lookup still exited with
    # "Failed to find function at 0x802527C4" when the state was reached.
    ("FUN_802527C4", 0x802527C4, 0x498),
    # Likewise 0x80252C58 is a delay slot; the real entry is 0x80252C5C.
    ("FUN_80252C5C", 0x80252C5C, 0x0D4),
]

# Old vram -> (name, vram, size). Repairs a table produced by an earlier run.
MIGRATIONS = {
    0x802527C0: ("FUN_802527C4", 0x802527C4, 0x498),
    0x80252C58: ("FUN_80252C5C", 0x80252C5C, 0x0D4),
}

FUNC_RE = re.compile(
    r'\[\[section\.functions\]\]\n'
    r'name = "([^"]+)"\n'
    r'vram = 0x([0-9A-Fa-f]+)\n'
    r'size = 0x([0-9A-Fa-f]+)\n'
)


def block(name: str, vram: int, size: int) -> str:
    return (
        f'[[section.functions]]\n'
        f'name = "{name}"\n'
        f'vram = 0x{vram:08X}\n'
        f'size = 0x{size:X}\n'
    )


def migrate(text: str) -> tuple[str, list[str]]:
    """Move handlers written at a delay slot to their real entry point."""
    moved = []

    def repl(match: re.Match) -> str:
        name, vram, size = match.group(1), int(match.group(2), 16), int(match.group(3), 16)
        if vram in MIGRATIONS:
            new_name, new_vram, new_size = MIGRATIONS[vram]
            moved.append(f"{name} 0x{vram:08X} -> {new_name} 0x{new_vram:08X}")
            return block(new_name, new_vram, new_size)
        return match.group(0)

    return FUNC_RE.sub(repl, text), moved


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: patch_symbols.py <symbols.toml>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    with open(path, "r", encoding="utf-8") as handle:
        text = handle.read()

    original = text
    text, moved = migrate(text)

    # Normalise any of our entries that already exist (a rerun after a boundary
    # fix must repair the block instead of adding a second one).
    for name, vram, size in FUNCTIONS:
        pattern = re.compile(
            r'\[\[section\.functions\]\]\n'
            r'name = "' + re.escape(name) + r'"\n'
            r'vram = 0x[0-9A-Fa-f]+\n'
            r'size = 0x[0-9A-Fa-f]+\n'
        )
        text = pattern.sub(block(name, vram, size), text, count=1)

    it = tomllib.loads(text)
    names = {
        function["name"]
        for section in it.get("section", [])
        for function in section.get("functions", [])
    }

    missing = [entry for entry in FUNCTIONS if entry[0] not in names]
    if missing:
        blocks = "".join("\n" + block(name, vram, size) for name, vram, size in missing)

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
    if any(name not in parsed_names for name, _, _ in FUNCTIONS):
        print("symbols patch: insertion did not produce a valid function table", file=sys.stderr)
        return 1

    if text != original:
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
    if moved:
        print("symbols patch: moved " + ", ".join(moved))
    if missing:
        print("symbols patch: added " + ", ".join(name for name, _, _ in missing))
    if text == original:
        print("symbols patch: nothing to add")
    elif not moved and not missing:
        print("symbols patch: normalised handler boundaries")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
