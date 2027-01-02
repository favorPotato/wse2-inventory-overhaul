#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "ziglang",
#     "pefile",
#     "resvg-py",
#     "pillow",
# ]
# ///
"""Cross-compile XINPUT1_3.dll for x86_64-windows-gnu and verify PE64 invariants."""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
from pathlib import Path

import pefile

SCRIPTS_DIR = Path(__file__).resolve().parent
ROOT_DIR = SCRIPTS_DIR.parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

import build_atlas

SOURCES: list[str] = [
    "src/core/common.cpp",
    "src/core/hook.cpp",
    "src/core/config.cpp",
    "src/core/csv_table.cpp",
    "src/core/inv_core_logic.cpp",
    "src/core/inv_vm_logic.cpp",
    "src/core/storage_vanilla.cpp",
    "src/core/storage_dynamic.cpp",
    "src/core/dyn_mid_stubs.cpp",
    "src/core/dyn_troop_hooks.cpp",
    "src/core/dyn_game_hooks.cpp",
    "src/core/dyn_hooks.cpp",
    "src/core/lua_bridge.cpp",
    "src/core/vm_opcodes.cpp",
    "src/core/xinput_proxy.cpp",
    "src/ui/text_format.cpp",
    "src/ui/trade_ledger.cpp",
    "src/ui/compare_logic.cpp",
    "src/ui/session_model.cpp",
    "src/ui/rgl_utils.cpp",
    "src/ui/atlas_dx9.cpp",
    "src/ui/tooltip_cmp.cpp",
    "src/ui/tooltip_style.cpp",
    "src/ui/list_text_mesh.cpp",
    "src/ui/list_widgets.cpp",
    "src/ui/list_actions.cpp",
    "src/ui/list_session.cpp",
    "src/ui/list_build.cpp",
    "src/ui/list_build_center.cpp",
    "src/ui/list_render_pane.cpp",
    "src/ui/list_render.cpp",
    "src/ui/list_input.cpp",
    "src/ui/list_input_center.cpp",
    "src/ui/list_window.cpp",
]

EXPECTED_EXPORTS: list[tuple[int, str | None]] = sorted(
    [
        (2, "XInputGetState"),
        (3, "XInputSetState"),
        (4, "XInputGetCapabilities"),
        (5, "XInputEnable"),
        (6, "XInputGetDSoundAudioDeviceGuids"),
        (7, "XInputGetBatteryInformation"),
        (8, "XInputGetKeystroke"),
        (100, None),
        (101, None),
        (102, None),
        (103, None),
    ],
    key=lambda x: x[0],
)

FORBIDDEN_RUNTIME_SUBSTRS = ("libstdc++", "libc++", "libgcc", "winpthread")


def detect_zig_tool(subcmd: str) -> list[str]:
    zig = shutil.which("zig")
    if zig:
        return [zig, subcmd]
    return [sys.executable, "-m", "ziglang", subcmd]


def read_version(root_dir: Path) -> tuple[str, tuple[int, int, int]]:
    raw = (root_dir / "VERSION").read_text(encoding="utf-8").strip()
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)(?:-[0-9A-Za-z.-]+)?", raw)
    if not m:
        raise RuntimeError(f"Invalid VERSION format: {raw!r} (expected MAJOR.MINOR.PATCH[-pre])")
    parts = (int(m.group(1)), int(m.group(2)), int(m.group(3)))
    if any(p > 0xFFFF for p in parts):
        raise RuntimeError(
            f"Invalid VERSION component in {raw!r}: major/minor/patch must be <= 65535 for VS_FIXEDFILEINFO"
        )
    return raw, parts


