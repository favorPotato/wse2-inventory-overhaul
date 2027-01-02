#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "ziglang",
#     "pefile",
# ]
# ///
"""Build and run host C++20 unit tests, CSV parity checks, plus optional WSE2 prologue verification."""

from __future__ import annotations

import argparse
import os
import re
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
            "src/core/csv_table.cpp",
            "src/core/inv_core_logic.cpp",
            "src/core/inv_vm_logic.cpp",
        ],
    ),
    (
        "test_ui_session",
        [
            "tests/test_ui_session.cpp",
            "src/core/inv_core_logic.cpp",
            "src/ui/text_format.cpp",
            "src/ui/trade_ledger.cpp",
            "src/ui/compare_logic.cpp",
            "src/ui/session_model.cpp",
        ],
    ),
]

EXPECTED_LANGUAGES: tuple[str, ...] = (
    "cns",
    "cnt",
    "cz",
    "de",
    "en",
    "es",
    "fr",
    "hu",
    "pl",
    "ru",
    "tr",
)

FORMAT_TOKEN_RE = re.compile(r"%(?:[0-9.]*[dfs])")

_FORBIDDEN_CJK_CHARS: dict[int, str] = {
    0x2192: "arrow right",
    0x2191: "arrow up",
    0x2193: "arrow down",
    0x2014: "em dash",
    0xFF0C: "fullwidth comma",
    0x3002: "ideographic period",
    0xFF1A: "fullwidth colon",
    0xFF1B: "fullwidth semicolon",
    0xFF01: "fullwidth exclamation",
    0xFF1F: "fullwidth question",
    0xFF08: "fullwidth left paren",
    0xFF09: "fullwidth right paren",
    0x201C: "smart left double quote",
    0x201D: "smart right double quote",
    0x2018: "smart left single quote",
    0x2019: "smart right single quote",
    0x3001: "ideographic comma",
    0x3010: "left black lenticular bracket",
    0x3011: "right black lenticular bracket",
}
_CJK_PUNCT_NO_DOUBLE = frozenset(":,.;!?)]")
_CJK_OPEN_BRACKET = frozenset("([")
_CJK_TRAIL_PUNCT = frozenset(":,.;!?)]")


def _is_han(cp: int) -> bool:
    return (
        (0x4E00 <= cp <= 0x9FFF)
        or (0x3400 <= cp <= 0x4DBF)
        or (0xF900 <= cp <= 0xFAFF)
    )


def _validate_cjk_spacing_line(line: str) -> str | None:
    n = len(line)
    if n == 0:
        return None
    for idx, ch in enumerate(line):
        cp = ord(ch)
        if cp in _FORBIDDEN_CJK_CHARS:
            return f"forbidden char U+{cp:04X} ({_FORBIDDEN_CJK_CHARS[cp]}) at index {idx + 1}"
    if n >= 2 and line[-1] == " " and line[-2] in _CJK_TRAIL_PUNCT:
        return "trailing space after closing ASCII punctuation"

    i = 0
    while i < n:
        ch = line[i]
        cp = ord(ch)
        if _is_han(cp):
            spaces = 0
            j = i + 1
            while j < n and line[j] == " ":
                spaces += 1
                j += 1
            if j >= n:
                if spaces != 1:
                    return f"trailing CJK char must be followed by 1 space (got {spaces})"
            else:
                nxt = line[j]
                nxt_cp = ord(nxt)
                if _is_han(nxt_cp):
                    if spaces != 1:
                        return f"CJK followed by CJK must have 1 space (got {spaces}) at {i + 1}"
                elif nxt_cp < 0x80:
                    is_fmt = nxt == "%" and bool(FORMAT_TOKEN_RE.match(line, j))
                    expected = 1 if (nxt in _CJK_PUNCT_NO_DOUBLE or is_fmt) else 2
                    if spaces != expected:
                        return (
                            f"CJK followed by ASCII '{nxt}' must have {expected} spaces "
                            f"(got {spaces}) at {i + 1}"
                        )
            i = j
        elif cp < 0x80 and ch != " ":
            spaces = 0
            j = i + 1
            while j < n and line[j] == " ":
                spaces += 1
                j += 1
            if j < n and _is_han(ord(line[j])):
                if ch in _CJK_OPEN_BRACKET:
                    if spaces != 0:
                        return f"opening bracket '{ch}' before CJK must have 0 spaces (got {spaces}) at {i + 1}"
                elif ch == "}":
                    if spaces > 1:
                        return f"placeholder '}}' before CJK must have 0 or 1 space (got {spaces}) at {i + 1}"
                elif spaces != 1:
                    return f"ASCII '{ch}' before CJK must have 1 space (got {spaces}) at {i + 1}"
            i = j
        else:
            i += 1
    return None


