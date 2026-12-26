#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "ziglang",
#     "pefile",
# ]
# ///
"""Build and run host C++20 unit tests plus optional WSE2 prologue verification."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
ROOT_DIR = TESTS_DIR.parent
if str(TESTS_DIR) not in sys.path:
    sys.path.insert(0, str(TESTS_DIR))

import verify_prologues


TEST_SUITES: list[tuple[str, list[str]]] = [
    (
        "test_inv_core",
        [
            "tests/test_inv_core.cpp",
            "src/core/config.cpp",
            "src/core/inv_core_logic.cpp",
        ],
    ),
]


def detect_host_cxx() -> list[str]:
    zig = shutil.which("zig")
    if zig:
        return [zig, "c++"]
    cxx = shutil.which("c++")
    if cxx:
        return [cxx]
    return [sys.executable, "-m", "ziglang", "c++"]


def run_suite(
    cxx: list[str],
    out_dir: Path,
    name: str,
    rel_sources: list[str],
    sanitize: bool = False,
) -> None:
    suffix = ".exe" if os.name == "nt" else ""
    bin_path = out_dir / f"{name}{suffix}"
    sources = [str(ROOT_DIR / rel) for rel in rel_sources]

    compile_cmd = [
        *cxx,
        "-O2",
        "-ffp-contract=off",
        "-Wall",
        "-Wextra",
        "-Wshadow",
        "-Werror",
        "-std=c++20",
        *(["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if sanitize else []),
        f"-I{ROOT_DIR / 'src'}",
        *sources,
        "-o",
        str(bin_path),
    ]
    print(f"[tests] Building {name}{' (ASan+UBSan)' if sanitize else ''}...")
    subprocess.run(compile_cmd, check=True)

    print(f"[tests] Running {name}...")
    subprocess.run([str(bin_path)], check=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Run host C++20 unit tests and optional WSE2 prologue verification."
    )
    parser.add_argument(
        "--exe",
        default=None,
        help="Optional path to mb_warband_wse2_x64.exe for prologue byte verification (or set WSE2_EXE).",
    )
    parser.add_argument(
        "--sanitize",
        action="store_true",
        help="Compile and run host unit tests with -fsanitize=address,undefined.",
    )
    args = parser.parse_args(argv)

    out_dir = ROOT_DIR / "build" / "tests"
    out_dir.mkdir(parents=True, exist_ok=True)
    cxx = detect_host_cxx()

    for name, rel_sources in TEST_SUITES:
        run_suite(cxx, out_dir, name, rel_sources, sanitize=args.sanitize)

    exe_raw = args.exe or os.environ.get("WSE2_EXE")
    if exe_raw:
        print(f"[tests] Running binary prologue verification against {exe_raw}...")
        rc = verify_prologues.verify_prologues(Path(exe_raw))
        if rc != 0:
            return rc

    print("[tests] ALL TESTS PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
