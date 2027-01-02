"""Handler registration and `scripts.txt` patching for pop_tacheng."""

from __future__ import annotations

from typing import Dict, List

from patcher_core import (
    ASSIGN,
    DISPLAY_MESSAGE,
    ELSE_TRY,
    EQ,
    FingerprintError,
    GT,
    IS_BETWEEN,
    ITEM_GET_SLOT,
    ITEM_HAS_PROPERTY,
    ITP_CONSUMABLE,
    OP_MASK,
    Op,
    PatchContext,
    PatchError,
    SET_RESULT_STRING,
    SET_TRIGGER_RESULT,
    STORE_SCRIPT_PARAM,
    STORE_TROOP_GOLD,
    THIS_OR_NEXT,
    TROOP_ADD_ITEM,
    TROOP_ADD_MERCHANDISE,
    TROOP_CLEAR_INVENTORY,
    TROOP_COPY_INVENTORY,
    TROOP_GET_INVENTORY_CAPACITY,
    TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT,
    TROOP_INVENTORY_SLOT_GET_ITEM_MAX_AMOUNT,
    TROOP_INVENTORY_SLOT_GET_QUANTITY,
    TROOP_MOVE_SLOT_ITEM,
    TROOP_SET_INVENTORY_SLOT,
    TROOP_SET_INVENTORY_SLOT_MODIFIER,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    VAL_ADD,
    VAL_DIV,
    VAL_SUB,
    WSE_INV_GET_CONFIG,
    emit_is_locked,
    emit_lua_call,
    extract_unique_local,
    find_closing_try,
    find_unique_op_index,
    g,
    itm,
    l,
    reg,
    sreg,
    trp,
)

from .symbols import has_qstr_call, q_handler, q_text


def ensure_handlers(ctx: PatchContext) -> Dict[str, int]:
    names = (
        "party_speed_multiplier",
        "horse_extra_text",
        "should_skip_consumable_extra_tip",
        "econ_refresh_goods",
        "econ_refresh_armor_all",
        "econ_refresh_weapon_all",
        "econ_refresh_horse_all",
        "econ_refresh_village",
        "econ_refresh_special",
        "econ_buy_price",
        "econ_sell_price",
        "consume_food_round_robin",
        "food_days_message",
        "should_skip_meat_spoil",
        "rate_feast",
        "freelancer_needs_bread",
        "u_key_copy",
        "village_take_food_halve",
        "can_open_fief_chest",
        "open_fief_chest",
        "can_open_household_chest",
        "open_household_chest",
        "bazaar_can_open",
        "bazaar_open",
        "barter_slot_value",
        "auction_slot_value",
        "queue_arm_pending",
        "queue_open_pending",
        "queue_open_ready",
        "quest_has_enough",
        "quest_remove_items",
        "pop_grain_accept_text",
        "pop_grain_turnin_text",
        "pop_grain_log_text",
        "pop_camp_supplies_log_text",
        "retirement_slot_value",
        "budget_count_inputs",
        "budget_remove_inputs",
    )
    return {nm: q_handler(ctx, nm) for nm in names}


