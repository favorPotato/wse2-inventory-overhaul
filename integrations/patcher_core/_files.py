"""Lossless Warband .txt/.csv/.ini file parsers, SymbolTable, and path/newline utilities."""

from __future__ import annotations

import os
import re
from collections import Counter
from dataclasses import dataclass
from typing import Callable, Dict, List, Optional, Sequence, Tuple, Union

from ._bytecode import encode_ops, parse_ops
from ._opcodes import (
    MODULE_INI_BEGIN,
    MODULE_INI_END,
    Op,
    PatchError,
)


def norm_rel_path(path: str, *, allow_leading_slash: bool = True) -> str:
    """Normalize and validate a relative path inside a module directory."""
    if not path or "\x00" in path:
        raise PatchError(f"Unsafe relative path: {path!r}")
    if re.match(r"^[A-Za-z]:", path):
        raise PatchError(f"Absolute drive path not allowed: {path!r}")
    if not allow_leading_slash and path.startswith(("/", "\\")):
        raise PatchError(f"Absolute path not allowed: {path!r}")
    rel = path.replace("\\", "/")
    if allow_leading_slash:
        rel = rel.lstrip("/")
    if not rel or ".." in rel.split("/"):
        raise PatchError(f"Unsafe relative path: {path!r}")
    return rel


def detect_newline(data: Union[bytes, str]) -> str:
    """Strictly detect dominant CRLF vs LF line ending without letting a single stray CRLF flip an LF file."""
    if isinstance(data, bytes):
        crlf = data.count(b"\r\n")
        bare_lf = data.count(b"\n") - crlf
    else:
        crlf = data.count("\r\n")
        bare_lf = data.count("\n") - crlf
    return "\r\n" if crlf > bare_lf else "\n"


def _read_bytes(path: str) -> bytes:
    with open(path, "rb") as fh:
        return fh.read()


def _read_text(path: str, encoding: str = "latin-1") -> str:
    with open(path, encoding=encoding) as fh:
        return fh.read()


def _read_raw_text(path: str, encoding: str = "latin-1") -> Tuple[bytes, str, str, bool]:
    raw_bytes = _read_bytes(path)
    payload = raw_bytes
    has_bom = payload.startswith(b"\xef\xbb\xbf")
    if has_bom:
        payload = payload[3:]
    newline = detect_newline(payload)
    text = payload.decode(encoding)
    return raw_bytes, text, newline, has_bom


def _write_raw_text(path: str, text: str, *, encoding: str = "latin-1", has_bom: bool = False) -> None:
    data = (b"\xef\xbb\xbf" if has_bom else b"") + text.encode(encoding)
    with open(path, "wb") as fh:
        fh.write(data)


def _bump_count_line(line: str, delta: int) -> str:
    m = re.match(r"^(\s*)(-?\d+)(.*)$", line)
    if not m:
        raise PatchError(f"Cannot bump count line: {line!r}")
    return f"{m.group(1)}{int(m.group(2)) + delta}{m.group(3)}"


def _first_map(names: Sequence[str]) -> Dict[str, int]:
    """Build name -> index mapping strictly keeping the FIRST occurrence."""
    out: Dict[str, int] = {}
    for i, nm in enumerate(names):
        out.setdefault(nm, i)
    return out


# ---------------------------------------------------------------------------
# Generic scene chest exception extractor
# ---------------------------------------------------------------------------

def parse_scene_chest_troops(scenes_path: str, *, text: Optional[str] = None) -> Dict[str, int]:
    """Parse `scenes.txt` and return `{scn_id: first_chest_troop_idx}` for scenes declaring chests."""
    if text is None:
        if not os.path.exists(scenes_path):
            return {}
        text = _read_text(scenes_path, encoding="latin-1")
    lines = text.splitlines()
    if len(lines) < 2:
        return {}
    count = int(lines[1].strip())
    out: Dict[str, int] = {}
    idx = 2
    for _ in range(count):
        while idx < len(lines) and not lines[idx].strip():
            idx += 1
        if idx + 3 >= len(lines):
            break
        hdr = lines[idx].split()
        scn_id = hdr[0]
        chest_toks = lines[idx + 2].split()
        if chest_toks:
            num_chests = int(chest_toks[0])
            if num_chests > 0 and len(chest_toks) >= 2:
                out[scn_id] = int(chest_toks[1])
        idx += 4
    return out


