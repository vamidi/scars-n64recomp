#!/usr/bin/env python3
"""Minimal F3DEX2 display-list decoder for the SCARS recomp dumps.

Usage: parse_f3dex2_dl.py dl_dump.bin rdram_dump.bin TOP_PHYS_ADDR

The dump files are raw RDRAM bytes (host word order: 32-bit words are
little-endian). Addresses in display lists are KSEG0/physical and are masked
to the 8 MiB RDRAM window.
"""

import struct
import sys

G_MTX = 0xDA
G_POPMTX = 0xD8
G_MOVEWORD = 0xDB
G_MOVEMEM = 0xDC
G_DL = 0xDE
G_ENDDL = 0xDF
G_VTX = 0x01
G_MODIFYVTX = 0x02
G_CULLDL = 0x03
G_BRANCH_Z = 0x04
G_TRI1 = 0x05
G_TRI2 = 0x06
G_QUAD = 0x07
G_LINE3D = 0x08
G_TEXTURE = 0xD7
G_GEOMETRYMODE = 0xD9

NAMES = {
    G_MTX: "MTX", G_POPMTX: "POPMTX", G_MOVEWORD: "MOVEWORD",
    G_MOVEMEM: "MOVEMEM", G_DL: "DL", G_ENDDL: "ENDDL", G_VTX: "VTX",
    G_MODIFYVTX: "MODIFYVTX", G_CULLDL: "CULLDL", G_BRANCH_Z: "BRANCH_Z",
    G_TRI1: "TRI1", G_TRI2: "TRI2", G_QUAD: "QUAD", G_LINE3D: "LINE3D",
    G_TEXTURE: "TEXTURE", G_GEOMETRYMODE: "GEOMETRYMODE",
}


def load(path):
    with open(path, "rb") as f:
        return f.read()


def word(rdram, addr):
    p = (addr & 0x1FFFFFFF)
    if p + 4 > len(rdram):
        raise ValueError(f"address 0x{addr:08X} outside RDRAM")
    return struct.unpack_from("<I", rdram, p)[0]


def shalf(rdram, addr):
    p = (addr & 0x1FFFFFFF)
    return struct.unpack_from("<h", rdram, p)[0]


def matrix(rdram, addr):
    """RT64 FixedMatrix: int16 integer[4][4] then uint16 frac[4][4], and the
    column index is xor 1 when combining a halfword pair."""
    p = (addr & 0x1FFFFFFF)
    halves = struct.unpack_from("<32H", rdram, p)
    integer = halves[:16]
    frac = halves[16:]
    out = [[0.0] * 4 for _ in range(4)]
    for i in range(4):
        for j in range(4):
            jj = j ^ 1
            iv = struct.unpack("<h", struct.pack("<H", integer[i * 4 + jj]))[0]
            full = ((iv & 0xFFFF) << 16) | frac[i * 4 + jj]
            if full & 0x80000000:
                full -= 0x100000000
            out[i][j] = full / 65536.0
    return out


def decode(rdram, top, depth=0, seen=None):
    if seen is None:
        seen = {}
    if depth > 8:
        return
    pc = top
    guard = 0
    while guard < 100000:
        guard += 1
        w0 = word(rdram, pc)
        w1 = word(rdram, pc + 4)
        op = (w0 >> 24) & 0xFF
        pad = "  " * depth
        if op == G_ENDDL:
            print(f"{pad}{pc:08X}: ENDDL")
            return
        if op == G_MTX:
            # F3DEX2: params are in the low byte of w0 and the push bit is
            # inverted relative to libultra's internal flag (pushMask = 0x01).
            param = ((w0 & 0xFF) ^ 0x01)
            m = matrix(rdram, w1)
            proj = "PROJ" if param & 0x04 else "MODEL"
            load = "LOAD" if param & 0x02 else "MUL"
            push = "PUSH" if param & 0x01 else ""
            tx, ty, tz = m[3][0], m[3][1], m[3][2]
            print(f"{pad}{pc:08X}: MTX {proj} {load} {push} addr=0x{w1 & 0x1FFFFFFF:06X} "
                  f"T=({tx:.3f},{ty:.3f},{tz:.3f})")
            for r in range(4):
                vals = ", ".join(f"{m[r][c]:.3f}" for c in range(4))
                print(f"{pad}    row{r}=({vals})")
            pc += 8
            continue
        if op == G_POPMTX:
            print(f"{pad}{pc:08X}: POPMTX n={w1}")
            pc += 8
            continue
        if op == G_DL:
            push = "PUSH" if ((w0 >> 16) & 1) == 0 else "NOPUSH"
            target = w1 & 0x1FFFFFFF
            print(f"{pad}{pc:08X}: DL {push} -> 0x{target:06X}")
            # Avoid infinite recursion on loops.
            key = (target, depth)
            if key not in seen:
                seen[key] = 1
                decode(rdram, target, depth + 1, seen)
            pc += 8
            continue
        if op == G_VTX:
            count = (w0 >> 12) & 0xFF
            v0 = (w0 >> 1) & 0x7F
            addr = w1 & 0x1FFFFFFF
            print(f"{pad}{pc:08X}: VTX n={count} v0={v0} addr=0x{addr:06X}")
            pc += 8
            continue
        if op in (G_TRI1, G_TRI2, G_QUAD, G_LINE3D):
            print(f"{pad}{pc:08X}: {NAMES[op]} w0={w0:08X} w1={w1:08X}")
            pc += 8
            continue
        if op == G_MOVEWORD:
            print(f"{pad}{pc:08X}: MOVEWORD index=0x{(w0 >> 16) & 0xFF:02X} w1=0x{w1:08X}")
            pc += 8
            continue
        if op == G_MOVEMEM:
            # F3DEX2 MOVEMEM: length in low byte is the number of 64-bit words-1.
            n = (w0 & 0xFF) + 1
            print(f"{pad}{pc:08X}: MOVEMEM index=0x{(w0 >> 16) & 0xFF:02X} words={n} w1=0x{w1:08X}")
            pc += 8
            continue
        if op == G_TEXTURE:
            print(f"{pad}{pc:08X}: TEXTURE w0={w0:08X} w1={w1:08X}")
            pc += 8
            continue
        if op == G_GEOMETRYMODE:
            print(f"{pad}{pc:08X}: GEOMETRYMODE w0={w0:08X} w1={w1:08X}")
            pc += 8
            continue
        # RDP commands (top byte >= 0xC0) are 1 or 2 words; print and advance 2.
        print(f"{pad}{pc:08X}: OP 0x{op:02X} w0={w0:08X} w1={w1:08X}")
        pc += 8


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 1
    rdram = load(sys.argv[2])
    top = int(sys.argv[3], 0)
    print(f"top=0x{top:08X} rdram={len(rdram)} bytes")
    decode(rdram, top)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
