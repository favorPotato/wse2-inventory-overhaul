"""`presentations.txt` patching for pop_tacheng."""

from __future__ import annotations

from typing import Dict, List

from patcher_core import (
    ASSIGN,
    CALL_SCRIPT,
    ELSE_TRY,
    EQ,
    FingerprintError,
    OP_MASK,
    Op,
    PatchContext,
    PresentationEntry,
    STORE_ITEM_VALUE,
    TROOP_GET_INVENTORY_SLOT,
    TROOP_GET_INVENTORY_SLOT_MODIFIER,
    TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT,
    TROOP_MOVE_SLOT_ITEM,
    TROOP_REMOVE_ITEMS,
    TROOP_SET_INVENTORY_SLOT,
    TROOP_SET_SLOT,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_AGENTS,
    TRY_FOR_PARTIES,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    VAL_ADD,
    VAL_MIN,
    WSE_INV_GET_CONFIG,
    emit_lua_call,
    find_closing_try,
    find_unique_op_index,
    g,
    l,
    prsnt,
    reg,
    sc,
    trp,
)

from .symbols import has_qstr_call, q_text


def patch_presentations(ctx: PatchContext, q: Dict[str, int]) -> None:
    trp_player = trp(ctx.syms.troops["trp_player"])
    q_dyn = q_text(ctx, "qstr_wse_key_use_dyn", "use_dynamic_inventory")

    # 1. prsnt_retirement -> 4013("retirement_slot_value", trp_player, slot)
    def _p_retire(pe: PresentationEntry) -> PresentationEntry:
        iv, ops = pe.triggers[0]
        if has_qstr_call(ops, q["retirement_slot_value"]):
            return pe
        vi = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == STORE_ITEM_VALUE and s[2] == l(29),
            "prsnt_retirement:store_item_value",
        )
        pe.triggers[0] = (
            iv,
            ops[:vi]
            + [
                (TRY_BEGIN,),
                emit_lua_call(q["retirement_slot_value"], trp_player, l(28)),
                (ASSIGN, l(30), reg(0)),
                (ELSE_TRY,),
                ops[vi],
                (TRY_END,),
            ]
            + ops[vi + 1:],
        )
        return pe
    ctx.patch_presentation("prsnt_retirement", _p_retire)

    # 2. prsnt_budget_report -> 4013("budget_count_inputs") / independent r1 & r2 4013("budget_remove_inputs")
    def _p_budget(pe: PresentationEntry) -> PresentationEntry:
        iv, ops = pe.triggers[0]
        if has_qstr_call(ops, q["budget_remove_inputs"]):
            return pe
        a1 = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == VAL_ADD and s[1] == l(35) and s[2] == 1, "budget:a1")
        a2 = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == VAL_ADD and s[1] == l(36) and s[2] == 1, "budget:a2")
        r1 = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_REMOVE_ITEMS and s[1] == l(22) and s[2] == l(39) and s[3] == l(35),
            "budget:r1",
        )
        r2 = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_REMOVE_ITEMS and s[1] == l(22) and s[2] == l(40) and s[3] == l(36),
            "budget:r2",
        )
        if not (a1 < a2 < r1 < r2):
            raise FingerprintError("prsnt_budget_report: unexpected instruction order")

        pe.triggers[0] = (
            iv,
            ops[:a1]
            + [
                (TRY_BEGIN,),
                emit_lua_call(q["budget_count_inputs"], l(22), l(39), l(33), l(40), l(34)),
                (ASSIGN, l(35), reg(1)),
                (ELSE_TRY,),
                ops[a1],
                (TRY_END,),
            ]
            + ops[a1 + 1:a2]
            + [
                (TRY_BEGIN,),
                emit_lua_call(q["budget_count_inputs"], l(22), l(39), l(33), l(40), l(34)),
                (ASSIGN, l(36), reg(2)),
                (ELSE_TRY,),
                ops[a2],
                (TRY_END,),
            ]
            + ops[a2 + 1:r1]
            + [
                (TRY_BEGIN,),
                emit_lua_call(q["budget_remove_inputs"], l(22), l(39), l(35), 0, 0),
                (ELSE_TRY,),
                ops[r1],
                (TRY_END,),
            ]
            + ops[r1 + 1:r2]
            + [
                (TRY_BEGIN,),
                emit_lua_call(q["budget_remove_inputs"], l(22), 0, 0, l(40), l(36)),
                (ELSE_TRY,),
                ops[r2],
                (TRY_END,),
            ]
            + ops[r2 + 1:],
        )
        return pe
    ctx.patch_presentation("prsnt_budget_report", _p_budget)

    # 3. prsnt_exchange_special_troop_equippment (p85 44-slot paging + restart + 4003 swaps)
    trp_list_5 = trp(ctx.syms.troops["trp_auto_temp_list_5"])
    trp_list_1 = trp(ctx.syms.troops["trp_auto_temp_list_1"])
    trp_list_4 = trp(ctx.syms.troops["trp_auto_temp_list_4"])
    g_obj_12 = g(ctx.syms.variables["g_pm_presentation_obj_12"])
    g_obj_11 = g(ctx.syms.variables["g_pm_presentation_obj_11"])
    sc_panel_req = sc(ctx.syms.scripts["battle_panel_request"])
    p85_tag = prsnt(ctx.syms.presentations["prsnt_exchange_special_troop_equippment"])

    def _p_ckey(pe: PresentationEntry) -> PresentationEntry:
        iv0, ops0 = pe.triggers[0]
        iv1, ops = pe.triggers[1]
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
            return pe

        loop0_i = find_unique_op_index(
            ops0,
            lambda _i, s: (s[0] & OP_MASK) == TRY_FOR_RANGE and s[1] == l(42) and s[2] == 10 and s[3] == l(28),
            "p85.trg0:page_loop",
        )
        end_var, clr_var = l(60), l(61)
        clear_slots: List[Op] = [
            (TRY_FOR_RANGE, clr_var, 10, l(28)),
            (TROOP_SET_SLOT, trp_list_5, clr_var, -1),
            (TROOP_SET_SLOT, trp_list_1, clr_var, -1),
            (TROOP_SET_SLOT, trp_list_4, clr_var, -1),
            (TRY_END,),
        ]
        pe.triggers[0] = (
            iv0,
            ops0[:loop0_i]
            + clear_slots
            + [(ASSIGN, end_var, l(38)), (VAL_MIN, end_var, l(28)), (TRY_FOR_RANGE, l(42), l(37), end_var)]
            + ops0[loop0_i + 1:],
        )

        dd_i = find_unique_op_index(ops, lambda _i, s: s == (EQ, g_obj_12, l(0)), "p85.trg1:dropdown")
        dd_end = dd_i + 2
        rel_depth = 0
        while dd_end < len(ops):
            rop = ops[dd_end][0] & OP_MASK
            if rop in (TRY_BEGIN, TRY_FOR_RANGE, TRY_FOR_RANGE_BACKWARDS, TRY_FOR_PARTIES, TRY_FOR_AGENTS):
                rel_depth += 1
            elif rop == TRY_END:
                if rel_depth == 0:
                    break
                rel_depth -= 1
            elif rop == ELSE_TRY and rel_depth == 0:
                break
            dd_end += 1
        ops = ops[:dd_i + 2] + [(CALL_SCRIPT, sc_panel_req, p85_tag)] + ops[dd_end:]

        g_drag = g_obj_11
        dyn = l(60)
        out: List[Op] = []
        i = 0
        replaced = 0
        while i < len(ops):
            if (
                i + 8 < len(ops)
                and (ops[i][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT
                and (ops[i + 1][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT_MODIFIER
                and (ops[i + 2][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                and (ops[i + 3][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT
                and (ops[i + 4][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT_MODIFIER
                and (ops[i + 5][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                and (ops[i + 6][0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT
                and (ops[i + 8][0] & OP_MASK) == TRY_BEGIN
            ):
                t1_end = find_closing_try(ops, i + 8)
                t2_start = t1_end + 3
                if t2_start >= len(ops) or (ops[t2_start][0] & OP_MASK) != TRY_BEGIN:
                    raise FingerprintError(f"p85.trg1[{i}]: expected TRY_BEGIN for second swap half at {t2_start}")
                t2_end = find_closing_try(ops, t2_start)
                out.extend([
                    (WSE_INV_GET_CONFIG, dyn, q_dyn, 0),
                    (TRY_BEGIN,),
                    (EQ, dyn, 1),
                    (TROOP_MOVE_SLOT_ITEM, ops[i][2], ops[i][3], ops[i + 3][2], ops[i + 3][3], 0),
                    (ELSE_TRY,),
                    *ops[i:t2_end + 1],
                    (TRY_END,),
                ])
                replaced += 1
                i = t2_end + 1
                continue
            if (
                i + 5 < len(ops)
                and (ops[i][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT
                and (ops[i + 1][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT_MODIFIER
                and (ops[i + 2][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                and (ops[i + 3][0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT
                and (ops[i + 5][0] & OP_MASK) == TRY_BEGIN
                and ops[i][2] == l(3)
                and ops[i][3] == l(19)
                and ops[i + 3][1] == trp_player
                and ops[i + 3][2] == g_drag
            ):
                t1_end = find_closing_try(ops, i + 5)
                t2_start = t1_end + 3
                if t2_start >= len(ops) or (ops[t2_start][0] & OP_MASK) != TRY_BEGIN:
                    raise FingerprintError(f"p85.trg1[{i}]: expected TRY_BEGIN for player-to-companion swap at {t2_start}")
                t2_end = find_closing_try(ops, t2_start)
                out.extend([
                    (WSE_INV_GET_CONFIG, dyn, q_dyn, 0),
                    (TRY_BEGIN,),
                    (EQ, dyn, 1),
                    (TROOP_MOVE_SLOT_ITEM, trp_player, g_drag, l(3), l(19), 0),
                    (ELSE_TRY,),
                    *ops[i:t2_end + 1],
                    (TRY_END,),
                ])
                replaced += 1
                i = t2_end + 1
                continue
            if (
                i + 5 < len(ops)
                and (ops[i][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT
                and (ops[i + 1][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT_MODIFIER
                and (ops[i + 2][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                and (ops[i + 3][0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT
                and (ops[i + 5][0] & OP_MASK) == TRY_BEGIN
                and ops[i][2] == l(3)
                and ops[i][3] == g_drag
                and ops[i + 3][1] == trp_player
                and ops[i + 3][2] == l(19)
            ):
                t1_end = find_closing_try(ops, i + 5)
                end_mv = t1_end + 1
                if end_mv >= len(ops) or ops[end_mv] != (TROOP_SET_INVENTORY_SLOT, l(3), g_drag, -1):
                    raise FingerprintError(f"p85.trg1[{i}]: expected source slot clear at {end_mv}")
                out.extend([
                    (WSE_INV_GET_CONFIG, dyn, q_dyn, 0),
                    (TRY_BEGIN,),
                    (EQ, dyn, 1),
                    (TROOP_MOVE_SLOT_ITEM, l(3), g_drag, trp_player, l(19), 0),
                    (ELSE_TRY,),
                    *ops[i:end_mv + 1],
                    (TRY_END,),
                ])
                replaced += 1
                i = end_mv + 1
                continue
            out.append(ops[i])
            i += 1
        if replaced != 6:
            raise FingerprintError(f"p85.trg1: expected 6 swap/move blocks, replaced {replaced}")
        pe.triggers[1] = (iv1, out)
        return pe
    ctx.patch_presentation("prsnt_exchange_special_troop_equippment", _p_ckey)
