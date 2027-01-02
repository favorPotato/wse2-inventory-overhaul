"""`triggers.txt` and `simple_triggers.txt` patching for pop_tacheng."""

from __future__ import annotations

from typing import Dict, List, Tuple

from patcher_core import (
    ASSIGN,
    ELSE_TRY,
    EQ,
    FingerprintError,
    GT,
    OP_MASK,
    Op,
    PatchContext,
    STORE_TROOP_GOLD,
    TROOP_ADD_ITEM,
    TROOP_ADD_MERCHANDISE,
    TROOP_CLEAR_INVENTORY,
    TROOP_GET_INVENTORY_CAPACITY,
    TROOP_SORT_INVENTORY,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_RANGE,
    emit_lua_call,
    emit_lua_call_neg,
    find_closing_try,
    find_unique_op_index,
    itm,
    p,
    reg,
    trp,
)

from .locators import locate_simple_triggers, locate_triggers
from .symbols import has_qstr_call


def patch_triggers(ctx: PatchContext, q: Dict[str, int]) -> None:
    trgs = locate_triggers(ctx)
    p_towns_begin = p(ctx.syms.parties["p_town_1"])
    p_towns_end = p(ctx.syms.parties["p_castle_1"])
    trp_salt = trp(ctx.syms.troops["trp_salt_mine_merchant"])
    trp_qm = trp(ctx.syms.troops["trp_order_quartermaster"])
    trp_noldor = trp(ctx.syms.troops["trp_noldor_merchant"])
    trp_quigfen = trp(ctx.syms.troops["trp_quigfen"])
    itm_book_noldor = itm(ctx.syms.items["itm_book_noldor_1"])

    # 1. Goods / salt mine / quartermaster trigger
    g_idx = trgs["goods"][0]

    def _patch_goods_trg(timing: str, cond: List[Op], cons: List[Op]) -> Tuple[str, List[Op], List[Op]]:
        if has_qstr_call(cons, q["econ_refresh_goods"]):
            return timing, cond, cons
        salt_add = find_unique_op_index(
            cons,
            lambda _i, o: (o[0] & OP_MASK) == TROOP_ADD_MERCHANDISE and o[1] == trp_salt,
            "trg_goods:salt_add",
        )
        qm_sorts = [i for i, o in enumerate(cons) if o == (TROOP_SORT_INVENTORY, trp_qm)]
        if not qm_sorts:
            raise FingerprintError("trg_goods: quartermaster sort not found")
        qm_sort_end = qm_sorts[-1]
        town_add = find_unique_op_index(
            cons,
            lambda i, o: i > qm_sort_end and (o[0] & OP_MASK) == TROOP_ADD_MERCHANDISE,
            "trg_goods:town_add",
        )
        if not (salt_add < qm_sort_end < town_add):
            raise FingerprintError(
                f"trg_goods: expected salt_add ({salt_add}) < qm_sort_end ({qm_sort_end}) < town_add ({town_add})"
            )
        town_loop_var = None
        for j in range(town_add - 1, -1, -1):
            if (cons[j][0] & OP_MASK) == TRY_FOR_RANGE and cons[j][2] == p_towns_begin:
                town_loop_var = cons[j][1]
                break
        if town_loop_var is None:
            raise FingerprintError("trg_goods: enclosing town try_for_range loop not found")
        new_cons = list(cons)
        new_cons[town_add:town_add + 3] = [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_goods"], town_loop_var),
            (ELSE_TRY,),
            *new_cons[town_add:town_add + 3],
            (TRY_END,),
        ]
        new_cons[qm_sort_end:qm_sort_end + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_special"], trp_qm, 24, -1, 0),
            (ELSE_TRY,),
            new_cons[qm_sort_end],
            (TRY_END,),
        ]
        new_cons[salt_add:salt_add + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_special"], trp_salt, 36, -1, 1),
            (ELSE_TRY,),
            new_cons[salt_add],
            (TRY_END,),
        ]
        return timing, cond, new_cons

    ctx.patch_trigger(g_idx, _patch_goods_trg)

    # 2-4. Armor, weapon, horse weekly triggers
    for key, hkey in (
        ("armor", "econ_refresh_armor_all"),
        ("weapon", "econ_refresh_weapon_all"),
        ("horse", "econ_refresh_horse_all"),
    ):
        t_idx = trgs[key][0]

        def _make_weekly(hk: str):
            def _patch_weekly(timing: str, cond: List[Op], cons: List[Op]) -> Tuple[str, List[Op], List[Op]]:
                if has_qstr_call(cons, q[hk]):
                    return timing, cond, cons
                loop_idx = next((i for i, o in enumerate(cons) if (o[0] & OP_MASK) == TRY_FOR_RANGE), None)
                if loop_idx is None:
                    raise FingerprintError(f"trg_{hk}: missing try_for_range")
                prefix = cons[:loop_idx]
                vanilla_loop = cons[loop_idx:]
                return timing, cond, prefix + [
                    (TRY_BEGIN,),
                    emit_lua_call(q[hk], p_towns_begin, p_towns_end),
                    (ELSE_TRY,),
                    *vanilla_loop,
                    (TRY_END,),
                ]
            return _patch_weekly

        ctx.patch_trigger(t_idx, _make_weekly(hkey))

    # 5. Daily merchant maintenance (noldor merchant & quigfen tail wipe)
    d_idx = trgs["daily"][0]

    def _patch_daily_trg(timing: str, cond: List[Op], cons: List[Op]) -> Tuple[str, List[Op], List[Op]]:
        if has_qstr_call(cons, q["econ_refresh_special"]):
            return timing, cond, cons

        def _find_tail_wipe(t_op: int) -> Tuple[int, int]:
            start = find_unique_op_index(
                cons,
                lambda i, o: (
                    o == (TROOP_SORT_INVENTORY, t_op)
                    and i + 1 < len(cons)
                    and (cons[i + 1][0] & OP_MASK) == TROOP_GET_INVENTORY_CAPACITY
                    and cons[i + 1][2] == t_op
                ),
                f"trg_daily:tail_wipe_start_{t_op}",
            )
            end = find_unique_op_index(
                cons,
                lambda i, o: i > start and (o[0] & OP_MASK) == STORE_TROOP_GOLD and o[2] == t_op,
                f"trg_daily:tail_wipe_end_{t_op}",
            )
            return start, end

        n_lo, n_hi = _find_tail_wipe(trp_noldor)
        q_lo, q_hi = _find_tail_wipe(trp_quigfen)
        if not (n_hi <= q_lo):
            raise FingerprintError(f"trg_daily: expected noldor slice ({n_lo}:{n_hi}) <= quigfen slice ({q_lo}:{q_hi})")
        new_cons = list(cons)
        new_cons[q_lo:q_hi] = [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_special"], trp_quigfen, 15, itm_book_noldor, 0),
            (ELSE_TRY,),
            *new_cons[q_lo:q_hi],
            (TRY_END,),
        ]
        new_cons[n_lo:n_hi] = [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_special"], trp_noldor, 30, -1, 0),
            (ELSE_TRY,),
            *new_cons[n_lo:n_hi],
            (TRY_END,),
        ]
        return timing, cond, new_cons

    ctx.patch_trigger(d_idx, _patch_daily_trg)