def detect_git_short_sha(root_dir: Path) -> str:
    git = shutil.which("git")
    if not git:
        return ""
    proc = subprocess.run(
        [git, "-C", str(root_dir), "rev-parse", "--short", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.stdout.strip() if proc.returncode == 0 else ""


def build_version_resource(
    gen_dir: Path, version_str: str, version_tuple: tuple[int, int, int]
) -> Path:
    major, minor, patch = version_tuple
    rc_path = gen_dir / "version.rc"
    res_path = gen_dir / "version.res"
    rc_content = "\n".join(
        [
            "// Auto-generated from VERSION by scripts/build.py",
            "#pragma code_page(65001)",
            "#include <winver.h>",
            "",
            "VS_VERSION_INFO VERSIONINFO",
            f" FILEVERSION     {major},{minor},{patch},0",
            f" PRODUCTVERSION  {major},{minor},{patch},0",
            " FILEFLAGSMASK   VS_FFI_FILEFLAGSMASK",
            " FILEFLAGS       0x0L",
            " FILEOS          VOS_NT_WINDOWS32",
            " FILETYPE        VFT_DLL",
            " FILESUBTYPE     VFT2_UNKNOWN",
            "BEGIN",
            '    BLOCK "StringFileInfo"',
            "    BEGIN",
            '        BLOCK "040904b0"',
            "        BEGIN",
            '            VALUE "CompanyName",      "wse2-inventory-overhaul"',
            '            VALUE "FileDescription",  "WSE2 Inventory Overhaul (XInput1_3 Proxy)"',
            f'            VALUE "FileVersion",      "{major}.{minor}.{patch}.0"',
            '            VALUE "InternalName",     "wse2_inv"',
            '            VALUE "OriginalFilename", "XINPUT1_3.dll"',
            '            VALUE "ProductName",      "wse2-inventory-overhaul"',
            f'            VALUE "ProductVersion",   "{version_str}"',
            "        END",
            "    END",
            '    BLOCK "VarFileInfo"',
            "    BEGIN",
            '        VALUE "Translation", 0x0409, 1200',
            "    END",
            "END",
            "",
        ]
    )
    if not rc_path.is_file() or rc_path.read_text(encoding="utf-8") != rc_content:
        rc_path.write_text(rc_content, encoding="utf-8", newline="\n")

    rc_cmd = [*detect_zig_tool("rc"), "-fo", str(res_path), "--", str(rc_path)]
    subprocess.run(rc_cmd, check=True)
    return res_path


def verify_no_chkstk(dll_path: Path) -> None:
    objdump = shutil.which("objdump") or shutil.which("llvm-objdump")
    if not objdump:
        print("[verify] objdump/llvm-objdump not found; skipping disassembly __chkstk check")
        return

    print("[verify] Checking for __chkstk stack probes...")
    proc = subprocess.run(
        [objdump, "-d", str(dll_path)],
        capture_output=True,
        text=True,
        check=True,
    )
    if "chkstk" in proc.stdout.lower():
        raise RuntimeError(f"Found __chkstk probe in {dll_path}")
    print("[verify] 0 __chkstk across XINPUT1_3.dll — PASS")


def verify_pe(
    dll_path: Path, expected_version_str: str, expected_version_tuple: tuple[int, int, int]
) -> None:
    print("[verify] Checking PE64 architecture, 11/11 XInput exports, version info, and static runtime...")
    pe = pefile.PE(str(dll_path))
    try:
        if pe.FILE_HEADER.Machine != 0x8664:
            raise RuntimeError(f"Unexpected PE machine: {hex(pe.FILE_HEADER.Machine)}")
        if not pe.is_dll():
            raise RuntimeError(f"Output is not a DLL: {dll_path}")

        exports = sorted(
            [
                (e.ordinal, e.name.decode() if e.name else None)
                for e in pe.DIRECTORY_ENTRY_EXPORT.symbols
            ],
            key=lambda x: x[0],
        )
        if exports != EXPECTED_EXPORTS:
            raise RuntimeError(
                f"Export mismatch:\n  got:      {exports}\n  expected: {EXPECTED_EXPORTS}"
            )

        imports = [e.dll.decode() for e in pe.DIRECTORY_ENTRY_IMPORT]
        for imp in imports:
            low = imp.lower()
            if any(bad in low for bad in FORBIDDEN_RUNTIME_SUBSTRS):
                raise RuntimeError(f"Unexpected runtime DLL dependency: {imp}")

        ffi = getattr(pe, "VS_FIXEDFILEINFO", None)
        if not ffi:
            raise RuntimeError(f"Missing VS_FIXEDFILEINFO version resource in {dll_path}")
        got_tuple = (
            (ffi[0].FileVersionMS >> 16) & 0xFFFF,
            ffi[0].FileVersionMS & 0xFFFF,
            (ffi[0].FileVersionLS >> 16) & 0xFFFF,
        )
        if got_tuple != expected_version_tuple:
            raise RuntimeError(
                f"FileVersion mismatch: got {got_tuple}, expected {expected_version_tuple}"
            )

        print(
            f"[verify] PE64 XINPUT1_3.dll v{expected_version_str}: 11/11 XInput exports matched & "
            f"0 MinGW runtime DLLs (imports={imports}) — PASS"
        )
    finally:
        pe.close()


def main() -> int:
    out_dir = ROOT_DIR / "build"
    out_dir.mkdir(parents=True, exist_ok=True)

    version_str, version_tuple = read_version(ROOT_DIR)
    git_sha = detect_git_short_sha(ROOT_DIR)

    atlas_header = build_atlas.ensure_atlas_up_to_date(ROOT_DIR)
    gen_dir = atlas_header.parent
    version_res = build_version_resource(gen_dir, version_str, version_tuple)

    dll_path = out_dir / "XINPUT1_3.dll"
    lib_path = out_dir / "XINPUT1_3.lib"
    def_path = ROOT_DIR / "src" / "core" / "xinput1_3.def"
    sources = [str(ROOT_DIR / rel) for rel in SOURCES]

    cxx = detect_zig_tool("c++")
    cmd = [
        *cxx,
        "-target",
        "x86_64-windows-gnu",
        "-shared",
        "-O3",
        "-ffp-contract=off",
        "-Wall",
        "-Wextra",
        "-Wshadow",
        "-Werror",
        "-std=c++20",
        f'-DWSE2_INV_VERSION="{version_str}"',
        f'-DWSE2_INV_GIT_SHA="{git_sha}"',
        f"-I{ROOT_DIR / 'src'}",
        f"-I{gen_dir}",
        *sources,
        str(version_res),
        str(def_path),
        f"-Wl,--out-implib,{lib_path}",
        "-o",
        str(dll_path),
    ]

    print(f"[build] Compiling x86_64-windows-gnu XINPUT1_3.dll (v{version_str})...")
    subprocess.run(cmd, check=True)

    shutil.copy2(ROOT_DIR / "wse2_inv.ini", out_dir / "wse2_inv.ini")

    verify_no_chkstk(dll_path)
    verify_pe(dll_path, version_str, version_tuple)

    print(f"[build] Done: {dll_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
