"""Warband CNS typography validator (aligned with `lua/wse2_inv/text.lua`)."""

from __future__ import annotations

from typing import Dict, Optional

from ._opcodes import PatchError

_FORBIDDEN_CNS_CHARS: Dict[int, str] = {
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

_CNS_PUNCT_NO_DOUBLE = frozenset(":,.;!?)]")
_CNS_OPEN_BRACKET = frozenset("([")
_CNS_TRAIL_PUNCT = frozenset(":,.;!?)]")


def _is_han(cp: int) -> bool:
    return (
        (0x4E00 <= cp <= 0x9FFF)
        or (0x3400 <= cp <= 0x4DBF)
        or (0xF900 <= cp <= 0xFAFF)
    )


def _validate_cns_line(line: str) -> Optional[str]:
    n = len(line)
    if n == 0:
        return None
    for idx, ch in enumerate(line):
        cp = ord(ch)
        if cp in _FORBIDDEN_CNS_CHARS:
            return f"forbidden char U+{cp:04X} ({_FORBIDDEN_CNS_CHARS[cp]}) at index {idx + 1}"
    if n >= 2 and line[-1] == " " and line[-2] in _CNS_TRAIL_PUNCT:
        return "trailing space after punctuation"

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
                    return f"trailing han char must be followed by 1 space (got {spaces})"
            else:
                nxt = line[j]
                nxt_cp = ord(nxt)
                if _is_han(nxt_cp):
                    if spaces != 1:
                        return f"han followed by han must have 1 space (got {spaces}) at {i + 1}"
                elif nxt_cp < 0x80:
                    expected = 1 if nxt in _CNS_PUNCT_NO_DOUBLE else 2
                    if spaces != expected:
                        return (
                            f"han followed by ASCII '{nxt}' must have {expected} spaces "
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
                if ch in _CNS_OPEN_BRACKET:
                    if spaces != 0:
                        return (
                            f"opening bracket '{ch}' before han must have 0 spaces "
                            f"(got {spaces}) at {i + 1}"
                        )
                elif ch == "}":
                    if spaces > 1:
                        return (
                            f"placeholder '}}' before han must have 0 or 1 space "
                            f"(got {spaces}) at {i + 1}"
                        )
                elif spaces != 1:
                    return (
                        f"ASCII '{ch}' before han must have 1 space "
                        f"(got {spaces}) at {i + 1}"
                    )
            i = j
        else:
            i += 1
    return None


def validate_cns_spacing(text: str, key: str = "<text>") -> None:
    """Validate Warband CNS spacing rules (aligned with `lua/wse2_inv/text.lua`)."""
    if not isinstance(text, str):
        raise PatchError(f"CNS spacing violation in '{key}': value must be str")
    normalized = text.replace("\\n", "\n").replace("^", "\n")
    for line_no, line in enumerate(normalized.split("\n"), start=1):
        err = _validate_cns_line(line)
        if err is not None:
            raise PatchError(f"CNS spacing violation in '{key}' line {line_no}: {err} ({text!r})")
