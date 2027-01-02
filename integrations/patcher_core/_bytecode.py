"""Warband bytecode encode/decode, block matching, safety validator, and emitters."""

from __future__ import annotations

from typing import TYPE_CHECKING, List, Optional, Sequence, Tuple

from ._opcodes import (
    BytecodeValidationError,
    CALL_SCRIPT,
    ELSE_TRY,
    EQ,
    FAILABLE_OPS,
    LHS_OPS,
    NEG,
    OP_ARITY,
    OP_MASK,
    OP_WSE_INV_LUA_CALL,
    Op,
    PatchError,
    SENTINEL,
    SET_INVENTORY_LEFT_TITLE,
    SET_INVENTORY_STATUS_BAR_TEXT,
    SET_RESULT_STRING,
    STR_CLEAR,
    STR_STORE_ITEM_NAME,
    STR_STORE_PARTY_NAME,
    STR_STORE_STRING,
    STR_STORE_TROOP_NAME,
    TAG_GLOBAL,
    TAG_ITEM,
    TAG_LOCAL,
    TAG_QSTR,
    TAG_REG,
    TAG_SCRIPT,
    TAG_SREG,
    TAG_STRING,
    TAG_TROOP,
    THIS_OR_NEXT,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_AGENTS,
    TRY_FOR_PARTIES,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    WSE_INV_GET_CONFIG,
    WSE_INV_IS_ITEM_LOCKED,
    WSE_INV_SET_LEFT_ORDERED_SLOTS,
    WSE_INV_SET_STATUS_BAR_TOOLTIP,
    decode_tag,
)

if TYPE_CHECKING:
    from ._files import SymbolTable

BLOCK_OPEN_OPS = frozenset({
    TRY_BEGIN,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    TRY_FOR_PARTIES,
    TRY_FOR_AGENTS,
})


def find_closing_try(ops: Sequence[Op], start_idx: int) -> int:
    """Return the index of the `TRY_END` matching the block opened at `start_idx`."""
    if not (0 <= start_idx < len(ops)) or (ops[start_idx][0] & OP_MASK) not in BLOCK_OPEN_OPS:
        raise PatchError(f"Expected block-opening opcode at index {start_idx}")
    depth = 0
    for i in range(start_idx, len(ops)):
        raw = ops[i][0] & OP_MASK
        if raw in BLOCK_OPEN_OPS:
            depth += 1
        elif raw == TRY_END:
            depth -= 1
            if depth == 0:
                return i
    raise PatchError(f"Unclosed try block starting at index {start_idx}")


def parse_ops(tokens: Sequence[str], idx: int) -> Tuple[List[Op], int]:
    """Decode one Warband statement block starting at tokens[idx]."""
    count = int(tokens[idx])
    idx += 1
    out: List[Op] = []
    for _ in range(count):
        opcode = int(tokens[idx])
        argc = int(tokens[idx + 1])
        idx += 2
        args = tuple(int(x) for x in tokens[idx:idx + argc])
        if len(args) != argc:
            raise PatchError(f"Truncated operand list for opcode {opcode}: expected {argc}, got {len(args)}")
        idx += argc
        out.append((opcode,) + args)
    return out, idx


def encode_ops(ops: Sequence[Op]) -> str:
    """Encode a list of statement tuples `(opcode, arg0, ...)` into Warband text format."""
    parts: List[str] = [str(len(ops))]
    for stmt in ops:
        opcode = int(stmt[0])
        args = stmt[1:]
        parts.append(str(opcode))
        parts.append(str(len(args)))
        for a in args:
            parts.append(str(int(a)))
    return " ".join(parts)


def _check_roundtrip(ops: Sequence[Op], label: str) -> None:
    encoded = encode_ops(ops)
    toks = encoded.split()
    decoded, end = parse_ops(toks, 0)
    if end != len(toks) or decoded != [tuple(int(x) for x in s) for s in ops]:
        raise BytecodeValidationError(f"{label}: encode/decode roundtrip mismatch")


