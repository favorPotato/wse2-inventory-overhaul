"""Fingerprint locators and offline `config_generated.lua` extractor for pop_tacheng."""

from __future__ import annotations

import os
from typing import Dict, List, Sequence, Tuple

from patcher_core import (
    EQ,
    KEY_CLICKED,
    OP_MASK,
    Op,
    PARTY_GET_SLOT,
    PatchContext,
    PatchError,
    TAG_TROOP,
    TROOP_ADD_ITEM,
    TROOP_ADD_MERCHANDISE,
    TROOP_ADD_MERCHANDISE_WITH_FACTION,
    TROOP_CLEAR_INVENTORY,
    TROOP_SORT_INVENTORY,
    TRY_FOR_RANGE,
    decode_tag,
    extract_scene_chest_exceptions,
    extract_unique_local,
    find_unique_simple_trigger,
    find_unique_trigger,
    itm,
    trp,
)

from .symbols import (
    GEN_FACTIONS,
    GEN_GLOBALS,
    GEN_ITEMS,
    GEN_PARTIES,
    GEN_SCRIPTS,
    GEN_SKILLS,
    GEN_TROOPS,
    ITEM_TYPE_HORSE,
    called_script_names,
    referenced_troop_names,
)


def locate_simple_triggers(ctx: PatchContext) -> Dict[str, Tuple[int, str, List[Op]]]:
    stf = ctx.simple_triggers
    if stf is None:
        raise PatchError("simple_triggers.txt missing")

    trp_player = trp(ctx.syms.troops["trp_player"])
    trp_temp = trp(ctx.syms.troops["trp_temp_troop"])
    itm_bread = itm(ctx.syms.items["itm_bread"])
    itm_cattle = itm(ctx.syms.items["itm_cattle_meat"])
    itm_chicken = itm(ctx.syms.items["itm_chicken"])
    itm_pork = itm(ctx.syms.items["itm_pork"])

    st_food = find_unique_simple_trigger(
        stf,
        lambda _i, _iv, ops: {"consume_food", "change_player_party_morale", "objectionable_action"}.issubset(
            called_script_names(ctx, ops)
        ),
        "food_consume",
    )
    st_meat = find_unique_simple_trigger(
        stf,
        lambda _i, _iv, ops: (
            any(itm_cattle in o for o in ops)
            and any(itm_chicken in o for o in ops)
            and any(itm_pork in o for o in ops)
        ),
        "meat_spoil",
    )
    st_bread = find_unique_simple_trigger(
        stf,
        lambda _i, iv, ops: (
            abs(float(iv) - 1.0) < 1e-6
            and len(ops) < 30
            and any(
                (o[0] & OP_MASK) == TROOP_ADD_ITEM and len(o) >= 3 and o[1] == trp_player and o[2] == itm_bread
                for o in ops
            )
        ),
        "freelancer_bread",
    )
    st_ukey = find_unique_simple_trigger(
        stf,
        lambda _i, _iv, ops: (
            any((o[0] & OP_MASK) == KEY_CLICKED for o in ops)
            and any((o[0] & OP_MASK) == TROOP_CLEAR_INVENTORY and len(o) >= 2 and o[1] == trp_temp for o in ops)
        ),
        "u_key_copy",
    )
    return {
        "food_consume": st_food,
        "meat_spoil": st_meat,
        "freelancer_bread": st_bread,
        "u_key_copy": st_ukey,
    }


def locate_triggers(ctx: PatchContext) -> Dict[str, Tuple[int, str, List[Op], List[Op]]]:
    tf = ctx.triggers
    if tf is None:
        raise PatchError("triggers.txt missing")

    def _add_f_types(cons: Sequence[Op]) -> frozenset[int]:
        return frozenset(
            o[3] for o in cons
            if (o[0] & OP_MASK) == TROOP_ADD_MERCHANDISE_WITH_FACTION and len(o) >= 4
        )

    trg_goods = find_unique_trigger(
        tf,
        lambda _i, _t, _c, cons: (
            any((o[0] & OP_MASK) == TROOP_ADD_MERCHANDISE and len(o) >= 3 and o[2] == 11 for o in cons)
            and {"trp_salt_mine_merchant", "trp_order_quartermaster"}.issubset(referenced_troop_names(ctx, cons))
        ),
        "goods_refresh",
    )
    trg_armor = find_unique_trigger(
        tf,
        lambda _i, _t, _c, cons: _add_f_types(cons) == frozenset({12, 13, 14, 15}),
        "armor_refresh",
    )
    trg_weapon = find_unique_trigger(
        tf,
        lambda _i, _t, _c, cons: _add_f_types(cons) == frozenset({2, 3, 4, 5, 6, 7, 8, 9, 10}),
        "weapon_refresh",
    )
    trg_horse = find_unique_trigger(
        tf,
        lambda _i, _t, _c, cons: _add_f_types(cons) == frozenset({ITEM_TYPE_HORSE}),
        "horse_refresh",
    )
    trg_daily = find_unique_trigger(
        tf,
        lambda _i, _t, _c, cons: (
            not any((o[0] & OP_MASK) in (TROOP_ADD_MERCHANDISE, TROOP_ADD_MERCHANDISE_WITH_FACTION) for o in cons)
            and any((o[0] & OP_MASK) == TROOP_SORT_INVENTORY for o in cons)
            and {"trp_noldor_merchant", "trp_quigfen"}.issubset(referenced_troop_names(ctx, cons))
        ),
        "daily_merch_maintenance",
    )
    return {
        "goods": trg_goods,
        "armor": trg_armor,
        "weapon": trg_weapon,
        "horse": trg_horse,
        "daily": trg_daily,
    }