def patch_simple_triggers(ctx: PatchContext, q: Dict[str, int]) -> None:
    st_map = locate_simple_triggers(ctx)
    trp_player = trp(ctx.syms.troops["trp_player"])
    trp_temp = trp(ctx.syms.troops["trp_temp_troop"])
    itm_bread = itm(ctx.syms.items["itm_bread"])

    # 1. Party food consumption
    food_idx = st_map["food_consume"][0]

    def _patch_food_st(iv: str, ops: List[Op]) -> Tuple[str, List[Op]]:
        if has_qstr_call(ops, q["consume_food_round_robin"]):
            return iv, ops
        loop_start = find_unique_op_index(
            ops,
            lambda i, s: (
                i >= 2
                and (ops[i - 2][0] & OP_MASK) == ASSIGN
                and (ops[i - 1][0] & OP_MASK) == ASSIGN
                and ops[i - 1][2] == 0
                and (s[0] & OP_MASK) == TRY_FOR_RANGE
                and s[3] == ops[i - 2][1]
            ),
            "st_food:consume_loop",
        )
        loop_end = find_closing_try(ops, loop_start)
        orig_loop = ops[loop_start:loop_end + 1]
        needed_var = ops[loop_start - 2][1]
        done_flag = ops[loop_start - 1][1]
        else_idx = next((k for k, st in enumerate(orig_loop) if (st[0] & OP_MASK) == ELSE_TRY), None)
        if else_idx is None:
            raise FingerprintError("st_food: starvation else_try not found")
        if (
            else_idx + 2 >= len(orig_loop) - 2
            or orig_loop[else_idx + 1] != (EQ, done_flag, 0)
            or (orig_loop[-2][0] & OP_MASK) != TRY_END
            or (orig_loop[-1][0] & OP_MASK) != TRY_END
        ):
            raise FingerprintError("st_food: unexpected starvation slice boundaries")
        starvation_ops = [
            st for st in orig_loop[else_idx + 2:-2]
            if not ((st[0] & OP_MASK) == ASSIGN and st[1] == done_flag and st[2] == 1)
        ]
        branched: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["should_skip_meat_spoil"]),
            emit_lua_call(q["consume_food_round_robin"], needed_var),
            (TRY_BEGIN,),
            (GT, reg(0), 0),
            *starvation_ops,
            (TRY_END,),
            (ELSE_TRY,),
            *orig_loop,
            (TRY_END,),
        ]
        return iv, [(TRY_BEGIN,)] + ops[:loop_start] + branched + ops[loop_end + 1:] + [(TRY_END,)]

    ctx.patch_simple_trigger(food_idx, _patch_food_st)

    # 2. Fresh meat spoilage guard
    meat_idx = st_map["meat_spoil"][0]

    def _patch_meat_st(iv: str, ops: List[Op]) -> Tuple[str, List[Op]]:
        if has_qstr_call(ops, q["should_skip_meat_spoil"]):
            return iv, ops
        return iv, [
            (TRY_BEGIN,),
            emit_lua_call_neg(q["should_skip_meat_spoil"]),
            *ops,
            (TRY_END,),
        ]

    ctx.patch_simple_trigger(meat_idx, _patch_meat_st)

    # 3. Freelancer bread replenishment
    bread_idx = st_map["freelancer_bread"][0]

    def _patch_bread_st(iv: str, ops: List[Op]) -> Tuple[str, List[Op]]:
        if has_qstr_call(ops, q["freelancer_needs_bread"]):
            return iv, ops
        add_idx = find_unique_op_index(
            ops,
            lambda _i, o: (o[0] & OP_MASK) == TROOP_ADD_ITEM and o[1] == trp_player and o[2] == itm_bread,
            "st_bread:add_bread",
        )
        if len(ops) < 4 or add_idx < 3:
            raise FingerprintError(f"st_bread: unexpected trigger shape (len={len(ops)}, add_idx={add_idx})")
        return iv, [
            (TRY_BEGIN,),
            ops[0],
            ops[1],
            ops[2],
            (ASSIGN, reg(0), -1),
            (TRY_BEGIN,),
            emit_lua_call(q["freelancer_needs_bread"], trp_player),
            (TROOP_ADD_ITEM, trp_player, itm_bread),
            (ELSE_TRY,),
            (EQ, reg(0), -1),
            *ops[3:],
            (TRY_END,),
            (TRY_END,),
        ]

    ctx.patch_simple_trigger(bread_idx, _patch_bread_st)

    # 4. U-key lossless inventory copy
    ukey_idx = st_map["u_key_copy"][0]

    def _patch_ukey_st(iv: str, ops: List[Op]) -> Tuple[str, List[Op]]:
        if has_qstr_call(ops, q["u_key_copy"]):
            return iv, ops
        loop1_start = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_CLEAR_INVENTORY and s[1] == trp_temp,
            "st_ukey:clear_temp",
        )
        loop1_end = find_closing_try(ops, loop1_start + 2)
        else_idx = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == ELSE_TRY, "st_ukey:else_try")
        loop2_start = find_unique_op_index(
            ops,
            lambda i, s: (
                i > else_idx
                and (s[0] & OP_MASK) == TROOP_GET_INVENTORY_CAPACITY
                and s[2] == trp_player
            ),
            "st_ukey:loop2_cap",
        )
        loop2_end = find_closing_try(ops, loop2_start + 1)
        if not (loop1_end < else_idx < loop2_start < loop2_end):
            raise FingerprintError("st_ukey: unexpected block order")
        wrapped2: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["u_key_copy"], trp_temp, trp_player),
            (ELSE_TRY,),
            *ops[loop2_start:loop2_end + 1],
            (TRY_END,),
        ]
        wrapped1: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["u_key_copy"], trp_player, trp_temp),
            (ELSE_TRY,),
            *ops[loop1_start:loop1_end + 1],
            (TRY_END,),
        ]
        return iv, ops[:loop1_start] + wrapped1 + ops[loop1_end + 1:loop2_start] + wrapped2 + ops[loop2_end + 1:]

    ctx.patch_simple_trigger(ukey_idx, _patch_ukey_st)