def validate_ops(
    ops: Sequence[Op],
    *,
    is_cf: bool = False,
    label: str = "",
    syms: Optional["SymbolTable"] = None,
    allow_top_level_cond: bool = False,
) -> None:
    """Strictly validate Warband bytecode against engine safety rules."""
    where = label or "<block>"
    depth = 0
    pending_or = False

    for i, stmt in enumerate(ops):
        if not stmt:
            raise BytecodeValidationError(f"{where}[{i}]: empty statement")
        opcode = int(stmt[0])
        raw_op = opcode & OP_MASK
        has_neg = bool(opcode & NEG)
        has_or = bool(opcode & THIS_OR_NEXT)
        args = stmt[1:]

        if raw_op in OP_ARITY:
            lo, hi = OP_ARITY[raw_op]
            if not (lo <= len(args) <= hi):
                raise BytecodeValidationError(
                    f"{where}[{i}]: opcode {raw_op} expects {lo}..{hi} args, got {len(args)}"
                )

        if raw_op in (TRY_END, ELSE_TRY):
            if pending_or:
                raise BytecodeValidationError(
                    f"{where}[{i}]: dangling this_or_next immediately before {raw_op}"
                )
            if raw_op == ELSE_TRY:
                if depth <= 0:
                    raise BytecodeValidationError(f"{where}[{i}]: else_try at depth {depth}")
            else:
                depth -= 1
                if depth < 0:
                    raise BytecodeValidationError(f"{where}[{i}]: unmatched try_end (depth < 0)")
            continue

        if raw_op in BLOCK_OPEN_OPS:
            if pending_or:
                raise BytecodeValidationError(
                    f"{where}[{i}]: dangling this_or_next immediately before block open {raw_op}"
                )
            depth += 1
            continue

        if depth == 0 and not is_cf and not allow_top_level_cond:
            is_failable = (raw_op in FAILABLE_OPS) or has_neg or has_or
            if raw_op == EQ and not has_neg and not has_or and len(args) == 2 and args[0] == args[1]:
                is_failable = False
            if raw_op == CALL_SCRIPT and not has_neg and not has_or and args and syms is not None:
                tg, idx = decode_tag(args[0])
                if tg == TAG_SCRIPT and 0 <= idx < len(syms.script_names):
                    if syms.script_names[idx].startswith("cf_"):
                        is_failable = True
            if is_failable:
                raise BytecodeValidationError(
                    f"{where}[{i}]: bare failable op {opcode} (raw={raw_op}) at depth 0 in non-cf block"
                )

        if raw_op in (STR_CLEAR, STR_STORE_STRING, STR_STORE_TROOP_NAME, STR_STORE_ITEM_NAME, STR_STORE_PARTY_NAME):
            if not args:
                raise BytecodeValidationError(f"{where}[{i}]: opcode {raw_op} missing string register arg")
            tg, idx = decode_tag(args[0])
            if not (tg == TAG_SREG and 0 <= idx < 128):
                raise BytecodeValidationError(
                    f"{where}[{i}]: opcode {raw_op} arg0 must be plain sreg 0..127 (tag=0), got tag={tg} idx={idx}"
                )

        if raw_op in (SET_RESULT_STRING, SET_INVENTORY_STATUS_BAR_TEXT, SET_INVENTORY_LEFT_TITLE, WSE_INV_SET_STATUS_BAR_TOOLTIP):
            if not args:
                raise BytecodeValidationError(f"{where}[{i}]: opcode {raw_op} missing text arg")
            str_positions: Tuple[int, ...] = (0,)
            if raw_op == SET_INVENTORY_STATUS_BAR_TEXT:
                pos_list = [0]
                if len(args) >= 3:
                    pos_list.append(2)
                if len(args) >= 5:
                    pos_list.append(4)
                str_positions = tuple(pos_list)
            elif raw_op == WSE_INV_SET_STATUS_BAR_TOOLTIP:
                str_positions = tuple(range(len(args)))
            for pos_idx in str_positions:
                tg, idx = decode_tag(args[pos_idx])
                if not ((tg == TAG_SREG and 0 <= idx < 128) or tg in (TAG_STRING, TAG_QSTR)):
                    raise BytecodeValidationError(
                        f"{where}[{i}]: opcode {raw_op} arg{pos_idx} must be sreg 0..127 or str/qstr, got tag={tg} idx={idx}"
                    )

        if raw_op == OP_WSE_INV_LUA_CALL:
            tg, idx = decode_tag(args[0])
            if not ((tg == TAG_SREG and 0 <= idx < 128) or tg in (TAG_STRING, TAG_QSTR)):
                raise BytecodeValidationError(
                    f"{where}[{i}]: opcode 4013 arg0 must be sreg 0..127 or str/qstr, got tag={tg} idx={idx}"
                )

        if raw_op == WSE_INV_GET_CONFIG:
            if len(args) < 2:
                raise BytecodeValidationError(f"{where}[{i}]: opcode {raw_op} missing key arg")
            tg, idx = decode_tag(args[1])
            if not ((tg == TAG_SREG and 0 <= idx < 128) or tg in (TAG_STRING, TAG_QSTR)):
                raise BytecodeValidationError(
                    f"{where}[{i}]: opcode {raw_op} arg1 must be sreg 0..127 or str/qstr, got tag={tg} idx={idx}"
                )

        if raw_op in LHS_OPS and args:
            tg, _ = decode_tag(args[0])
            if tg not in (TAG_REG, TAG_LOCAL, TAG_GLOBAL):
                raise BytecodeValidationError(
                    f"{where}[{i}]: LHS opcode {raw_op} target operand {args[0]} has non-mutable tag {tg}"
                )

        if syms is not None:
            for a in args:
                tg, idx = decode_tag(a)
                if tg == TAG_SCRIPT and idx >= len(syms.script_names):
                    raise BytecodeValidationError(f"{where}[{i}]: script index {idx} out of bounds ({len(syms.script_names)})")
                elif tg == TAG_STRING and idx >= len(syms.string_names):
                    raise BytecodeValidationError(f"{where}[{i}]: string index {idx} out of bounds ({len(syms.string_names)})")
                elif tg == TAG_QSTR and idx >= len(syms.quick_string_names):
                    raise BytecodeValidationError(f"{where}[{i}]: quick_string index {idx} out of bounds ({len(syms.quick_string_names)})")
                elif tg == TAG_TROOP and idx >= len(syms.troop_names):
                    raise BytecodeValidationError(f"{where}[{i}]: troop index {idx} out of bounds ({len(syms.troop_names)})")
                elif tg == TAG_ITEM and idx >= len(syms.item_names):
                    raise BytecodeValidationError(f"{where}[{i}]: item index {idx} out of bounds ({len(syms.item_names)})")
                elif tg == TAG_GLOBAL and idx >= len(syms.variable_names):
                    raise BytecodeValidationError(f"{where}[{i}]: global index {idx} out of bounds ({len(syms.variable_names)})")

        pending_or = has_or

    if pending_or:
        raise BytecodeValidationError(f"{where}: dangling this_or_next at end of block")
    if depth != 0:
        raise BytecodeValidationError(f"{where}: unbalanced try block (final depth={depth})")

    _check_roundtrip(ops, where)


