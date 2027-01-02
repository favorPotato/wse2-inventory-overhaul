"""Shared constants, symbol lists, and bytecode inspection helpers for pop_tacheng."""

from __future__ import annotations

import os
from typing import List, Sequence, Tuple

from patcher_core import (
    CALL_SCRIPT,
    OP_MASK,
    OP_WSE_INV_LUA_CALL,
    Op,
    PatchContext,
    TAG_SCRIPT,
    TAG_TROOP,
    TROOP_GET_INVENTORY_CAPACITY,
    TRY_FOR_RANGE,
    decode_tag,
    qstr,
)

ADAPTER_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
REPO_ROOT = os.path.abspath(os.path.join(ADAPTER_DIR, "..", "..", ".."))
MOD_LUA_DIR = os.path.join(ADAPTER_DIR, "lua", "wse2_inv_pop")
MAIN_SNIPPET_PATH = os.path.join(ADAPTER_DIR, "lua", "main_snippet.lua")
HEADER_OPS_PATH = os.path.join(REPO_ROOT, "lua", "msfiles", "header_operations.py")

ITEM_TYPE_HORSE = 1

# Integer queue IDs matching `lua/wse2_inv_pop/init.lua` QUEUE_ID_BY_INT.
QUEUE_DIALOG_SPECS: Tuple[Tuple[str, str, int], ...] = (
    ("dlga_camp_blacksmith_queue_pending_open:camp_blacksmith_queue_pending_return",
     "dlga_camp_blacksmith_queue_pending_finish:camp_blacksmith_queue_hub_start", 1),
    ("dlga_camp_blacksmith_queue_ready_open:camp_blacksmith_queue_ready_return",
     "dlga_camp_blacksmith_queue_ready_finish:camp_blacksmith_queue_hub_start", 2),
    ("dlga_camp_vet_queue_pending_open:camp_vet_queue_pending_return",
     "dlga_camp_vet_queue_pending_finish:camp_vet_queue_hub_start", 3),
    ("dlga_camp_vet_queue_ready_open:camp_vet_queue_ready_return",
     "dlga_camp_vet_queue_ready_finish:camp_vet_queue_hub_start", 4),
    ("dlga_order_blacksmith_queue_pending_open:order_blacksmith_queue_pending_return",
     "dlga_order_blacksmith_queue_pending_finish:order_blacksmith_queue_hub_start", 5),
    ("dlga_order_blacksmith_queue_ready_open:order_blacksmith_queue_ready_return",
     "dlga_order_blacksmith_queue_ready_finish:order_blacksmith_queue_hub_start", 6),
)

# Canonical symbol subset exported to `lua/wse2_inv_pop/config_generated.lua`.
GEN_ITEMS: Tuple[str, ...] = (
    "itm_spice",
    "itm_smoked_fish",
    "itm_baggage_train",
    "itm_siege_supply",
    "itm_raw_date_fruit",
    "itm_book_noldor_1",
    "itm_oil",
    "itm_grain",
    "itm_dried_meat",
    "itm_ale",
    "itm_wine",
    "itm_bread",
    "itm_horse_meat",
    "itm_sausages",
    "itm_cattle_meat",
    "itm_chicken",
    "itm_pork",
)

GEN_TROOPS: Tuple[str, ...] = (
    "trp_player",
    "trp_temp_troop",
    "trp_temp_troop_2",
    "trp_household_possessions",
    "trp_npc_adonja",
    "trp_kingdom_1_lord",
    "trp_npc_01",
    "trp_hero_red_sir_actus",
    "trp_npc_lethaldiran",
    "trp_npc_alistair",
    "trp_npc_rayne",
    "trp_npc_frederick",
    "trp_npc_roland",
    "trp_npc_boadice",
    "trp_kingdom_1_pretender",
    "trp_town_1_seneschal_chest",
    "trp_castle_1_seneschal",
    "trp_castle_21_seneschal",
    "trp_salt_mine_merchant",
    "trp_order_quartermaster",
    "trp_noldor_merchant",
    "trp_quigfen",
)

GEN_PARTIES: Tuple[str, ...] = (
    "p_main_party",
    "p_town_1",
    "p_castle_1",
    "p_village_1",
    "p_salt_mine",
    "p_old_ruins",
    "p_snake_stronghold",
)