def extract_scene_chest_exceptions(
    scenes_path: str,
    parties: Dict[str, int],
    troops: Dict[str, int],
    town_prefix: str,
    castle_prefix: str,
    *,
    scene_suffix: str = "_castle",
    expected_town_delta: Optional[int] = None,
    expected_castle_delta: Optional[int] = None,
    scenes_text: Optional[str] = None,
) -> Dict[int, int]:
    """Detect non-linear `{center_party_idx: chest_troop_idx}` mappings from `scenes.txt`.

    For each party whose ID starts with `town_prefix` or `castle_prefix`, looks up its hall
    scene (`scn_<center_suffix><scene_suffix>`), compares its first chest troop index against
    the dominant `chest_troop_idx - party_idx` offset (or explicit expected delta), and
    returns only the exceptions. Empty prefixes are skipped.
    """
    scene_chests = parse_scene_chest_troops(scenes_path, text=scenes_text)
    num_troops = (max(troops.values()) + 1) if troops else 0

    def _collect(prefix: str, expected_delta: Optional[int]) -> Dict[int, int]:
        if not prefix:
            return {}
        pairs: List[Tuple[int, int]] = []
        strip_p = prefix[2:] if prefix.startswith("p_") else prefix
        for party_id, party_idx in sorted(parties.items(), key=lambda kv: kv[1]):
            if not party_id.startswith(prefix):
                continue
            raw_suffix = party_id[len(prefix):]
            candidates = (
                f"scn_{strip_p}{raw_suffix}{scene_suffix}",
                f"scn_{party_id[2:] if party_id.startswith('p_') else party_id}{scene_suffix}",
            )
            chest_idx = None
            for cand in candidates:
                if cand in scene_chests:
                    chest_idx = scene_chests[cand]
                    break
            if chest_idx is None:
                continue
            if num_troops and not (0 <= chest_idx < num_troops):
                continue
            pairs.append((party_idx, chest_idx))
        if not pairs:
            return {}
        if expected_delta is None:
            delta_counts = Counter(ch - pi for pi, ch in pairs)
            expected_delta = delta_counts.most_common(1)[0][0]
        return {pi: ch for pi, ch in pairs if (ch - pi) != expected_delta}

    exceptions: Dict[int, int] = {}
    exceptions.update(_collect(town_prefix, expected_town_delta))
    exceptions.update(_collect(castle_prefix, expected_castle_delta))
    return exceptions


# ---------------------------------------------------------------------------
# Lossless file classes
# ---------------------------------------------------------------------------

class TextFileBase:
    encoding = "latin-1"

    def __init__(self, path: str) -> None:
        self.path = path
        self.original_bytes, text, self.newline, self.has_bom = _read_raw_text(path, self.encoding)
        self.lines = text.split(self.newline)
        self.dirty = False

    def render(self) -> str:
        return self.newline.join(self.lines)

    def render_bytes(self) -> bytes:
        return (b"\xef\xbb\xbf" if self.has_bom else b"") + self.render().encode(self.encoding)

    def save(self) -> None:
        if self.dirty:
            _write_raw_text(self.path, self.render(), encoding=self.encoding, has_bom=self.has_bom)

    def verify_roundtrip(self) -> None:
        if self.render_bytes() != self.original_bytes:
            raise PatchError(f"{os.path.basename(self.path)}: raw byte render mismatch")