# ---------------------------------------------------------------------------
# Bytecode emitters
# ---------------------------------------------------------------------------

def emit_sentinel() -> Op:
    """Emit a tautology sentinel `(eq, SENTINEL, SENTINEL)`."""
    return (EQ, SENTINEL, SENTINEL)


def emit_lua_call(handler_op: int, *args: int) -> Op:
    """Emit `(wse_inv_lua_call, handler_op, *args)` (opcode 4013, can_fail)."""
    if len(args) > 15:
        raise ValueError(f"opcode 4013 accepts at most 15 extra args, got {len(args)}")
    return (OP_WSE_INV_LUA_CALL, handler_op, *args)


def emit_lua_call_neg(handler_op: int, *args: int) -> Op:
    """Emit `(neg|wse_inv_lua_call, handler_op, *args)` for negated conditions."""
    if len(args) > 15:
        raise ValueError(f"opcode 4013 accepts at most 15 extra args, got {len(args)}")
    return (NEG | OP_WSE_INV_LUA_CALL, handler_op, *args)


def emit_get_config(dst: int, key_op: int, default_val: int = 0) -> Op:
    """Emit `(wse_inv_get_config, dst, key_op, default_val)` (opcode 4009)."""
    return (WSE_INV_GET_CONFIG, dst, key_op, default_val)


def emit_is_locked(dst: int, item_op: int, imod_op: int) -> Op:
    """Emit `(wse_inv_is_item_locked, dst, item_op, imod_op)` (opcode 4010)."""
    return (WSE_INV_IS_ITEM_LOCKED, dst, item_op, imod_op)


def emit_set_left_ordered_slots(enabled: int = 1, target_troop: Optional[int] = None) -> Op:
    """Emit `(wse_inv_set_left_ordered_slots, enabled, [target_troop])` (opcode 4011)."""
    if target_troop is not None:
        return (WSE_INV_SET_LEFT_ORDERED_SLOTS, enabled, target_troop)
    return (WSE_INV_SET_LEFT_ORDERED_SLOTS, enabled)


def emit_set_status_bar_text(
    left_op: int,
    left_color: int = 0,
    right_op: Optional[int] = None,
    right_color: int = 0,
    center_op: Optional[int] = None,
    center_color: int = 0,
) -> Op:
    """Emit `(set_inventory_status_bar_text, left, [left_col], [right], [right_col], [center], [center_col])` (opcode 4007)."""
    if center_op is not None:
        if right_op is None:
            raise ValueError("4007 requires right_op when center_op is provided")
        return (
            SET_INVENTORY_STATUS_BAR_TEXT,
            left_op,
            left_color,
            right_op,
            right_color,
            center_op,
            center_color,
        )
    if right_op is not None:
        return (SET_INVENTORY_STATUS_BAR_TEXT, left_op, left_color, right_op, right_color)
    return (SET_INVENTORY_STATUS_BAR_TEXT, left_op, left_color)


def emit_set_status_bar_tooltip(*sec_ops: int) -> Op:
    """Emit `(wse_inv_set_status_bar_tooltip, section1, [section2], [section3], [section4])` (opcode 4012)."""
    if not (1 <= len(sec_ops) <= 4):
        raise ValueError(f"4012 expects 1..4 sections, got {len(sec_ops)}")
    return (WSE_INV_SET_STATUS_BAR_TOOLTIP, *sec_ops)