GEN_SCRIPTS: Tuple[str, ...] = (
    "copy_inventory",
    "get_troop_item_amount",
    "sort_food",
    "auto_sell",
    "cf_is_party_on_water",
    "center_get_production",
    "center_get_consumption",
    "old_ruins_repair_get_worker_slots",
    "old_ruins_repair_eval_job",
    "order_stronghold_upgrade_eval_job",
    "cf_steal_goods_take",
    "steal_goods_clear_loot",
    "game_event_buy_item",
    "game_event_sell_item",
    "game_get_item_extra_text",
)

GEN_SKILLS: Tuple[str, ...] = (
    "skl_inventory_management",
    "skl_tracking",
)

GEN_GLOBALS: Tuple[str, ...] = (
    "current_town",
    "g_player_court",
    "g_encountered_party",
    "g_darlion",
    "g_the_new_system_of_economics",
    "g_player_is_captive",
    "g_steal_goods_town",
    "g_steal_goods_merchant",
    "g_steal_goods_count",
    "g_steal_goods_searches",
    "g_steal_goods_battle",
    "g_steal_goods_state",
    "g_steal_goods_slot",
    "g_steal_goods_item",
)

GEN_FACTIONS: Tuple[str, ...] = (
    "fac_no_faction",
    "fac_commoners",
    "fac_outlaws",
    "fac_neutral",
    "fac_player_faction",
    "fac_player_supporters_faction",
    "fac_kingdom_1",
    "fac_kingdom_2",
    "fac_kingdom_3",
    "fac_kingdom_4",
    "fac_kingdom_5",
)

VANILLA_TOWN_MERCHANT_OPTIONS: Tuple[str, ...] = (
    "mno_trade_with_weaponsmith",
    "mno_trade_with_armorsmith",
    "mno_trade_with_horse_trader",
    "mno_trade_with_merchant",
)

BAZAAR_OPTION_NAME = "mno_wse_inv_town_bazaar"
CENTER_CHEST_OPTION_NAME = "mno_wse_open_center_chest"
HOUSEHOLD_CHEST_OPTION_NAME = "mno_wse_open_household_chest"


def called_script_names(ctx: PatchContext, ops: Sequence[Op]) -> set[str]:
    names: set[str] = set()
    for stmt in ops:
        if (stmt[0] & OP_MASK) == CALL_SCRIPT and len(stmt) >= 2:
            tg, idx = decode_tag(stmt[1])
            if tg == TAG_SCRIPT and 0 <= idx < len(ctx.syms.script_names):
                names.add(ctx.syms.script_names[idx])
    return names


def referenced_troop_names(ctx: PatchContext, ops: Sequence[Op]) -> set[str]:
    names: set[str] = set()
    for stmt in ops:
        for arg in stmt[1:]:
            tg, idx = decode_tag(arg)
            if tg == TAG_TROOP and 0 <= idx < len(ctx.syms.troop_names):
                names.add(ctx.syms.troop_names[idx])
    return names


def q_handler(ctx: PatchContext, handler_name: str) -> int:
    """Register `handler_name` in `quick_strings.txt` (zero `strings.txt` additions)."""
    qid = f"qstr_wse_lua_{handler_name}"
    return qstr(ctx.ensure_quick_string(qid, handler_name))


def q_text(ctx: PatchContext, qstr_id: str, text: str) -> int:
    return qstr(ctx.ensure_quick_string(qstr_id, text))


def has_qstr_call(ops: Sequence[Op], q_op: int) -> bool:
    return any((s[0] & OP_MASK) == OP_WSE_INV_LUA_CALL and len(s) >= 2 and s[1] == q_op for s in ops)


def replace_106_with_cap(ops: Sequence[Op], troop_op: int, cap_var: int) -> List[Op]:
    out: List[Op] = []
    for st in ops:
        if (st[0] & OP_MASK) == TRY_FOR_RANGE and st[2] == 10 and st[3] == 106:
            out.append((TROOP_GET_INVENTORY_CAPACITY, cap_var, troop_op))
            out.append((TRY_FOR_RANGE, st[1], 10, cap_var))
        else:
            out.append(st)
    return out
