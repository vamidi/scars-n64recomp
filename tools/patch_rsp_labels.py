#!/usr/bin/env python3
"""Define jump labels that RSPRecomp emits for boot-side return addresses.

The main aspMain returns through `ra`/`a1` to a few addresses in the low 0x80
bytes of IMEM (the boot page). Its own body is based at 0x1080, so those
addresses have no label in a main-only recompilation and the generated switch
fails to compile. They are unreachable from the main's own code, so give each
one a real label that exits cleanly instead of editing the recompiler.

Usage: patch_rsp_labels.py <generated aspMain.cpp>
"""
from __future__ import annotations

import pathlib
import re
import sys

LABEL_REF = re.compile(r"goto\s+(L_[0-9A-F]{4})\s*;")
LABEL_DEF = re.compile(r"^\s*(L_[0-9A-F]{4}):", re.MULTILINE)


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: patch_rsp_labels.py <generated aspMain.cpp>", file=sys.stderr)
        return 2
    path = pathlib.Path(sys.argv[1])
    text = path.read_text(encoding="utf-8")
    defined = set(LABEL_DEF.findall(text))
    referenced = set(LABEL_REF.findall(text))
    missing = sorted(referenced - defined)
    if not missing:
        return 0
    anchor = "    RSP rsp{};\n"
    if anchor not in text:
        print("patch_rsp_labels: RSP declaration not found", file=sys.stderr)
        return 1
    block = (
        "    if (0) {\n"
        + "".join(f"    {label}:\n" for label in missing)
        + "        return RspExitReason::UnhandledJumpTarget;\n"
        + "    }\n"
    )
    text = text.replace(anchor, anchor + block, 1)
    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"patch_rsp_labels: defined {', '.join(missing)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