class SymbolTable:
    """Read-only index table for a Warband module directory using first-occurrence semantics."""

    def __init__(self, mod_dir: str, *, _preloaded: Optional[Dict[str, TextFileBase]] = None) -> None:
        self.mod_dir = mod_dir
        self._preloaded = _preloaded or {}
        self.troop_names: List[str] = self._load_re_opt("troops.txt", r"^(trp_\S+)")
        self.item_names: List[str] = self._load_re_opt("item_kinds1.txt", r"^ (itm_\S+)")
        self.script_names: List[str] = self._load_scripts()
        self.string_names: List[str] = self._load_re_opt("strings.txt", r"^(str_\S+)")
        self.quick_string_names: List[str] = self._load_quick_strings()
        self.variable_names: List[str] = self._load_lines_opt("variables.txt")
        self.party_names: List[str] = self._load_re_opt("parties.txt", r"^ \d+ \d+ \d+ (p_\S+)")
        self.party_template_names: List[str] = self._load_re_opt("party_templates.txt", r"^(pt_\S+)")
        self.faction_names: List[str] = self._load_re_opt("factions.txt", r"^(fac_\S+)")
        self.skill_names: List[str] = self._load_re_opt("skills.txt", r"^(skl_\S+)")
        self.menu_names: List[str] = self._load_re_opt("menus.txt", r"^(menu_\S+)")
        self.presentation_names: List[str] = self._load_re_opt("presentations.txt", r"^(prsnt_\S+)")
        self.scene_names: List[str] = self._load_re_opt("scenes.txt", r"^(scn_\S+)")

        self.troops: Dict[str, int] = _first_map(self.troop_names)
        self.items: Dict[str, int] = _first_map(self.item_names)
        self.scripts: Dict[str, int] = _first_map(self.script_names)
        self.strings: Dict[str, int] = _first_map(self.string_names)
        self.quick_strings: Dict[str, int] = _first_map(self.quick_string_names)
        self.variables: Dict[str, int] = _first_map(self.variable_names)
        self.parties: Dict[str, int] = _first_map(self.party_names)
        self.party_templates: Dict[str, int] = _first_map(self.party_template_names)
        self.factions: Dict[str, int] = _first_map(self.faction_names)
        self.skills: Dict[str, int] = _first_map(self.skill_names)
        self.menus: Dict[str, int] = _first_map(self.menu_names)
        self.presentations: Dict[str, int] = _first_map(self.presentation_names)
        self.scenes: Dict[str, int] = _first_map(self.scene_names)

    def _read_opt(self, rel: str) -> Optional[str]:
        if rel in self._preloaded:
            return self._preloaded[rel].render()
        path = os.path.join(self.mod_dir, rel)
        if not os.path.exists(path):
            return None
        return _read_text(path, encoding="latin-1")

    def _lines_opt(self, rel: str) -> Optional[List[str]]:
        if rel in self._preloaded:
            return self._preloaded[rel].lines
        data = self._read_opt(rel)
        if data is None:
            return None
        return data.splitlines()

    def _load_lines_opt(self, rel: str) -> List[str]:
        lines = self._lines_opt(rel)
        if lines is None:
            return []
        return [ln.strip() for ln in lines if ln.strip() != ""]

    def _load_re_opt(self, rel: str, pattern: str) -> List[str]:
        data = self._read_opt(rel)
        if data is None:
            return []
        return re.findall(pattern, data, re.M)

    def _load_scripts(self) -> List[str]:
        lines = self._lines_opt("scripts.txt")
        if lines is None or len(lines) < 2:
            return []
        count = int(lines[1].strip())
        return [lines[2 + 2 * i].split()[0] for i in range(count)]

    def _load_quick_strings(self) -> List[str]:
        lines = self._lines_opt("quick_strings.txt")
        if not lines:
            return []
        count = int(lines[0].strip())
        return [lines[1 + i].split(" ", 1)[0] for i in range(count)]

    def register_script(self, name: str) -> int:
        if name in self.scripts:
            return self.scripts[name]
        idx = len(self.script_names)
        self.script_names.append(name)
        self.scripts.setdefault(name, idx)
        return idx

    def register_string(self, name: str) -> int:
        if name in self.strings:
            return self.strings[name]
        idx = len(self.string_names)
        self.string_names.append(name)
        self.strings.setdefault(name, idx)
        return idx

    def register_quick_string(self, name: str) -> int:
        if name in self.quick_strings:
            return self.quick_strings[name]
        idx = len(self.quick_string_names)
        self.quick_string_names.append(name)
        self.quick_strings.setdefault(name, idx)
        return idx


class ScriptsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def _find(self, name: str) -> Optional[int]:
        for i in range(self.count()):
            if self.lines[2 + 2 * i].split()[0] == name:
                return i
        return None

    def get_ops(self, name: str) -> Tuple[int, str, List[Op]]:
        idx = self._find(name)
        if idx is None:
            raise PatchError(f"Script not found: {name}")
        hdr = self.lines[2 + 2 * idx]
        ops, _ = parse_ops(self.lines[3 + 2 * idx].split(), 0)
        return idx, hdr, ops

    def set_ops(self, name: str, ops: Sequence[Op], *, hdr: Optional[str] = None) -> int:
        idx = self._find(name)
        if idx is None:
            raise PatchError(f"Script not found: {name}")
        if hdr is not None:
            self.lines[2 + 2 * idx] = hdr
        self.lines[3 + 2 * idx] = f" {encode_ops(ops)} "
        self.dirty = True
        return idx

    def ensure(self, name: str, ops: Sequence[Op]) -> Tuple[int, bool]:
        idx = self._find(name)
        body = f" {encode_ops(ops)} "
        if idx is not None:
            self.lines[3 + 2 * idx] = body
            self.dirty = True
            return idx, False
        idx = self.count()
        insert_at = 2 + 2 * idx
        self.lines[insert_at:insert_at] = [f"{name} -1", body]
        self.lines[1] = _bump_count_line(self.lines[1], 1)
        self.dirty = True
        return idx, True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        for i in range(self.count()):
            toks = self.lines[3 + 2 * i].split()
            ops, end = parse_ops(toks, 0)
            if end != len(toks):
                raise PatchError(f"scripts.txt[{i}] trailing tokens")
            enc_toks = encode_ops(ops).split()
            re_ops, re_end = parse_ops(enc_toks, 0)
            if re_end != len(enc_toks) or re_ops != ops:
                raise PatchError(f"scripts.txt[{i}] semantic roundtrip mismatch")


class TriggersFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def get(self, idx: int) -> Tuple[str, List[Op], List[Op]]:
        if not (0 <= idx < self.count()):
            raise PatchError(f"Trigger index out of range: {idx}")
        parts = self.lines[2 + idx].split("  ")
        if len(parts) < 3:
            toks = self.lines[2 + idx].split()
            timing = " ".join(toks[:3])
            cond, k = parse_ops(toks, 3)
            cons, _ = parse_ops(toks, k)
            return timing, cond, cons
        timing = parts[0]
        cond, _ = parse_ops(parts[1].split(), 0)
        cons, _ = parse_ops(parts[2].split(), 0)
        return timing, cond, cons

    def set(self, idx: int, timing: str, cond: Sequence[Op], cons: Sequence[Op]) -> None:
        self.lines[2 + idx] = f"{timing}  {encode_ops(cond)}  {encode_ops(cons)} "
        self.dirty = True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        for i in range(self.count()):
            timing, cond, cons = self.get(i)
            re_line = f"{timing}  {encode_ops(cond)}  {encode_ops(cons)} "
            if re_line != self.lines[2 + i]:
                toks = self.lines[2 + i].split()
                c1, k = parse_ops(toks, 3)
                c2, end = parse_ops(toks, k)
                if end != len(toks) or c1 != cond or c2 != cons:
                    raise PatchError(f"triggers.txt[{i}] roundtrip mismatch")


class SimpleTriggersFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def get(self, idx: int) -> Tuple[str, List[Op]]:
        if not (0 <= idx < self.count()):
            raise PatchError(f"Simple trigger index out of range: {idx}")
        interval, body = self.lines[2 + idx].split("  ", 1)
        ops, _ = parse_ops(body.split(), 0)
        return interval, ops

    def set(self, idx: int, interval: str, ops: Sequence[Op]) -> None:
        self.lines[2 + idx] = f"{interval}  {encode_ops(ops)} "
        self.dirty = True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        for i in range(self.count()):
            _, ops = self.get(i)
            enc_toks = encode_ops(ops).split()
            re_ops, end = parse_ops(enc_toks, 0)
            if end != len(enc_toks) or re_ops != ops:
                raise PatchError(f"simple_triggers.txt[{i}] roundtrip mismatch")


@dataclass
class MenuOption:
    name: str
    cond: List[Op]
    text: str
    cons: List[Op]
    door_text: str


@dataclass
class MenuEntry:
    name: str
    flags: str
    text: str
    mesh: str
    init_ops: List[Op]
    options: List[MenuOption]
    raw_line_span: Tuple[int, int]


class MenusFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def _parse_all(self) -> List[MenuEntry]:
        non_empty_indices = [i for i, ln in enumerate(self.lines) if i >= 2 and ln.strip()]
        n = self.count()
        ptr = 0
        out: List[MenuEntry] = []

        def take_tokens() -> Tuple[List[str], int]:
            nonlocal ptr
            if ptr >= len(non_empty_indices):
                raise PatchError("menus.txt truncated unexpectedly")
            li = non_empty_indices[ptr]
            ptr += 1
            return self.lines[li].split(), li

        for _ in range(n):
            toks, start_li = take_tokens()
            mname, flags, text, mesh = toks[0], toks[1], toks[2], toks[3]
            init_ops, p_i = parse_ops(toks, 4)
            nopts = int(toks[p_i])
            buf = toks[p_i + 1:]
            end_li = start_li

            def ensure(k: int) -> None:
                nonlocal buf, end_li
                while len(buf) < k:
                    more, li = take_tokens()
                    end_li = li
                    buf.extend(more)

            opts: List[MenuOption] = []
            for _ in range(nopts):
                ensure(2)
                oname = buf[0]
                pos_i = 1
                c1 = int(buf[pos_i])
                pos_i += 1
                cond: List[Op] = []
                for _ in range(c1):
                    ensure(pos_i + 2)
                    op = int(buf[pos_i])
                    ac = int(buf[pos_i + 1])
                    pos_i += 2
                    ensure(pos_i + ac)
                    cond.append((op,) + tuple(int(x) for x in buf[pos_i:pos_i + ac]))
                    pos_i += ac
                ensure(pos_i + 2)
                otext = buf[pos_i]
                pos_i += 1
                c2 = int(buf[pos_i])
                pos_i += 1
                cons: List[Op] = []
                for _ in range(c2):
                    ensure(pos_i + 2)
                    op = int(buf[pos_i])
                    ac = int(buf[pos_i + 1])
                    pos_i += 2
                    ensure(pos_i + ac)
                    cons.append((op,) + tuple(int(x) for x in buf[pos_i:pos_i + ac]))
                    pos_i += ac
                ensure(pos_i + 1)
                dtext = buf[pos_i]
                pos_i += 1
                buf = buf[pos_i:]
                opts.append(MenuOption(oname, cond, otext, cons, dtext))

            if buf:
                raise PatchError(f"menus.txt[{mname}] leftover tokens: {buf[:8]!r}")
            out.append(MenuEntry(mname, flags, text, mesh, init_ops, opts, (start_li, end_li + 1)))

        if ptr != len(non_empty_indices):
            raise PatchError(
                f"menus.txt trailing lines: consumed {ptr} of {len(non_empty_indices)}"
            )
        return out

    def get(self, name: str) -> MenuEntry:
        for entry in self._parse_all():
            if entry.name == name:
                return entry
        raise PatchError(f"Menu not found: {name}")

    def set(self, entry: MenuEntry) -> None:
        hdr = f"{entry.name} {entry.flags} {entry.text} {entry.mesh} {encode_ops(entry.init_ops)} {len(entry.options)}"
        opt_parts: List[str] = [
            f" {o.name}  {encode_ops(o.cond)}  {o.text}  {encode_ops(o.cons)}  {o.door_text} "
            for o in entry.options
        ]
        new_lines = [hdr] + (["".join(opt_parts)] if opt_parts else [])
        lo, hi = entry.raw_line_span
        self.lines[lo:hi] = new_lines
        self.dirty = True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        entries = self._parse_all()
        if len(entries) != self.count():
            raise PatchError(f"menus.txt count mismatch: parsed {len(entries)} vs {self.count()}")


