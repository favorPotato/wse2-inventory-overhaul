"""`conversation.txt` patching for pop_tacheng."""

from __future__ import annotations

from typing import Dict, List

from patcher_core import (
    ASSIGN,
    CALL_SCRIPT,
    CHANGE_SCREEN_INVENTORY_CHEST,
    CHANGE_SCREEN_LOOT,
    DialogEntry,
    ELSE_TRY,
    EQ,
    FingerprintError,
    GE,
    OP_MASK,
    Op,
    PLAYER_HAS_ITEM,
    PatchContext,
    PatchError,
    QUEST_GET_SLOT,
    STORE_ADD,
    STORE_FREE_INVENTORY_CAPACITY,
    STORE_ITEM_KIND_COUNT,
    STORE_ITEM_VALUE,
    STORE_SUB,
    STR_STORE_STRING,
    TROOP_GET_INVENTORY_CAPACITY,
    TROOP_GET_INVENTORY_SLOT,
    TROOP_INVENTORY_SLOT_ADD_QUANTITY,
    TROOP_INVENTORY_SLOT_GET_QUANTITY,
    TROOP_MOVE_SLOT_ITEM,
    TROOP_REMOVE_ITEM,
    TROOP_REMOVE_ITEMS,
    TROOP_SET_INVENTORY_SLOT,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_RANGE,
    VAL_ADD,
    VAL_DIV,
    VAL_MAX,
    VAL_MIN,
    WSE_INV_GET_CONFIG,
    emit_lua_call,
    extract_unique_local,
    find_closing_try,
    find_unique_dialog,
    find_unique_op_index,
    g,
    itm,
    l,
    reg,
    sreg,
    trp,
)

from .symbols import QUEUE_DIALOG_SPECS, has_qstr_call, q_handler, q_text