def patch_scripts(ctx: PatchContext, q: Dict[str, int]) -> None:
    trp_player = trp(ctx.syms.troops["trp_player"])
    trp_temp = trp(ctx.syms.troops["trp_temp_troop"])
    trp_baggage_c = trp(ctx.syms.troops["trp_baggage_c"])
    trp_loot_save = trp(ctx.syms.troops["trp_loot_save"])
    itm_spice = itm(ctx.syms.items["itm_spice"])
    itm_oil = itm(ctx.syms.items["itm_oil"])
    g_enc_party = g(ctx.syms.variables["g_encountered_party"])

    q_key_dyn = q_text(ctx, "qstr_wse_key_use_dyn", "use_dynamic_inventory")
    q_key_list = q_text(ctx, "qstr_wse_key_use_list", "use_list_inventory")

    # 1. transfer_inventory_new & transfer_inventory
    for sname in ("transfer_inventory_new", "transfer_inventory"):
        def _make_transfer(label: str):
            def _patch_transfer(ops: List[Op]) -> List[Op]:
                if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
                    return ops
                add_idx = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == TROOP_ADD_ITEM, f"{label}:add")
                set_empty = find_unique_op_index(
                    ops,
                    lambda _i, s: (s[0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT and s[3] == -1,
                    f"{label}:clr",
                )
                gt_idx = find_unique_op_index(
                    ops,
                    lambda _i, s: (s[0] & OP_MASK) == GT and s[2] == -1,
                    f"{label}:gt_neg1",
                )
                cap_gt = find_unique_op_index(
                    ops,
                    lambda _i, s: (s[0] & OP_MASK) == GT and s[1] == l(2) and s[2] == 0,
                    f"{label}:cap_gt",
                )
                if not (gt_idx < cap_gt < add_idx < set_empty):
                    raise PatchError(f"{label}: unexpected instruction order")
                src_trp, dst_trp = l(0), l(1)
                slot_var, item_var, mod_var = l(4), l(5), l(6)
                dyn, locked, list_on = l(20), l(21), l(22)
                orig_move = ops[add_idx:set_empty + 1]
                return (
                    ops[:gt_idx + 1]
                    + [
                        (WSE_INV_GET_CONFIG, list_on, q_key_list, 0),
                        (TRY_BEGIN,),
                        (EQ, list_on, 1),
                        emit_is_locked(locked, item_var, mod_var),
                        (ELSE_TRY,),
                        (ASSIGN, locked, 0),
                        (TRY_END,),
                        (EQ, locked, 0),
                        (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
                    ]
                    + ops[gt_idx + 1:cap_gt]
                    + [(THIS_OR_NEXT | EQ, dyn, 1), ops[cap_gt]]
                    + ops[cap_gt + 1:add_idx]
                    + [
                        (TRY_BEGIN,),
                        (EQ, dyn, 1),
                        (TROOP_MOVE_SLOT_ITEM, src_trp, slot_var, dst_trp, -1, 0),
                        (ELSE_TRY,),
                        *orig_move,
                        (TRY_END,),
                    ]
                    + ops[set_empty + 1:]
                )
            return _patch_transfer
        ctx.patch_script(sname, _make_transfer(sname))

    # 2. sort_troop_inventory_by_item_type
    def _patch_sort_troop(ops: List[Op]) -> List[Op]:
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
            return ops
        set_idx = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT and s[1] == l(0) and s[2] == l(2),
            "sort_troop:set_slot",
        )
        blk_start = set_idx - 1
        blk_end = find_closing_try(ops, set_idx + 2)
        dyn = l(20)
        return ops[:blk_start] + [
            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
            (TRY_BEGIN,),
            (EQ, dyn, 1),
            (TROOP_MOVE_SLOT_ITEM, trp_temp, l(7), l(0), l(2), 0),
            (ELSE_TRY,),
            *ops[blk_start:blk_end + 1],
            (TRY_END,),
        ] + ops[blk_end + 1:]
    ctx.patch_script("sort_troop_inventory_by_item_type", _patch_sort_troop)

    # 3. sort_merchant_inventory_by_type
    def _patch_sort_merchant(ops: List[Op]) -> List[Op]:
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
            return ops
        set_idx = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT and s[1] == l(0) and s[2] == l(6),
            "sort_merchant:set_slot",
        )
        blk_end = find_closing_try(ops, set_idx + 3)
        dyn = l(20)
        return ops[:set_idx] + [
            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
            (TRY_BEGIN,),
            (EQ, dyn, 1),
            (TROOP_MOVE_SLOT_ITEM, trp_baggage_c, l(2), l(0), l(6), 0),
            (ELSE_TRY,),
            *ops[set_idx:blk_end + 1],
            (TRY_END,),
        ] + ops[blk_end + 1:]
    ctx.patch_script("sort_merchant_inventory_by_type", _patch_sort_merchant)

    # 4. exchange_two_items_of_slots
    def _patch_exchange(ops: List[Op]) -> List[Op]:
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
            return ops
        sw_idx = find_unique_op_index(ops, lambda _i, s: s == (EQ, l(9), -1), "exchange:eq_l9_-1")
        blk_start = sw_idx - 1
        blk_end = find_closing_try(ops, blk_start)
        dyn = l(20)
        return ops[:blk_start] + [
            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
            (TRY_BEGIN,),
            (EQ, dyn, 1),
            (TROOP_MOVE_SLOT_ITEM, l(15), l(4), l(14), l(8), 0),
            (ELSE_TRY,),
            *ops[blk_start:blk_end + 1],
            (TRY_END,),
        ] + ops[blk_end + 1:]
    ctx.patch_script("exchange_two_items_of_slots", _patch_exchange)

    # 5. party_calculate_loot & party_calculate_loot_new
    for sname, expected_add_clr in (("party_calculate_loot", 1), ("party_calculate_loot_new", 2)):
        def _make_loot_patch(label: str, exp_add_clr: int):
            def _patch_loot(ops: List[Op]) -> List[Op]:
                if any((s[0] & OP_MASK) in (TROOP_MOVE_SLOT_ITEM, TROOP_COPY_INVENTORY) for s in ops):
                    return ops
                dyn = l(70)
                out: List[Op] = []
                add_clr_hits = 0
                loot_save_hits = 0
                i = 0
                while i < len(ops):
                    if (
                        i + 1 < len(ops)
                        and (ops[i][0] & OP_MASK) == TROOP_ADD_ITEM
                        and ops[i][1] == trp_temp
                        and (ops[i + 1][0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT
                        and ops[i + 1][3] == -1
                    ):
                        src_t, src_s = ops[i + 1][1], ops[i + 1][2]
                        out.extend([
                            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
                            (TRY_BEGIN,),
                            (EQ, dyn, 1),
                            (TROOP_MOVE_SLOT_ITEM, src_t, src_s, trp_temp, -1, 0),
                            (ELSE_TRY,),
                            ops[i],
                            ops[i + 1],
                            (TRY_END,),
                        ])
                        add_clr_hits += 1
                        i += 2
                        continue
                    if (
                        i + 7 < len(ops)
                        and (ops[i][0] & OP_MASK) == TROOP_GET_INVENTORY_CAPACITY
                        and ops[i][2] == trp_loot_save
                        and (ops[i + 6][0] & OP_MASK) == TROOP_CLEAR_INVENTORY
                        and ops[i + 6][1] == trp_loot_save
                    ):
                        out.extend([
                            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
                            (TRY_BEGIN,),
                            (EQ, dyn, 1),
                            (TROOP_COPY_INVENTORY, trp_player, trp_loot_save, 1),
                            (TROOP_CLEAR_INVENTORY, trp_loot_save),
                            (ELSE_TRY,),
                            *ops[i:i + 7],
                            (TRY_END,),
                        ])
                        loot_save_hits += 1
                        i += 7
                        continue
                    out.append(ops[i])
                    i += 1
                if add_clr_hits != exp_add_clr or loot_save_hits != 1:
                    raise FingerprintError(
                        f"{label}: expected add/clear={exp_add_clr} & loot_save=1, "
                        f"got add/clear={add_clr_hits} & loot_save={loot_save_hits}"
                    )
                return out
            return _patch_loot
        ctx.patch_script(sname, _make_loot_patch(sname, expected_add_clr))

    # 6. 4 queue sync scripts
    def _expand_sync_script(
        ops: List[Op],
        slot_var: int,
        cap_var: int,
        free_var: int,
        need_var: int,
        label: str,
    ) -> List[Op]:
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in ops):
            return ops
        qty_var, q_iter, dyn, saved_reg0 = l(40), l(41), l(42), l(43)
        fc_idx = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == GE_OP and s[1] == free_var and s[2] == need_var,
            f"{label}:free_check",
        )
        ops = ops[:fc_idx] + [(WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0), (THIS_OR_NEXT | EQ, dyn, 1), ops[fc_idx]] + ops[fc_idx + 1:]

        loop_starts = [
            i for i, s in enumerate(ops)
            if (s[0] & OP_MASK) == TRY_FOR_RANGE and s[1] == slot_var and s[2] == 0 and s[3] == cap_var
        ]
        if len(loop_starts) != 2:
            raise FingerprintError(f"{label}: expected 2 loops on {slot_var}, found {len(loop_starts)}")

        for pass_no, li in reversed(list(enumerate(loop_starts))):
            end_i = find_closing_try(ops, li)
            ge_i = li + 2
            if (ops[ge_i][0] & OP_MASK) != GE_OP or ops[ge_i][2] != 0:
                raise FingerprintError(f"{label}: unexpected loop header at {li}")
            inner_body = ops[ge_i + 1:end_i]
            if pass_no == 1:
                rebuilt: List[Op] = []
                k = 0
                while k < len(inner_body):
                    if (
                        k + 1 < len(inner_body)
                        and (inner_body[k][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                        and inner_body[k][2] == trp_temp
                        and inner_body[k][3] == slot_var
                        and (inner_body[k + 1][0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_MAX_AMOUNT
                    ):
                        try_idx = k + 2
                        while try_idx < len(inner_body) and (inner_body[try_idx][0] & OP_MASK) != TROOP_SET_INVENTORY_SLOT_MODIFIER:
                            try_idx += 1
                        end_ref = find_closing_try(inner_body, try_idx + 1)
                        orig_ref = inner_body[k:end_ref + 1]
                        rebuilt.extend([
                            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
                            (TRY_BEGIN,),
                            (EQ, dyn, 1),
                            (ASSIGN, saved_reg0, reg(0)),
                            (TROOP_MOVE_SLOT_ITEM, trp_temp, slot_var, trp_player, -1, 1),
                            (ASSIGN, reg(0), saved_reg0),
                            (ELSE_TRY,),
                            *orig_ref,
                            (TRY_END,),
                        ])
                        k = end_ref + 1
                        continue
                    rebuilt.append(inner_body[k])
                    k += 1
                inner_body = rebuilt

            qty_wrap: List[Op] = [
                (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
                (TRY_BEGIN,),
                (EQ, dyn, 1),
                (TROOP_INVENTORY_SLOT_GET_QUANTITY, qty_var, trp_temp, slot_var),
                (ELSE_TRY,),
                (ASSIGN, qty_var, 1),
                (TRY_END,),
                (TRY_FOR_RANGE, q_iter, 0, qty_var),
                *inner_body,
                (TRY_END,),
            ]
            ops = ops[:ge_i + 1] + qty_wrap + ops[end_i:]
        return ops

    from patcher_core import GE as GE_OP  # keep explicit alias clear in loop checks
    for sname, sv, cv, fv, nv in (
        ("order_stronghold_upgrade_sync_pending_stage", l(5), l(4), l(16), l(3)),
        ("order_stronghold_upgrade_sync_ready_stage", l(4), l(3), l(13), l(2)),
        ("old_ruins_repair_queue_sync_pending_stage", l(4), l(3), l(8), l(2)),
        ("old_ruins_repair_queue_sync_ready_stage", l(8), l(7), l(17), l(6)),
    ):
        ctx.patch_script(
            sname,
            lambda ops, _sv=sv, _cv=cv, _fv=fv, _nv=nv, _n=sname: _expand_sync_script(ops, _sv, _cv, _fv, _nv, _n),
        )

    # 7. game_get_party_speed_multiplier
    def _patch_speed_mult(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["party_speed_multiplier"]):
            return ops
        if not ops or (ops[-1][0] & OP_MASK) != SET_TRIGGER_RESULT:
            raise FingerprintError("game_get_party_speed_multiplier: expected trailing set_trigger_result")
        party_var = ops[0][1]
        mult_var = ops[-1][1]
        return ops[:-1] + [
            (TRY_BEGIN,),
            emit_lua_call(q["party_speed_multiplier"], party_var, mult_var),
            (ASSIGN, mult_var, reg(0)),
            (TRY_END,),
            ops[-1],
        ]
    ctx.patch_script("game_get_party_speed_multiplier", _patch_speed_mult)

    # 8. game_get_item_extra_text
    def _patch_extra_text(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["horse_extra_text"]):
            return ops
        item_var = extract_unique_local(
            ops,
            lambda s: (s[0] & OP_MASK) == STORE_SCRIPT_PARAM and len(s) == 3 and s[2] == 1,
            "extra_text:item_id",
            arg_index=0,
        )
        extra_var = extract_unique_local(
            ops,
            lambda s: (s[0] & OP_MASK) == STORE_SCRIPT_PARAM and len(s) == 3 and s[2] == 2,
            "extra_text:extra_id",
            arg_index=0,
        )
        tip_start = find_unique_op_index(
            ops,
            lambda i, s: (
                (s[0] & OP_MASK) == TRY_BEGIN
                and any(
                    (w[0] & OP_MASK) == ITEM_HAS_PROPERTY and len(w) == 3 and w[2] == ITP_CONSUMABLE
                    for w in ops[i + 1:i + 8]
                )
            ),
            "extra_text:consumable_tip_block",
        )
        tip_end = find_closing_try(ops, tip_start)
        wrapped_tip: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["should_skip_consumable_extra_tip"], item_var),
            (ELSE_TRY,),
            *ops[tip_start:tip_end + 1],
            (TRY_END,),
        ]
        horse_tip_block: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["horse_extra_text"], item_var, extra_var),
            (SET_RESULT_STRING, sreg(0)),
            (SET_TRIGGER_RESULT, reg(0)),
            (TRY_END,),
        ]
        return ops[:tip_start] + wrapped_tip + ops[tip_end + 1:] + horse_tip_block
    ctx.patch_script("game_get_item_extra_text", _patch_extra_text)

    # 9. refresh_village_merchant_inventory
    def _patch_refresh_village(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["econ_refresh_village"]):
            return ops
        gold_idx = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == STORE_TROOP_GOLD, "refresh_village:gold")
        add_idx = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == TROOP_ADD_MERCHANDISE, "refresh_village:add")
        branch_start = add_idx
        if branch_start > 0 and ops[branch_start - 1] == (TRY_END,):
            depth = 0
            for j in range(branch_start - 1, -1, -1):
                raw = ops[j][0] & OP_MASK
                if raw == TRY_END:
                    depth += 1
                elif raw in (TRY_BEGIN, TRY_FOR_RANGE, TRY_FOR_RANGE_BACKWARDS):
                    depth -= 1
                    if depth == 0:
                        branch_start = j
                        break
        village_var = ops[0][1]
        return ops[:branch_start] + [
            (TRY_BEGIN,),
            emit_lua_call(q["econ_refresh_village"], village_var),
            (ELSE_TRY,),
            *ops[branch_start:gold_idx],
            (TRY_END,),
        ] + ops[gold_idx:]
    ctx.patch_script("refresh_village_merchant_inventory", _patch_refresh_village)

    # 10. game_event_buy_item & game_event_sell_item
    for sname, target_op, hkey in (
        ("game_event_buy_item", VAL_ADD, "econ_buy_price"),
        ("game_event_sell_item", VAL_SUB, "econ_sell_price"),
    ):
        def _make_price_patch(t_op: int, hk: str, sn: str):
            def _patch_price(ops: List[Op]) -> List[Op]:
                if has_qstr_call(ops, q[hk]):
                    return ops
                hit = find_unique_op_index(
                    ops,
                    lambda i, s: (
                        i + 5 < len(ops)
                        and s == (TRY_BEGIN,)
                        and (ops[i + 1][0] & OP_MASK) == EQ
                        and (ops[i + 2][0] & OP_MASK) == t_op
                        and ops[i + 3] == (ELSE_TRY,)
                        and (ops[i + 4][0] & OP_MASK) == t_op
                        and ops[i + 5] == (TRY_END,)
                    ),
                    f"{sn}:elasticity_block",
                )
                item_op = ops[0][1]
                is_alt_op = ops[hit + 1][1]
                price_op = ops[hit + 2][1]
                orig_delta = ops[hit + 2][2]
                orig_block = ops[hit:hit + 6]
                call_args = (item_op, is_alt_op, price_op, orig_delta, g_enc_party) if hk == "econ_buy_price" else (item_op, is_alt_op, price_op, orig_delta)
                return ops[:hit] + [
                    (TRY_BEGIN,),
                    emit_lua_call(q[hk], *call_args),
                    (ASSIGN, price_op, reg(0)),
                    (ELSE_TRY,),
                    *orig_block,
                    (TRY_END,),
                ] + ops[hit + 6:]
            return _patch_price
        ctx.patch_script(sname, _make_price_patch(target_op, hkey, sname))

    # 11. consume_food
    def _patch_consume_food(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["consume_food_round_robin"]):
            return ops
        if not ops or (ops[0][0] & OP_MASK) != STORE_SCRIPT_PARAM:
            raise FingerprintError("consume_food: unexpected entry signature")
        return [
            ops[0],
            (TRY_BEGIN,),
            emit_lua_call(q["should_skip_meat_spoil"]),
            emit_lua_call(q["consume_food_round_robin"], 1),
            (ELSE_TRY,),
            *ops[1:],
            (TRY_END,),
        ]
    ctx.patch_script("consume_food", _patch_consume_food)

    # 12. cf_food_consumption_display_message
    def _patch_food_msg(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["food_days_message"]):
            return ops
        if len(ops) < 5 or (ops[-1][0] & OP_MASK) != DISPLAY_MESSAGE:
            raise FingerprintError("cf_food_consumption_display_message: unexpected structure")
        needed_var = ops[0][1]
        ok_var = l(20)
        return [
            ops[0],
            (GT, needed_var, 0),
            (ASSIGN, reg(0), -1),
            (ASSIGN, ok_var, 0),
            (TRY_BEGIN,),
            emit_lua_call(q["food_days_message"], needed_var),
            (ASSIGN, reg(1), needed_var),
            (ASSIGN, reg(2), reg(0)),
            (DISPLAY_MESSAGE, sreg(0)),
            (ASSIGN, ok_var, 1),
            (ELSE_TRY,),
            (EQ, reg(0), -1),
            *ops[1:],
            (ASSIGN, ok_var, 1),
            (TRY_END,),
            (EQ, ok_var, 1),
        ]
    ctx.patch_script("cf_food_consumption_display_message", _patch_food_msg)

    # 13. internal_politics_rate_feast_to_s9
    def _patch_rate_feast(ops: List[Op]) -> List[Op]:
        if has_qstr_call(ops, q["rate_feast"]):
            return ops
        scan_idx = find_unique_op_index(
            ops,
            lambda i, s: (
                i > 0
                and (s[0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT
                and (ops[i - 1][0] & OP_MASK) == IS_BETWEEN
            ),
            "rate_feast:scan_amt",
        )
        spice_div_hits = [
            i for i in range(len(ops))
            if (ops[i][0] & OP_MASK) == VAL_DIV and i >= 3 and (ops[i - 3][0] & OP_MASK) == ITEM_GET_SLOT and ops[i - 3][3] == 7
        ]
        if len(spice_div_hits) != 2:
            raise FingerprintError(f"rate_feast: expected 2 spice/oil divisions, got {len(spice_div_hits)}")
        v_div = ops[spice_div_hits[0]][2]

        consume_idx = find_unique_op_index(
            ops,
            lambda i, s: (
                i + 1 < len(ops)
                and s == (TRY_BEGIN,)
                and (ops[i + 1][0] & OP_MASK) == EQ
                and ops[i + 1][1] == ops[2][1]
                and ops[i + 1][2] == 1
            ),
            "rate_feast:consume_block",
        )
        consume_end = find_closing_try(ops, consume_idx)

        v_troop, v_target, v_mode = ops[0][1], ops[1][1], ops[2][1]
        dyn = l(40)
        orig_amt = ops[scan_idx]
        wrapped_amt: List[Op] = [
            (TRY_BEGIN,),
            (WSE_INV_GET_CONFIG, dyn, q_key_dyn, 0),
            (EQ, dyn, 1),
            emit_lua_call(q["should_skip_meat_spoil"]),
            (TROOP_INVENTORY_SLOT_GET_QUANTITY, orig_amt[1], orig_amt[2], orig_amt[3]),
            (ELSE_TRY,),
            orig_amt,
            (TRY_END,),
        ]
        wrapped_consume: List[Op] = [
            (TRY_BEGIN,),
            emit_lua_call(q["should_skip_meat_spoil"]),
            emit_lua_call(q["rate_feast"], v_troop, v_target, v_mode, v_div, itm_spice, itm_oil),
            (ELSE_TRY,),
            *ops[consume_idx:consume_end + 1],
            (TRY_END,),
        ]
        return ops[:scan_idx] + wrapped_amt + ops[scan_idx + 1:consume_idx] + wrapped_consume + ops[consume_end + 1:]
    ctx.patch_script("internal_politics_rate_feast_to_s9", _patch_rate_feast)
