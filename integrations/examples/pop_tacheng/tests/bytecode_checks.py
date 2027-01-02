"""Bytecode, snapshot, gating, and Lua operation cross-check helpers for pop_tacheng tests."""

from __future__ import annotations

import hashlib
import os
import re
from typing import Dict, List, Set, Tuple

from patcher_core import (
    ELSE_TRY,
    EQ,
    OP_MASK,
    OP_WSE_INV_LUA_CALL,
    PatchContext,
    TAG_QSTR,
    TAG_STRING,
    TROOP_SET_SLOT,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_AGENTS,
    TRY_FOR_PARTIES,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    WSE_INV_GET_CONFIG,
    decode_tag,
    find_closing_try,
)

BLOCK_OPEN_OPS = (TRY_BEGIN, TRY_FOR_RANGE, TRY_FOR_RANGE_BACKWARDS, TRY_FOR_PARTIES, TRY_FOR_AGENTS)


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def snapshot_tree(root: str, ignore_backup: bool = True) -> Dict[str, str]:
    out: Dict[str, str] = {}
    for dp, dirs, files in os.walk(root):
        if ignore_backup and ".wse2_inv_patch_backup" in dirs:
            dirs.remove(".wse2_inv_patch_backup")
        dirs.sort()
        for fn in sorted(files):
            full = os.path.join(dp, fn)
            rel = os.path.relpath(full, root).replace("\\", "/")
            out[rel] = sha256_file(full)
    return out


def normalize_handler_name(raw: str) -> str:
    return raw.strip().lower().replace(" ", "_")


def collect_all_4013_and_slot_checks(
    mod_dir: str,
) -> Tuple[List[Tuple[str, str]], List[Tuple[str, int]], List[Tuple[str, List]]]:
    """Scan all 6 patched .txt files for opcode 4013 calls, troop_slot 3800..3899 writes, and blocks."""
    ctx = PatchContext(mod_dir, dry_run=True)
    qs_text: Dict[int, str] = {}
    if ctx.quick_strings is not None:
        for i in range(ctx.quick_strings.count()):
            parts = ctx.quick_strings.lines[1 + i].split(" ", 1)
            qs_text[i] = parts[1] if len(parts) > 1 else ""

    calls_4013: List[Tuple[str, str]] = []
    bad_slots: List[Tuple[str, int]] = []
    all_blocks: List[Tuple[str, List]] = []

    def _scan_ops(where: str, ops) -> None:
        all_blocks.append((where, ops))
        for stmt in ops:
            raw = stmt[0] & OP_MASK
            if raw == OP_WSE_INV_LUA_CALL and len(stmt) >= 2:
                tg, idx = decode_tag(stmt[1])
                if tg == TAG_QSTR:
                    calls_4013.append((where, qs_text.get(idx, f"<missing_qstr:{idx}>")))
                elif tg == TAG_STRING:
                    raise AssertionError(f"{where}: opcode 4013 used strings.txt tag instead of qstr (idx={idx})")
                else:
                    raise AssertionError(f"{where}: opcode 4013 used unexpected arg0 tag={tg} idx={idx}")
            elif raw == TROOP_SET_SLOT and len(stmt) >= 3:
                slot_val = stmt[2]
                if 3800 <= slot_val <= 3899:
                    bad_slots.append((where, slot_val))

    if ctx.scripts is not None:
        for i in range(ctx.scripts.count()):
            name = ctx.scripts.lines[2 + 2 * i].split()[0]
            _, _, ops = ctx.scripts.get_ops(name)
            _scan_ops(f"script:{name}", ops)
    if ctx.triggers is not None:
        for i in range(ctx.triggers.count()):
            _, cond, cons = ctx.triggers.get(i)
            _scan_ops(f"trigger[{i}].cond", cond)
            _scan_ops(f"trigger[{i}].cons", cons)
    if ctx.simple_triggers is not None:
        for i in range(ctx.simple_triggers.count()):
            _, ops = ctx.simple_triggers.get(i)
            _scan_ops(f"simple_trigger[{i}]", ops)
    if ctx.menus is not None:
        for entry in ctx.menus._parse_all():
            _scan_ops(f"menu:{entry.name}.init", entry.init_ops)
            for opt in entry.options:
                _scan_ops(f"menu:{entry.name}.{opt.name}.cond", opt.cond)
                _scan_ops(f"menu:{entry.name}.{opt.name}.cons", opt.cons)
    if ctx.conversation is not None:
        for i in range(ctx.conversation.count()):
            de = ctx.conversation.get(i)
            _scan_ops(f"dialog:{de.dialog_id}.cond", de.cond)
            _scan_ops(f"dialog:{de.dialog_id}.cons", de.cons)
    if ctx.presentations is not None:
        for pname in ctx.syms.presentation_names:
            pe = ctx.presentations.get(pname)
            for t_i, (_, ops) in enumerate(pe.triggers):
                _scan_ops(f"prsnt:{pname}.trg[{t_i}]", ops)

    return calls_4013, bad_slots, all_blocks