@dataclass
class PresentationEntry:
    name: str
    header: str
    triggers: List[Tuple[str, List[Op]]]
    raw_line_span: Tuple[int, int]


class PresentationsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def get(self, name: str) -> PresentationEntry:
        idx = 2
        for _ in range(self.count()):
            while idx < len(self.lines) and not self.lines[idx].strip():
                idx += 1
            start_li = idx
            header = self.lines[idx]
            hdr_toks = header.split()
            pname = hdr_toks[0]
            ntrg = int(hdr_toks[3])
            idx += 1
            trgs: List[Tuple[str, List[Op]]] = []
            for _ in range(ntrg):
                interval, body = self.lines[idx].split("  ", 1)
                ops, _ = parse_ops(body.split(), 0)
                trgs.append((interval, ops))
                idx += 1
            if pname == name:
                return PresentationEntry(pname, header, trgs, (start_li, idx))
        raise PatchError(f"Presentation not found: {name}")

    def set(self, entry: PresentationEntry) -> None:
        new_lines = [entry.header] + [f"{iv}  {encode_ops(ops)} " for iv, ops in entry.triggers]
        lo, hi = entry.raw_line_span
        self.lines[lo:hi] = new_lines
        self.dirty = True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        idx = 2
        for i in range(self.count()):
            while idx < len(self.lines) and not self.lines[idx].strip():
                idx += 1
            hdr_toks = self.lines[idx].split()
            ntrg = int(hdr_toks[3])
            idx += 1
            for t in range(ntrg):
                _, body = self.lines[idx].split("  ", 1)
                _, end = parse_ops(body.split(), 0)
                if end != len(body.split()):
                    raise PatchError(f"presentations.txt[{i}].trg[{t}] trailing tokens")
                idx += 1


@dataclass
class DialogEntry:
    index: int
    dialog_id: str
    speaker: str
    state: str
    cond: List[Op]
    text: str
    end_state: str
    cons: List[Op]
    voiceover: str


class ConversationFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def get(self, idx: int) -> DialogEntry:
        raw = self.lines[2 + idx]
        toks = raw.split()
        did, spk, st = toks[0], toks[1], toks[2]
        cond, k = parse_ops(toks, 3)
        text = toks[k]
        end_st = toks[k + 1]
        cons, k2 = parse_ops(toks, k + 2)
        vo = toks[k2] if k2 < len(toks) else "NO_VOICEOVER"
        return DialogEntry(idx, did, spk, st, cond, text, end_st, cons, vo)

    def set(self, entry: DialogEntry) -> None:
        self.lines[2 + entry.index] = (
            f"{entry.dialog_id} {entry.speaker} {entry.state}  "
            f"{encode_ops(entry.cond)} {entry.text}  {entry.end_state}  "
            f"{encode_ops(entry.cons)} {entry.voiceover} "
        )
        self.dirty = True

    def find(self, match_fn: Callable[[DialogEntry], bool]) -> List[DialogEntry]:
        return [d for i in range(self.count()) if match_fn(d := self.get(i))]

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        for i in range(self.count()):
            toks = self.lines[2 + i].split()
            cond, k = parse_ops(toks, 3)
            cons, _ = parse_ops(toks, k + 2)
            enc1 = encode_ops(cond).split()
            enc2 = encode_ops(cons).split()
            re_c1, e1 = parse_ops(enc1, 0)
            re_c2, e2 = parse_ops(enc2, 0)
            if re_c1 != cond or re_c2 != cons or e1 != len(enc1) or e2 != len(enc2):
                raise PatchError(f"conversation.txt[{i}] roundtrip mismatch")


class StringsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def _find(self, name: str) -> Optional[int]:
        for i in range(self.count()):
            if self.lines[2 + i].split(" ", 1)[0] == name:
                return i
        return None

    def ensure(self, name: str, en_text: str) -> Tuple[int, bool]:
        if not name or any(c.isspace() or ord(c) < 32 or ord(c) == 127 for c in name):
            raise ValueError(f"string id must not be empty or contain whitespace/control chars: {name!r}")
        if any(ord(c) < 32 or ord(c) == 127 for c in en_text):
            raise ValueError(f"string text must not contain control chars: {en_text!r}")
        idx = self._find(name)
        line = f"{name} {en_text.replace(' ', '_')}"
        if idx is not None:
            self.lines[2 + idx] = line
            self.dirty = True
            return idx, False
        idx = self.count()
        insert_at = 2 + idx
        self.lines[insert_at:insert_at] = [line]
        self.lines[1] = _bump_count_line(self.lines[1], 1)
        self.dirty = True
        return idx, True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2 + self.count():
            raise PatchError("strings.txt shorter than declared count")


class QuickStringsFile(TextFileBase):
    """Lossless parser and appender for Warband `quick_strings.txt`.

    Format: line 0 is integer count; lines 1..count are `<qstr_id> <text_with_underscores>`.
    """

    def count(self) -> int:
        return int(self.lines[0].strip())

    def _find(self, qstr_id: str) -> Optional[int]:
        for i in range(self.count()):
            if self.lines[1 + i].split(" ", 1)[0] == qstr_id:
                return i
        return None

    def get(self, qstr_id: str) -> Tuple[int, str]:
        idx = self._find(qstr_id)
        if idx is None:
            raise PatchError(f"Quick string not found: {qstr_id}")
        parts = self.lines[1 + idx].split(" ", 1)
        return idx, (parts[1] if len(parts) > 1 else "")

    def ensure(self, qstr_id: str, text: str) -> Tuple[int, bool]:
        if not qstr_id or any(c.isspace() or ord(c) < 32 or ord(c) == 127 for c in qstr_id):
            raise ValueError(f"quick_string id must not be empty or contain whitespace/control chars: {qstr_id!r}")
        if any(ord(c) < 32 or ord(c) == 127 for c in text):
            raise ValueError(f"quick_string text must not contain control chars: {text!r}")
        encoded_text = text.replace(" ", "_")
        line = f"{qstr_id} {encoded_text}"
        idx = self._find(qstr_id)
        if idx is not None:
            if self.lines[1 + idx] != line:
                self.lines[1 + idx] = line
                self.dirty = True
            return idx, False
        idx = self.count()
        insert_at = 1 + idx
        self.lines[insert_at:insert_at] = [line]
        self.lines[0] = _bump_count_line(self.lines[0], 1)
        self.dirty = True
        return idx, True

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        n = self.count()
        if len(self.lines) < 1 + n:
            raise PatchError(f"quick_strings.txt shorter than declared count ({n})")
        for i in range(n):
            if " " not in self.lines[1 + i]:
                raise PatchError(f"quick_strings.txt[{i}] missing space separator: {self.lines[1 + i]!r}")


class SkillsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[0].strip())

    def patch_desc(self, skill_id: str, en_desc: str) -> str:
        if any(ord(c) < 32 or ord(c) == 127 for c in en_desc):
            raise ValueError(f"skill description must not contain control chars: {en_desc!r}")
        safe = en_desc.replace(" ", "_")
        for i in range(1, 1 + self.count()):
            raw_line = self.lines[i]
            first_tok = raw_line.lstrip().split(" ", 1)[0]
            if first_tok == skill_id:
                m = re.match(r"^(\s*\S+\s+\S+\s+\S+\s+\S+\s+)(\S+)(\s*)$", raw_line)
                if not m:
                    raise PatchError(f"Unexpected skills.txt line format for {skill_id}: {raw_line!r}")
                self.lines[i] = f"{m.group(1)}{safe}{m.group(3)}"
                self.dirty = True
                return raw_line
        raise PatchError(f"Skill not found in skills.txt: {skill_id}")

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 1 + self.count():
            raise PatchError("skills.txt shorter than declared count")


class ItemsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2:
            raise PatchError("item_kinds1.txt missing header")


class TroopsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2:
            raise PatchError("troops.txt missing header")


class PartiesFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].split()[0])

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2:
            raise PatchError("parties.txt missing header")


class FactionsFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2:
            raise PatchError("factions.txt missing header")


class VariablesFile(TextFileBase):
    def count(self) -> int:
        return sum(1 for ln in self.lines if ln.strip())

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()


class ScenesFile(TextFileBase):
    def count(self) -> int:
        return int(self.lines[1].strip())

    def chest_troops(self) -> Dict[str, int]:
        return parse_scene_chest_troops(self.path, text=self.render())

    def verify_roundtrip(self) -> None:
        super().verify_roundtrip()
        if len(self.lines) < 2:
            raise PatchError("scenes.txt missing header")


class CsvFile(TextFileBase):
    encoding = "utf-8"

    def _find(self, key: str) -> Optional[int]:
        prefix = key + "|"
        for i, ln in enumerate(self.lines):
            if ln.startswith(prefix):
                return i
        return None

    def get(self, key: str) -> Optional[str]:
        idx = self._find(key)
        return self.lines[idx] if idx is not None else None

    def ensure(self, key: str, value: str) -> Tuple[bool, Optional[str]]:
        idx = self._find(key)
        line = f"{key}|{value}"
        if idx is not None:
            old = self.lines[idx]
            if old != line:
                self.lines[idx] = line
                self.dirty = True
            return False, old
        insert_at = len(self.lines) - 1 if self.lines and self.lines[-1] == "" else len(self.lines)
        self.lines[insert_at:insert_at] = [line]
        self.dirty = True
        return True, None

    def remove(self, key: str) -> None:
        idx = self._find(key)
        if idx is not None:
            del self.lines[idx]
            self.dirty = True


class ModuleIniFile(TextFileBase):
    def _find_managed_block_span(self) -> Optional[Tuple[int, int]]:
        b_count = self.lines.count(MODULE_INI_BEGIN)
        e_count = self.lines.count(MODULE_INI_END)
        if b_count == 0 and e_count == 0:
            return None
        if b_count != 1 or e_count != 1:
            raise PatchError("Corrupt managed block in module.ini: unmatched or duplicate markers")
        b = self.lines.index(MODULE_INI_BEGIN)
        e = self.lines.index(MODULE_INI_END)
        if e < b:
            raise PatchError("Corrupt managed block in module.ini: end marker precedes begin marker")
        return b, e

    def set_managed_block(self, kv_dict: Dict[str, int]) -> None:
        span = self._find_managed_block_span()
        if span is not None:
            b, e = span
            del self.lines[b:e + 1]
            while self.lines and self.lines[-1] == "":
                self.lines.pop()

        block = [MODULE_INI_BEGIN] + [f"{k} = {int(v)}" for k, v in kv_dict.items()] + [MODULE_INI_END]
        if self.lines and self.lines[-1] == "":
            self.lines[-1:-1] = [""] + block
        else:
            self.lines.extend([""] + block + [""])
        self.dirty = True

    def remove_managed_block(self) -> None:
        span = self._find_managed_block_span()
        if span is not None:
            b, e = span
            if b > 0 and self.lines[b - 1] == "":
                b -= 1
            del self.lines[b:e + 1]
            self.dirty = True
