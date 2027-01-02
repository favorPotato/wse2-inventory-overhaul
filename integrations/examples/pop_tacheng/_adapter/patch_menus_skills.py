"""`menus.txt` and `skills.txt` patching for pop_tacheng."""

from __future__ import annotations

from typing import Dict

from patcher_core import (
    ASSIGN,
    ELSE_TRY,
    EQ,
    MenuEntry,
    MenuOption,
    OP_MASK,
    PatchContext,
    TROOP_SET_INVENTORY_SLOT,
    TRY_BEGIN,
    TRY_END,
    emit_lua_call,
    emit_lua_call_neg,
    find_unique_menu_option,
    find_unique_op_index,
    g,
    l,
    reg,
    validate_cns_spacing,
)

from .locators import extract_take_food_locals
from .symbols import (
    BAZAAR_OPTION_NAME,
    CENTER_CHEST_OPTION_NAME,
    HOUSEHOLD_CHEST_OPTION_NAME,
    VANILLA_TOWN_MERCHANT_OPTIONS,
    has_qstr_call,
    replace_106_with_cap,
)


def patch_menus(ctx: PatchContext, q: Dict[str, int]) -> None:
    cur_town_g = g(ctx.syms.variables["current_town"])
    cns_menus = ctx.get_csv("languages/cns/game_menus.csv")

    def _ensure_menu_cns(key: str, text: str) -> None:
        validate_cns_spacing(text, key=key)
        if cns_menus is not None:
            cns_menus.ensure(key, text)

    _ensure_menu_cns(CENTER_CHEST_OPTION_NAME, "打 开 领 地 储 物 箱 ")
    _ensure_menu_cns(HOUSEHOLD_CHEST_OPTION_NAME, "打 开 家 族 储 物 箱 ")
    _ensure_menu_cns(BAZAAR_OPTION_NAME, "进 入 城 镇 大 集 市 ")

    # 1. menu_village_hostile_action
    def _p_hostile(m: MenuEntry) -> MenuEntry:
        _, opt = find_unique_menu_option(m, lambda o: o.name == "mno_village_take_food", "take_food")
        opt.cond = replace_106_with_cap(opt.cond, l(0), l(20))
        return m
    ctx.patch_menu("menu_village_hostile_action", _p_hostile)

    # 2. menu_village_infestation_removed
    def _p_infest(m: MenuEntry) -> MenuEntry:
        m.init_ops = replace_106_with_cap(m.init_ops, l(1), l(20))
        return m
    ctx.patch_menu("menu_village_infestation_removed", _p_infest)

    # 3. menu_train_peasants_against_bandits_success
    def _p_train(m: MenuEntry) -> MenuEntry:
        m.init_ops = replace_106_with_cap(m.init_ops, l(0), l(20))
        return m
    ctx.patch_menu("menu_train_peasants_against_bandits_success", _p_train)

    # 4. menu_village_take_food
    def _p_take_food(m: MenuEntry) -> MenuEntry:
        _, opt = find_unique_menu_option(m, lambda o: o.name == "mno_take_supplies", "take_supplies")
        if has_qstr_call(opt.cons, q["village_take_food_halve"]):
            return m
        elder_var, slot_var = extract_take_food_locals(opt.cons)
        cap_var = l(20)
        set_idx = find_unique_op_index(
            opt.cons,
            lambda _i, s: (s[0] & OP_MASK) == TROOP_SET_INVENTORY_SLOT and s[1] == elder_var and s[2] == slot_var and s[3] == -1,
            "village_take_food:set_empty",
        )
        orig_clear = opt.cons[set_idx]
        opt.cons[set_idx:set_idx + 1] = [
            (TRY_BEGIN,),
            emit_lua_call(q["village_take_food_halve"], elder_var, slot_var),
            (ELSE_TRY,),
            orig_clear,
            (TRY_END,),
        ]
        opt.cons = replace_106_with_cap(opt.cons, elder_var, cap_var)
        return m
    ctx.patch_menu("menu_village_take_food", _p_take_food)

    # 5. menu_handle_daily_affairs
    def _p_daily(m: MenuEntry) -> MenuEntry:
        opts = [
            o for o in m.options
            if o.name not in (CENTER_CHEST_OPTION_NAME, HOUSEHOLD_CHEST_OPTION_NAME)
        ]
        center_opt = MenuOption(
            name=CENTER_CHEST_OPTION_NAME,
            cond=[
                (ASSIGN, l(23), reg(0)),
                (ASSIGN, l(24), 0),
                (TRY_BEGIN,),
                emit_lua_call(q["can_open_fief_chest"], cur_town_g),
                (ASSIGN, l(24), 1),
                (TRY_END,),
                (ASSIGN, reg(0), l(23)),
                (EQ, l(24), 1),
            ],
            text="Open_fief_chest.",
            cons=[
                (TRY_BEGIN,),
                emit_lua_call(q["open_fief_chest"], cur_town_g),
                (TRY_END,),
            ],
            door_text=".",
        )
        hh_opt = MenuOption(
            name=HOUSEHOLD_CHEST_OPTION_NAME,
            cond=[
                (ASSIGN, l(23), reg(0)),
                (ASSIGN, l(24), 0),
                (TRY_BEGIN,),
                emit_lua_call(q["can_open_household_chest"], cur_town_g),
                (ASSIGN, l(24), 1),
                (TRY_END,),
                (ASSIGN, reg(0), l(23)),
                (EQ, l(24), 1),
            ],
            text="Open_household_chest.",
            cons=[
                (TRY_BEGIN,),
                emit_lua_call(q["open_household_chest"], cur_town_g),
                (TRY_END,),
            ],
            door_text=".",
        )
        back_idx = next((i for i, o in enumerate(opts) if o.name == "mno_back_to_town_menu"), None)
        if back_idx is not None:
            opts[back_idx:back_idx] = [center_opt, hh_opt]
        else:
            opts.extend([center_opt, hh_opt])
        m.options = opts
        return m
    ctx.patch_menu("menu_handle_daily_affairs", _p_daily)

    # 6. menu_town_trade
    def _p_town_trade(m: MenuEntry) -> MenuEntry:
        opts = [o for o in m.options if o.name != BAZAAR_OPTION_NAME]
        neg_cond = emit_lua_call_neg(q["bazaar_can_open"], cur_town_g)
        for o in opts:
            if o.name in VANILLA_TOWN_MERCHANT_OPTIONS:
                if not o.cond or o.cond[0] != neg_cond:
                    o.cond = [neg_cond] + list(o.cond)
        bazaar_opt = MenuOption(
            name=BAZAAR_OPTION_NAME,
            cond=[emit_lua_call(q["bazaar_can_open"], cur_town_g)],
            text="Enter_the_town_bazaar.",
            cons=[
                (TRY_BEGIN,),
                emit_lua_call(q["bazaar_open"], cur_town_g),
                (TRY_END,),
            ],
            door_text=".",
        )
        assess_idx = next((i for i, o in enumerate(opts) if o.name == "mno_assess_prices"), None)
        insert_idx = (assess_idx + 1) if assess_idx is not None else 0
        opts.insert(insert_idx, bazaar_opt)
        m.options = opts
        return m
    ctx.patch_menu("menu_town_trade", _p_town_trade)


def patch_skills(ctx: PatchContext) -> None:
    ctx.patch_skill_desc(
        "skl_inventory_management",
        "Increases party carry capacity (flat + percentage) for every healthy hero in the party.",
        "每 点 增 加 全 队 运 力  (固 定 值  + 百 分 比 ), 主 角 与 未 负 伤 同 伴 均 可 生 效 . (领 袖 技 能 )",
    )