def assert_no_try_begin_for_range_antipattern(where: str, ops) -> None:
    """Reject `TRY_BEGIN` whose body starts with `TRY_FOR_RANGE ... 4013 ... TRY_END; ELSE_TRY`."""
    for i in range(len(ops) - 1):
        if (ops[i][0] & OP_MASK) == TRY_BEGIN and (ops[i + 1][0] & OP_MASK) == TRY_FOR_RANGE:
            end_i = find_closing_try(ops, i + 1)
            if end_i + 1 < len(ops) and (ops[end_i + 1][0] & OP_MASK) == ELSE_TRY:
                inner_has_4013 = any((s[0] & OP_MASK) == OP_WSE_INV_LUA_CALL for s in ops[i + 2:end_i])
                if inner_has_4013:
                    raise AssertionError(
                        f"{where}[{i}]: forbidden TRY_BEGIN + TRY_FOR_RANGE(4013) + ELSE_TRY anti-pattern"
                    )


def find_ungated_feature_ops(where: str, ops, qs_text: Dict[int, str]) -> List[str]:
    """Verify every dynamic (4000..4007,4012) and list (4008,4010,4011) opcode is gated by 4009 == 1."""
    dyn_ops = frozenset(list(range(4000, 4008)) + [4012])
    list_ops = frozenset({4008, 4010, 4011})
    violations: List[str] = []
    stack: List[Tuple[int, Dict[int, str], Set[str]]] = [(0, {}, set())]

    for i, stmt in enumerate(ops):
        raw = stmt[0] & OP_MASK
        if raw in BLOCK_OPEN_OPS:
            _, prev_src, prev_gates = stack[-1]
            stack.append((raw, dict(prev_src), set(prev_gates)))
            continue
        if raw == ELSE_TRY:
            if len(stack) > 1:
                open_op = stack[-1][0]
                _, parent_src, parent_gates = stack[-2]
                stack[-1] = (open_op, dict(parent_src), set(parent_gates))
            continue
        if raw == TRY_END:
            if len(stack) > 1:
                stack.pop()
            continue

        _, cfg_src, active_gates = stack[-1]
        if raw == WSE_INV_GET_CONFIG and len(stmt) >= 3:
            tg, idx = decode_tag(stmt[2])
            if tg == TAG_QSTR:
                key = qs_text.get(idx, "")
                if key == "use_dynamic_inventory":
                    cfg_src[stmt[1]] = "dyn"
                elif key == "use_list_inventory":
                    cfg_src[stmt[1]] = "list"
            continue
        if raw == EQ and len(stmt) == 3 and stmt[2] == 1 and stmt[1] in cfg_src:
            if not (stmt[0] & 0xC0000000):  # plain EQ (not NEG / THIS_OR_NEXT)
                active_gates.add(cfg_src[stmt[1]])
            continue
        if raw in dyn_ops and "dyn" not in active_gates:
            violations.append(f"{where}[{i}]: ungated dynamic opcode {raw}")
        elif raw in list_ops and "list" not in active_gates:
            violations.append(f"{where}[{i}]: ungated list opcode {raw}")
    return violations


def collect_lua_env_ops(lua_dir: str) -> Set[str]:
    ops: Set[str] = set()
    pat = re.compile(r'env\.op\(\s*"([a-z0-9_]+)"')
    for dp, _dirs, files in os.walk(lua_dir):
        for fn in files:
            if not fn.endswith(".lua"):
                continue
            with open(os.path.join(dp, fn), encoding="utf-8") as fh:
                for m in pat.finditer(fh.read()):
                    ops.add(m.group(1))
    return ops


def parse_header_operation_names(path: str) -> Set[str]:
    names: Set[str] = set()
    pat = re.compile(r"^\s*([a-z0-9_]+)\s*=\s*\d+", re.MULTILINE)
    with open(path, encoding="utf-8") as fh:
        for m in pat.finditer(fh.read()):
            names.add(m.group(1))
    return names