def patch_dialogs(ctx: PatchContext, q: Dict[str, int]) -> None:
    cf = ctx.conversation
    if cf is None:
        raise PatchError("conversation.txt missing")

    trp_player = trp(ctx.syms.troops["trp_player"])
    trp_chest = trp(ctx.syms.troops["trp_household_possessions"])
    trp_temp = trp(ctx.syms.troops["trp_temp_troop"])
    itm_gold = itm(ctx.syms.items["itm_gold"])
    itm_grain = itm(ctx.syms.items["itm_grain"])
    itm_dried = itm(ctx.syms.items["itm_dried_meat"])
    itm_ale = itm(ctx.syms.items["itm_ale"])
    itm_wine = itm(ctx.syms.items["itm_wine"])
    g_talk_troop = g(ctx.syms.variables["g_talk_troop"])

    cns_dialogs = ctx.get_csv("languages/cns/dialogs.csv")

    def _dlg(did: str) -> DialogEntry:
        return find_unique_dialog(cf, lambda d: d.dialog_id == did, did)

    # --- General compat (9 dialogs) ---
    # 1. Spouse household chest
    d_spouse = _dlg("dlga_spouse_talk:spouse_household_possessions")

    def _p_spouse(d: DialogEntry) -> DialogEntry:
        if any((s[0] & OP_MASK) == CHANGE_SCREEN_INVENTORY_CHEST for s in d.cons):
            return d
        idx = find_unique_op_index(
            d.cons,
            lambda _i, s: (s[0] & OP_MASK) == CHANGE_SCREEN_LOOT and s[1] == trp_chest,
            "spouse_chest:loot",
        )
        d.cons[idx:idx + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["open_household_chest"]),
            (ELSE_TRY,),
            d.cons[idx],
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_spouse, _p_spouse)

    # 2-3. Spouse feast capacity (2 dialogs)
    feast_dlgs = [cf.get(i) for i in range(cf.count()) if cf.get(i).dialog_id.startswith("dlga_spouse_feast_confirm_5:")]
    if len(feast_dlgs) != 2:
        raise FingerprintError(f"dlga_spouse_feast_confirm_5: expected 2 matches, got {len(feast_dlgs)}")
    for fd in feast_dlgs:
        ctx.patch_dialog(
            fd,
            lambda d: DialogEntry(
                d.index, d.dialog_id, d.speaker, d.state,
                [(STORE_FREE_INVENTORY_CAPACITY, s[1], s[2]) if (s[0] & OP_MASK) == TROOP_GET_INVENTORY_CAPACITY else s for s in d.cond],
                d.text, d.end_state, d.cons, d.voiceover,
            ),
        )

    # 4. Wife outfit wardrobe
    d_wife = _dlg("dlga_wife_outfit:close_window")
    q_dyn = q_text(ctx, "qstr_wse_key_use_dyn", "use_dynamic_inventory")

    def _p_wife(d: DialogEntry) -> DialogEntry:
        if any((s[0] & OP_MASK) == TROOP_MOVE_SLOT_ITEM for s in d.cons):
            return d
        dyn = l(21)
        out: List[Op] = []
        range_hits = 0
        swap_hits = 0
        i = 0
        while i < len(d.cons):
            if (
                i + 1 < len(d.cons)
                and (d.cons[i][0] & OP_MASK) == STORE_ADD
                and d.cons[i][2] == 10
                and d.cons[i][3] == 3
                and (d.cons[i + 1][0] & OP_MASK) == TRY_FOR_RANGE
            ):
                bound_var = d.cons[i][1]
                out.append((TROOP_GET_INVENTORY_CAPACITY, bound_var, trp_chest))
                out.append((TRY_FOR_RANGE, d.cons[i + 1][1], 10, bound_var))
                range_hits += 1
                i += 2
                continue
            if (
                i + 2 < len(d.cons)
                and (d.cons[i][0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT
                and d.cons[i][2] == trp_chest
                and (d.cons[i + 1][0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT
                and (d.cons[i + 2][0] & OP_MASK) == TRY_BEGIN
            ):
                end_t = find_closing_try(d.cons, i + 2)
                spouse_t, eq_slot, chest_slot = d.cons[i + 1][1], d.cons[i + 1][2], d.cons[i][3]
                out.extend([
                    (WSE_INV_GET_CONFIG, dyn, q_dyn, 0),
                    (TRY_BEGIN,),
                    (EQ, dyn, 1),
                    (TROOP_MOVE_SLOT_ITEM, trp_chest, chest_slot, spouse_t, eq_slot, 0),
                    (ELSE_TRY,),
                    *d.cons[i:end_t + 1],
                    (TRY_END,),
                ])
                swap_hits += 1
                i = end_t + 1
                continue
            out.append(d.cons[i])
            i += 1
        if range_hits != 3 or swap_hits != 3:
            raise FingerprintError(
                f"{d.dialog_id}: expected range=3 & swap=3, got range={range_hits} & swap={swap_hits}"
            )
        d.cons = out
        return d

    ctx.patch_dialog(d_wife, _p_wife)

    # 5. War room count check
    d_war = _dlg("dlga_pop2_war_room_menu_12:pop2_war_room_menu_3.1")
    ctx.patch_dialog(
        d_war,
        lambda d: DialogEntry(
            d.index, d.dialog_id, d.speaker, d.state,
            [(STORE_ITEM_KIND_COUNT, l(0), itm_gold, trp_player), (GE, l(0), 10)],
            d.text, d.end_state, d.cons, d.voiceover,
        ),
    )

    # 6. Hall order guard books turn-in (4000/4002, clamp take >= 0)
    d_books = _dlg("dlga_hall_order_guard_talk_books_1:close_window")

    def _p_books(d: DialogEntry) -> DialogEntry:
        if any((s[0] & OP_MASK) == TROOP_INVENTORY_SLOT_ADD_QUANTITY for s in d.cons):
            return d
        si = find_unique_op_index(
            d.cons,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT and s[1] == trp_player and s[3] == -1,
            "books:set_empty",
        )
        if si + 1 >= len(d.cons) or (d.cons[si + 1][0] & OP_MASK) != VAL_ADD:
            raise FingerprintError(f"{d.dialog_id}: expected val_add immediately after set_inventory_slot")
        slot_var = d.cons[si][2]
        count_var = d.cons[si + 1][1]
        dyn, qty, take, rem = l(20), l(21), l(22), l(23)
        d.cons[si:si + 2] = [
            (WSE_INV_GET_CONFIG, dyn, q_dyn, 0),
            (TRY_BEGIN,),
            (EQ, dyn, 1),
            (TROOP_INVENTORY_SLOT_GET_QUANTITY, qty, trp_player, slot_var),
            (STORE_SUB, rem, 3, count_var),
            (ASSIGN, take, qty),
            (VAL_MIN, take, rem),
            (VAL_MAX, take, 0),
            (STORE_SUB, rem, 0, take),
            (TROOP_INVENTORY_SLOT_ADD_QUANTITY, trp_player, slot_var, rem),
            (VAL_ADD, count_var, take),
            (ELSE_TRY,),
            d.cons[si],
            d.cons[si + 1],
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_books, _p_books)

    # 7-8. Deserter & bandit barter item value -> 4013("barter_slot_value", troop, slot)
    def _patch_barter(ops: List[Op], label: str) -> List[Op]:
        if has_qstr_call(ops, q["barter_slot_value"]):
            return ops
        val_i = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == STORE_ITEM_VALUE, f"{label}:val")
        item_v, dst_v = ops[val_i][2], ops[val_i][1]
        slot_i = find_unique_op_index(ops, lambda _i, s: (s[0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT and s[1] == item_v, f"{label}:slot")
        slot_v = ops[slot_i][3]
        return ops[:val_i] + [
            (TRY_BEGIN,),
            emit_lua_call(q["barter_slot_value"], trp_player, slot_v),
            (ASSIGN, dst_v, reg(0)),
            (ELSE_TRY,),
            ops[val_i],
            (TRY_END,),
        ] + ops[val_i + 1:]

    d_des = _dlg("dlga_deserter_barter:deserter_barter_2")
    ctx.patch_dialog(
        d_des,
        lambda d: DialogEntry(
            d.index, d.dialog_id, d.speaker, d.state, d.cond, d.text, d.end_state,
            _patch_barter(d.cons, "deserter_barter"), d.voiceover,
        ),
    )
    d_ban = _dlg("dlga_bandit_barter:bandit_barter_2")
    ctx.patch_dialog(
        d_ban,
        lambda d: DialogEntry(
            d.index, d.dialog_id, d.speaker, d.state,
            _patch_barter(d.cond, "bandit_barter"), d.text, d.end_state, d.cons, d.voiceover,
        ),
    )

    # 9. Master craftsman auction stock value -> 4013("auction_slot_value", troop, slot, raw_val)
    d_auc = _dlg("dlga_master_craftsman_auction_price:master_craftsman_auction_decide")

    def _p_auc(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cond, q["auction_slot_value"]):
            return d
        div_i = find_unique_op_index(
            d.cond,
            lambda _i, s: (s[0] & OP_MASK) == VAL_DIV and s[2] == 1200,
            "auction:val_div_1200",
        )
        slot_v = extract_unique_local(
            d.cond,
            lambda s: (s[0] & OP_MASK) == TROOP_GET_INVENTORY_SLOT and s[2] == g_talk_troop,
            "auction:slot_var",
            arg_index=2,
        )
        raw_val_v = d.cond[div_i][1]
        d.cond[div_i:div_i + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["auction_slot_value"], g_talk_troop, slot_v, raw_val_v),
            (ASSIGN, raw_val_v, reg(0)),
            (ELSE_TRY,),
            d.cond[div_i],
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_auc, _p_auc)

    # --- 3 blacksmiths x 2 queues x 2 dialogs = 12 dialogs ---
    for open_id, finish_id, q_int_id in QUEUE_DIALOG_SPECS:
        is_pending = q_int_id in (1, 3, 5)
        d_open = _dlg(open_id)
        d_fin = _dlg(finish_id)

        def _make_q_open(qid: int, pending: bool, label: str):
            def _p_open(d: DialogEntry) -> DialogEntry:
                hkey = "queue_arm_pending" if pending else "queue_open_ready"
                if has_qstr_call(d.cons, q[hkey]):
                    return d
                loot_idx = find_unique_op_index(
                    d.cons,
                    lambda _i, s: (s[0] & OP_MASK) == CHANGE_SCREEN_LOOT and s[1] == trp_temp,
                    f"{label}:loot",
                )
                hook: List[Op] = [(TRY_BEGIN,), emit_lua_call(q[hkey], qid), (TRY_END,)]
                if pending:
                    d.cons = hook + d.cons
                else:
                    d.cons[loot_idx:loot_idx] = hook
                return d
            return _p_open

        def _make_q_fin(qid: int, pending: bool, label: str):
            def _p_fin(d: DialogEntry) -> DialogEntry:
                hkey = "queue_open_pending" if pending else "queue_open_ready"
                if has_qstr_call(d.cons, q[hkey]):
                    return d
                loot_idx = find_unique_op_index(
                    d.cons,
                    lambda _i, s: (s[0] & OP_MASK) == CHANGE_SCREEN_LOOT and s[1] == trp_temp,
                    f"{label}:loot",
                )
                d.cons[loot_idx:loot_idx] = [(TRY_BEGIN,), emit_lua_call(q[hkey], qid), (TRY_END,)]
                return d
            return _p_fin

        ctx.patch_dialog(d_open, _make_q_open(q_int_id, is_pending, open_id))
        ctx.patch_dialog(d_fin, _make_q_fin(q_int_id, is_pending, finish_id))

    # --- Consumable quests (13 dialogs) ---
    # 1. Village elder grain turn-in condition + text
    d_grain_chk = _dlg("dlga_village_elder_active_mission_2:village_elder_deliver_grain_thank")

    def _p_grain_chk(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cond, q["quest_has_enough"]):
            return d
        ci = find_unique_op_index(
            d.cond,
            lambda i, s: (
                i + 2 < len(d.cond)
                and (s[0] & OP_MASK) == CALL_SCRIPT
                and len(s) >= 4
                and s[3] == itm_grain
                and (d.cond[i + 1][0] & OP_MASK) == ASSIGN
                and (d.cond[i + 2][0] & OP_MASK) == GE
            ),
            "grain_chk:anchor",
        )
        req_packs = d.cond[ci + 2][2]
        ok_var = l(23)
        q_fb = q_text(ctx, "qstr_wse_fb_grain_turnin", "Indeed._I_brought_you_{reg5}_packs_of_grain.")
        d.cond[ci:ci + 3] = [
            (ASSIGN, reg(0), -1),
            (ASSIGN, ok_var, 0),
            (TRY_BEGIN,),
            emit_lua_call(q["quest_has_enough"], trp_player, itm_grain, req_packs),
            (ASSIGN, ok_var, 1),
            (ELSE_TRY,),
            (EQ, reg(0), -1),
            d.cond[ci],
            d.cond[ci + 1],
            d.cond[ci + 2],
            (ASSIGN, ok_var, 1),
            (TRY_END,),
            (EQ, ok_var, 1),
        ]
        d.cond.extend([
            (TRY_BEGIN,),
            emit_lua_call(q["pop_grain_turnin_text"], req_packs),
            (STR_STORE_STRING, sreg(30), sreg(0)),
            (ELSE_TRY,),
            (ASSIGN, reg(5), req_packs),
            (STR_STORE_STRING, sreg(30), q_fb),
            (TRY_END,),
        ])
        d.text = "{s30}"
        if cns_dialogs is not None:
            cns_dialogs.ensure(d.dialog_id, "{s30}")
        return d

    ctx.patch_dialog(d_grain_chk, _p_grain_chk)

    # 2. Village elder grain accept dialog text
    d_grain_acc = _dlg("dlga_village_elder_tell_deliver_grain_mission_2:village_elder_tell_deliver_grain_mission_3")

    def _p_grain_acc(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cond, q["pop_grain_accept_text"]):
            return d
        q_fb = q_text(ctx, "qstr_wse_fb_grain_accept", d.text)
        d.cond.extend([
            (TRY_BEGIN,),
            emit_lua_call(q["pop_grain_accept_text"], reg(5)),
            (STR_STORE_STRING, sreg(30), sreg(0)),
            (ELSE_TRY,),
            (STR_STORE_STRING, sreg(30), q_fb),
            (TRY_END,),
        ])
        d.text = "{s30}"
        if cns_dialogs is not None:
            cns_dialogs.ensure(d.dialog_id, "{s30}")
        return d

    ctx.patch_dialog(d_grain_acc, _p_grain_acc)

    # 3. Village elder grain quest log note (s2)
    d_grain_log = _dlg("dlga_village_elder_tell_mission:village_elder_tell_deliver_grain_mission")

    def _p_grain_log(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cons, q["pop_grain_log_text"]):
            return d
        if not d.cons or (d.cons[-1][0] & OP_MASK) != STR_STORE_STRING or d.cons[-1][1] != sreg(2):
            raise FingerprintError(f"{d.dialog_id}: grain quest log s2 anchor not found")
        orig_s2 = d.cons[-1]
        d.cons = d.cons[:-1] + [
            (TRY_BEGIN,),
            emit_lua_call(q["pop_grain_log_text"], reg(5)),
            (STR_STORE_STRING, sreg(2), sreg(0)),
            (ELSE_TRY,),
            orig_s2,
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_grain_log, _p_grain_log)

    # 4. Village elder grain item removal
    d_grain_rem = _dlg("dlga_village_elder_deliver_grain_thank:village_elder_deliver_grain_thank_2")

    def _p_grain_rem(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cons, q["quest_remove_items"]):
            return d
        ri = find_unique_op_index(
            d.cons,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_REMOVE_ITEMS and s[2] == itm_grain,
            "grain_rem:remove_items",
        )
        orig_rem = d.cons[ri]
        d.cons[ri:ri + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["quest_remove_items"], orig_rem[1], itm_grain, orig_rem[3]),
            (ELSE_TRY,),
            orig_rem,
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_grain_rem, _p_grain_rem)

    # 5. Camp master supplies turn-in
    d_camp = _dlg("dlga_camp_master_supplies_1:camp_master_supplies_2")

    def _p_camp(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cond, q["quest_has_enough"]):
            return d
        scale_items = {itm_dried, itm_ale}
        new_cond: List[Op] = []
        cond_hits = 0
        i = 0
        while i < len(d.cond):
            if (
                i + 2 < len(d.cond)
                and (d.cond[i][0] & OP_MASK) == STORE_ITEM_KIND_COUNT
                and d.cond[i][2] in scale_items
                and (d.cond[i + 1][0] & OP_MASK) == GE
                and (d.cond[i + 2][0] & OP_MASK) == VAL_ADD
            ):
                item_op = d.cond[i][2]
                req_packs = d.cond[i + 1][2]
                ok_var = l(23)
                new_cond.extend([
                    d.cond[i],
                    (ASSIGN, reg(0), -1),
                    (ASSIGN, ok_var, 0),
                    (TRY_BEGIN,),
                    emit_lua_call(q["quest_has_enough"], trp_player, item_op, req_packs),
                    d.cond[i + 2],
                    (ASSIGN, ok_var, 1),
                    (ELSE_TRY,),
                    (EQ, reg(0), -1),
                    d.cond[i + 1],
                    d.cond[i + 2],
                    (ASSIGN, ok_var, 1),
                    (TRY_END,),
                    (EQ, ok_var, 1),
                ])
                cond_hits += 1
                i += 3
                continue
            new_cond.append(d.cond[i])
            i += 1
        if cond_hits != 2:
            raise FingerprintError(f"{d.dialog_id}: expected 2 consumable cond checks, got {cond_hits}")

        new_cons: List[Op] = []
        cons_hits = 0
        for stmt in d.cons:
            if (stmt[0] & OP_MASK) == TROOP_REMOVE_ITEMS and len(stmt) == 4 and stmt[2] in scale_items:
                new_cons.extend([
                    (TRY_BEGIN,),
                    emit_lua_call(q["quest_remove_items"], stmt[1], stmt[2], stmt[3]),
                    (ELSE_TRY,),
                    stmt,
                    (TRY_END,),
                ])
                cons_hits += 1
            else:
                new_cons.append(stmt)
        if cons_hits != 2:
            raise FingerprintError(f"{d.dialog_id}: expected 2 consumable removals, got {cons_hits}")

        d.cond = new_cond
        d.cons = new_cons
        return d

    ctx.patch_dialog(d_camp, _p_camp)

    # 6. Camp master supplies log (s3)
    d_camp_log = _dlg("dlga_camp_master_rebuild_5:close_window")

    def _p_camp_log(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cons, q["pop_camp_supplies_log_text"]):
            return d
        s3_idx = find_unique_op_index(
            d.cons,
            lambda _i, s: (s[0] & OP_MASK) == STR_STORE_STRING and s[1] == sreg(3),
            "camp_log:s3",
        )
        orig_s3 = d.cons[s3_idx]
        d.cons[s3_idx:s3_idx + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["pop_camp_supplies_log_text"], 5, 1),
            (STR_STORE_STRING, sreg(3), sreg(0)),
            (ELSE_TRY,),
            orig_s3,
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_camp_log, _p_camp_log)

    # 7-12. Guild master deliver wine quest (6 dialogs)
    q["quest_required_qty"] = q_handler(ctx, "quest_required_qty")

    def _inject_wine_scale(ops: List[Op], label: str) -> List[Op]:
        if has_qstr_call(ops, q["quest_required_qty"]):
            return ops
        idx_amt = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == QUEST_GET_SLOT and s[3] == 10,
            f"{label}:slot10",
        )
        idx_itm = find_unique_op_index(
            ops,
            lambda _i, s: (s[0] & OP_MASK) == QUEST_GET_SLOT and s[3] == 14,
            f"{label}:slot14",
        )
        amt_var = ops[idx_amt][1]
        itm_var = ops[idx_itm][1]
        ins = max(idx_amt, idx_itm) + 1
        return ops[:ins] + [
            (TRY_BEGIN,),
            emit_lua_call(q["quest_required_qty"], itm_var, amt_var),
            (ASSIGN, amt_var, reg(0)),
            (TRY_END,),
        ] + ops[ins:]

    for did, fld in (
        ("dlga_merchant_quest_brief:merchant_quest_brief_deliver_wine", "cons"),
        ("dlga_tavernkeeper_talk:tavernkeeper_deliver_wine", "cond"),
        ("dlga_tavernkeeper_deliver_wine:tavernkeeper_pretalk", "cons"),
        ("dlga_tavernkeeper_talk:tavernkeeper_deliver_wine_incomplete", "cond"),
        ("dlga_tavernkeeper_deliver_wine_incomplete:tavernkeeper_pretalk", "cons"),
        ("dlga_tavernkeeper_talk:tavernkeeper_deliver_wine_lost", "cond"),
    ):
        de = _dlg(did)

        def _make_wine(field: str, label: str):
            def _pw(d: DialogEntry) -> DialogEntry:
                if field == "cond":
                    d.cond = _inject_wine_scale(d.cond, label)
                else:
                    d.cons = _inject_wine_scale(d.cons, label)
                return d
            return _pw

        ctx.patch_dialog(de, _make_wine(fld, did))

    # 13. Magic Azziz wine
    d_azz = _dlg("dlga_magic_azziz_a1:magic_weapon_a3")

    def _p_azz(d: DialogEntry) -> DialogEntry:
        if has_qstr_call(d.cond, q["quest_has_enough"]):
            return d
        if len(d.cond) != 1 or d.cond[0] != (PLAYER_HAS_ITEM, itm_wine):
            raise FingerprintError(f"{d.dialog_id}: unexpected wine condition")
        ok_var = l(23)
        d.cond = [
            (ASSIGN, reg(0), -1),
            (ASSIGN, ok_var, 0),
            (TRY_BEGIN,),
            emit_lua_call(q["quest_has_enough"], trp_player, itm_wine, 1),
            (ASSIGN, ok_var, 1),
            (ELSE_TRY,),
            (EQ, reg(0), -1),
            (PLAYER_HAS_ITEM, itm_wine),
            (ASSIGN, ok_var, 1),
            (TRY_END,),
            (EQ, ok_var, 1),
        ]
        ri = find_unique_op_index(
            d.cons,
            lambda _i, s: s == (TROOP_REMOVE_ITEM, trp_player, itm_wine),
            "azziz:remove_wine",
        )
        orig_rem = d.cons[ri]
        d.cons[ri:ri + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["quest_remove_items"], trp_player, itm_wine, 1),
            (ELSE_TRY,),
            orig_rem,
            (TRY_END,),
        ]
        return d

    ctx.patch_dialog(d_azz, _p_azz)