def extract_food_exempt_troops(ctx: PatchContext, food_ops: Sequence[Op]) -> List[str]:
    out: List[str] = []
    for stmt in food_ops:
        if (stmt[0] & OP_MASK) == EQ and len(stmt) == 3:
            tg, idx = decode_tag(stmt[2])
            if tg == TAG_TROOP and 0 <= idx < len(ctx.syms.troop_names):
                out.append(ctx.syms.troop_names[idx])
    return out


def extract_take_food_locals(cons: Sequence[Op], *, label_prefix: str = "village_take_food") -> Tuple[int, int]:
    """Extract `(elder_var, slot_var)` locals from `menu_village_take_food` option consequences."""
    elder_var = extract_unique_local(
        cons,
        lambda s: (s[0] & OP_MASK) == PARTY_GET_SLOT and len(s) == 4 and s[3] == 25,
        f"{label_prefix}:elder",
        arg_index=0,
    )
    slot_var = extract_unique_local(
        cons,
        lambda s: (s[0] & OP_MASK) == TRY_FOR_RANGE and len(s) == 4 and s[2] == 10 and s[3] == 106,
        f"{label_prefix}:slot",
        arg_index=0,
    )
    return elder_var, slot_var


def render_lua_config(data: dict) -> str:
    lines: List[str] = [
        "return {",
        f'    source_version = "{data["source_version"]}",',
        "    symbols = {",
    ]
    for section in ("items", "troops", "parties", "scripts", "skills", "globals", "factions"):
        mapping: Dict[str, int] = data["symbols"][section]
        lines.append(f"        {section} = {{")
        for key, val in mapping.items():
            lines.append(f"            {key} = {val},")
        lines.append("        },")
    lines.append("    },")

    lines.append("    chest_exceptions = {")
    for p_name, t_name in data["chest_exceptions"].items():
        lines.append(f'        {p_name} = "{t_name}",')
    lines.append("    },")

    lines.append("    food_exempt_troops = {")
    for t_name in data["food_exempt_troops"]:
        lines.append(f'        "{t_name}",')
    lines.append("    },")
    lines.append("}")
    return "\n".join(lines) + "\n"


def extract_generated_data(ctx: PatchContext, source_version: str = "auto") -> dict:
    scenes_path = os.path.join(ctx.mod_dir, "scenes.txt")
    scenes_text = ctx.scenes.render() if ctx.scenes is not None else None
    raw_town_exc = extract_scene_chest_exceptions(
        scenes_path,
        ctx.syms.parties,
        ctx.syms.troops,
        "p_town_",
        "",
        scene_suffix="_castle",
        scenes_text=scenes_text,
    )
    raw_castle_exc = extract_scene_chest_exceptions(
        scenes_path,
        ctx.syms.parties,
        ctx.syms.troops,
        "",
        "p_castle_",
        scene_suffix="_interior",
        scenes_text=scenes_text,
    )
    merged_exc: Dict[int, int] = {}
    merged_exc.update(raw_town_exc)
    merged_exc.update(raw_castle_exc)

    chest_exceptions: Dict[str, str] = {}
    for p_idx, t_idx in sorted(merged_exc.items()):
        chest_exceptions[ctx.syms.party_names[p_idx]] = ctx.syms.troop_names[t_idx]

    st_map = locate_simple_triggers(ctx)
    food_exempt_troops = extract_food_exempt_troops(ctx, st_map["food_consume"][2])

    troop_keys = list(GEN_TROOPS)
    for t_name in chest_exceptions.values():
        if t_name not in troop_keys:
            troop_keys.append(t_name)
    for t_name in food_exempt_troops:
        if t_name not in troop_keys:
            troop_keys.append(t_name)

    party_keys = list(GEN_PARTIES)
    for p_name in chest_exceptions.keys():
        if p_name not in party_keys:
            party_keys.append(p_name)

    def _pick(table: Dict[str, int], keys: Sequence[str]) -> Dict[str, int]:
        return {k: table[k] for k in keys if k in table}

    return {
        "source_version": source_version,
        "symbols": {
            "items": _pick(ctx.syms.items, GEN_ITEMS),
            "troops": _pick(ctx.syms.troops, troop_keys),
            "parties": _pick(ctx.syms.parties, party_keys),
            "scripts": _pick(ctx.syms.scripts, GEN_SCRIPTS),
            "skills": _pick(ctx.syms.skills, GEN_SKILLS),
            "globals": _pick(ctx.syms.variables, GEN_GLOBALS),
            "factions": _pick(ctx.syms.factions, GEN_FACTIONS),
        },
        "chest_exceptions": chest_exceptions,
        "food_exempt_troops": food_exempt_troops,
    }


def extract_generated_config(mod_dir: str, source_version: str = "auto") -> str:
    """Offline extractor returning generated `lua/wse2_inv_pop/config_generated.lua` source."""
    ctx = PatchContext(mod_dir, dry_run=True)
    return render_lua_config(extract_generated_data(ctx, source_version=source_version))
