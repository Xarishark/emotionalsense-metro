#!/usr/bin/env python3
"""Fail if any generated function ends on a transfer whose delay slot was lost.

The recompiler splits a function whenever it believes a new one starts. When the
"new function" is really the delay slot of the last jump/call, the emitter would
write the transfer without its slot and the slot would only run on fall-through.

Usage: check_delay_slots.py <gen-dir> [--prefix metro]
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import sys

INS_RE = re.compile(r"/\* ([0-9A-F]{8})  (\S+)\s*(.*?) \*/")


def check_dir(gen_dir: str, prefix: str = "metro") -> list[tuple[str, str, str]]:
    bad: list[tuple[str, str, str]] = []
    pattern = os.path.join(gen_dir, f"{prefix}_funcs_*.c")
    files = sorted(glob.glob(pattern))
    if not files:
        raise FileNotFoundError(f"no {prefix}_funcs_*.c files found in {gen_dir}")
    for f in files:
        last = None
        with open(f, errors="replace") as fh:
            for line in fh:
                m = INS_RE.search(line)
                if m:
                    last = m.groups()
                    continue
                if (
                    "falls into" in line
                    and last
                    and (last[1] in ("jal", "jalr", "j", "jr") or last[1].startswith("b"))
                ):
                    bad.append(last)
    return bad


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Check generated C functions for lost MIPS delay slots.")
    ap.add_argument("gen_dir", help="Directory containing generated <prefix>_funcs_*.c files")
    ap.add_argument("--prefix", default="metro", help="Generated file prefix (default: metro)")
    args = ap.parse_args(argv)
    try:
        bad = check_dir(args.gen_dir, args.prefix)
    except FileNotFoundError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    for addr, op, rest in bad:
        print(addr, op, rest)
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
