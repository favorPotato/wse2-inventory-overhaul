#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "pefile",
# ]
# ///
"""Verify every hook/patch RVA and prologue byte sequence in src/core/rva.hpp against a WSE2 x64 executable."""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

import pefile


def verify_prologues(exe_path: Path, rva_hpp: Path | None = None) -> int:
    if rva_hpp is None:
        rva_hpp = Path(__file__).resolve().parent.parent / "src" / "core" / "rva.hpp"

    if not exe_path.is_file():
        print(f"ERROR: WSE2 executable not found: {exe_path}", file=sys.stderr)
        return 1
    if not rva_hpp.is_file():
        print(f"ERROR: rva.hpp not found: {rva_hpp}", file=sys.stderr)
        return 1

    src = rva_hpp.read_text(encoding="utf-8")

    ts_m = re.search(r"kExpectedTimeDateStamp\s*=\s*(0x[0-9a-fA-F]+)", src)
    sz_m = re.search(r"kExpectedSizeOfImage\s*=\s*(0x[0-9a-fA-F]+)", src)
    ib_m = re.search(r"kOrigImageBase\s*=\s*(0x[0-9a-fA-F]+)", src)
    if not (ts_m and sz_m and ib_m):
        print("ERROR: Missing PE identity constants in src/core/rva.hpp", file=sys.stderr)
        return 1

    pe = pefile.PE(str(exe_path), fast_load=True)
    try:
        if pe.FILE_HEADER.Machine != 0x8664:
            print(f"ERROR: Unexpected PE machine: {hex(pe.FILE_HEADER.Machine)}", file=sys.stderr)
            return 1
        if pe.FILE_HEADER.TimeDateStamp != int(ts_m.group(1), 16):
            print(
                f"ERROR: TimeDateStamp mismatch: got 0x{pe.FILE_HEADER.TimeDateStamp:08x}, "
                f"expected {ts_m.group(1)}",
                file=sys.stderr,
            )
            return 1
        if pe.OPTIONAL_HEADER.SizeOfImage != int(sz_m.group(1), 16):
            print(
                f"ERROR: SizeOfImage mismatch: got 0x{pe.OPTIONAL_HEADER.SizeOfImage:08x}, "
                f"expected {sz_m.group(1)}",
                file=sys.stderr,
            )
            return 1
        if pe.OPTIONAL_HEADER.ImageBase != int(ib_m.group(1), 16):
            print(
                f"ERROR: ImageBase mismatch: got 0x{pe.OPTIONAL_HEADER.ImageBase:x}, "
                f"expected {ib_m.group(1)}",
                file=sys.stderr,
            )
            return 1

        rva_map: dict[str, int] = {}
        for m in re.finditer(r"constexpr\s+uintptr_t\s+(\w+)\s*=\s*(0x[0-9a-fA-F]+)\s*;", src):
            name = m.group(1)
            val = int(m.group(2), 16)
            if name in rva_map:
                print(
                    f"[FAIL] Duplicate uintptr_t constant '{name}' in {rva_hpp.name} "
                    f"(0x{rva_map[name]:x} vs 0x{val:x})",
                    file=sys.stderr,
                )
                return 1
            rva_map[name] = val

        prolog_entries: list[tuple[str, bytes]] = []
        seen_prologs: set[str] = set()
        for m in re.finditer(
            r"inline\s+constexpr\s+uint8_t\s+(\w+)\s*\[\s*(\d+)\s*\]\s*=\s*\{([^}]+)\}\s*;",
            src,
        ):
            name = m.group(1)
            if name in seen_prologs:
                print(f"[FAIL] Duplicate prologue array '{name}' in {rva_hpp.name}", file=sys.stderr)
                return 1
            seen_prologs.add(name)
            declared_len = int(m.group(2))
            byte_strs = re.findall(r"0x[0-9a-fA-F]+", m.group(3))
            expected = bytes(int(b, 16) for b in byte_strs)
            if len(expected) != declared_len:
                print(
                    f"[FAIL] {name}: declared length {declared_len} != {len(expected)}",
                    file=sys.stderr,
                )
                return 1
            prolog_entries.append((name, expected))

        if not prolog_entries:
            print("ERROR: No prologue entries found in src/core/rva.hpp", file=sys.stderr)
            return 1

        failures = 0
        for name, expected in prolog_entries:
            if name not in rva_map:
                print(f"[FAIL] {name}: missing matching rva::{name} in src/core/rva.hpp", file=sys.stderr)
                failures += 1
                continue
            rva = rva_map[name]
            actual = pe.get_data(rva, len(expected))
            if actual != expected:
                print(
                    f"[FAIL] {name} @ 0x{rva:06x}:\n"
                    f"  expected: {' '.join(f'{b:02x}' for b in expected)}\n"
                    f"  actual:   {' '.join(f'{b:02x}' for b in actual)}",
                    file=sys.stderr,
                )
                failures += 1

        if failures > 0:
            print(f"[verify_prologues] {failures} mismatch(es) found!", file=sys.stderr)
            return 1

        print(
            f"[verify_prologues] {len(prolog_entries)}/{len(prolog_entries)} hook/patch prologues "
            f"100% byte-matched against {exe_path.name} (TS=0x{pe.FILE_HEADER.TimeDateStamp:08x}) — PASS"
        )
        return 0
    finally:
        pe.close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Verify src/core/rva.hpp hook/patch prologues against a WSE2 1.1.5.8 x64 executable.",
        epilog="Provide the executable via --exe <path>, positional <path>, or the WSE2_EXE environment variable.",
    )
    parser.add_argument(
        "exe_pos",
        nargs="?",
        default=None,
        help="Path to mb_warband_wse2_x64.exe",
    )
    parser.add_argument(
        "--exe",
        dest="exe_opt",
        default=None,
        help="Path to mb_warband_wse2_x64.exe",
    )
    args = parser.parse_args(argv)

    raw_exe = args.exe_opt or args.exe_pos or os.environ.get("WSE2_EXE")
    if not raw_exe:
        parser.print_usage(sys.stderr)
        print(
            "ERROR: No WSE2 executable specified. Pass --exe <path>, positional <path>, "
            "or set the WSE2_EXE environment variable.",
            file=sys.stderr,
        )
        return 2

    return verify_prologues(Path(raw_exe))


if __name__ == "__main__":
    sys.exit(main())