def _validate_cjk_spacing(val: str) -> str | None:
    normalized = val.replace("\\n", "\n").replace("^", "\n")
    for line_no, line in enumerate(normalized.split("\n"), start=1):
        err = _validate_cjk_spacing_line(line)
        if err is not None:
            return f"line {line_no}: {err}"
    return None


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


def verify_csv_parity(root_dir: Path) -> int:
    lang_root = root_dir / "languages"
    if not lang_root.is_dir():
        print(f"[csv] ERROR: languages directory missing: {lang_root}", file=sys.stderr)
        return 1

    actual_langs = sorted(p.name for p in lang_root.iterdir() if p.is_dir())
    if tuple(actual_langs) != EXPECTED_LANGUAGES:
        print(
            f"[csv] ERROR: language set mismatch: got {actual_langs}, expected {list(EXPECTED_LANGUAGES)}",
            file=sys.stderr,
        )
        return 1

    parsed: dict[str, list[tuple[str, str]]] = {}
    errors: list[str] = []

    for lang in EXPECTED_LANGUAGES:
        csv_path = lang_root / lang / "inv_overhaul.csv"
        if not csv_path.is_file():
            errors.append(f"{lang}: missing inv_overhaul.csv")
            continue

        raw = csv_path.read_bytes()
        if raw.startswith(b"\xef\xbb\xbf"):
            errors.append(f"{lang}: unexpected UTF-8 BOM")
        if not raw.endswith(b"\r\n"):
            errors.append(f"{lang}: missing trailing CRLF")

        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as exc:
            errors.append(f"{lang}: invalid UTF-8 ({exc})")
            continue

        # Check CRLF line endings strictly (no bare LF or bare CR)
        stripped_crlf = text.replace("\r\n", "")
        if "\n" in stripped_crlf or "\r" in stripped_crlf:
            errors.append(f"{lang}: non-CRLF line ending detected")

        lines = text.split("\r\n")
        if lines and lines[-1] == "":
            lines.pop()

        entries: list[tuple[str, str]] = []
        seen_keys: set[str] = set()
        for idx, line in enumerate(lines, start=1):
            if not line:
                errors.append(f"{lang}:{idx}: empty line")
                continue
            if "\u2014" in line:
                errors.append(f"{lang}:{idx}: forbidden em-dash U+2014")
            if "|" not in line:
                errors.append(f"{lang}:{idx}: missing '|' separator")
                continue
            key, val = line.split("|", 1)
            if not key or key != key.strip():
                errors.append(f"{lang}:{idx}: invalid key '{key}'")
                continue
            if key in seen_keys:
                errors.append(f"{lang}:{idx}: duplicate key '{key}'")
                continue
            if lang in ("cns", "cnt"):
                cjk_err = _validate_cjk_spacing(val)
                if cjk_err is not None:
                    errors.append(f"{lang}:{key}: spacing violation ({cjk_err}): {val!r}")
            seen_keys.add(key)
            entries.append((key, val))

        parsed[lang] = entries

    if "en" in parsed:
        en_entries = parsed["en"]
        en_keys = [k for k, _ in en_entries]
        en_tokens = {k: FORMAT_TOKEN_RE.findall(v) for k, v in en_entries}

        for lang in EXPECTED_LANGUAGES:
            if lang == "en" or lang not in parsed:
                continue
            lang_entries = parsed[lang]
            lang_keys = [k for k, _ in lang_entries]
            if lang_keys != en_keys:
                missing = sorted(set(en_keys) - set(lang_keys))
                extra = sorted(set(lang_keys) - set(en_keys))
                if missing or extra:
                    errors.append(f"{lang}: key set mismatch (missing={missing}, extra={extra})")
                else:
                    errors.append(f"{lang}: key order mismatch vs en")
                continue

            for key, val in lang_entries:
                toks = FORMAT_TOKEN_RE.findall(val)
                if toks != en_tokens[key]:
                    errors.append(
                        f"{lang}:{key}: format tokens {toks} != en {en_tokens[key]}"
                    )

    if errors:
        for err in errors:
            print(f"[csv] FAIL: {err}", file=sys.stderr)
        return 1

    print(
        f"[csv] {len(EXPECTED_LANGUAGES)}/{len(EXPECTED_LANGUAGES)} languages "
        f"({len(parsed['en'])} keys each, UTF-8 no BOM, CRLF, format-token parity) — PASS"
    )
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Run host C++20 unit tests, CSV parity checks, and optional WSE2 prologue verification."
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

    csv_rc = verify_csv_parity(ROOT_DIR)
    if csv_rc != 0:
        return csv_rc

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
