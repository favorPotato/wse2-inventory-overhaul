"""Automated unit tests for the mod-agnostic wse2_inv Lua core library.

Runs directly inside real LuaJIT 2.1 via lupa:
    uv run --with lupa python tests/test_lua_core.py
"""

from __future__ import annotations

import os
import re
import sys
import unittest
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from lupa import luajit21

REPO_ROOT = Path(__file__).resolve().parent.parent
LUA_ROOT = REPO_ROOT / "lua"
CORE_EN_CSV = LUA_ROOT / "wse2_inv" / "lang" / "en" / "core.csv"
CORE_CNS_CSV = LUA_ROOT / "wse2_inv" / "lang" / "cns" / "core.csv"

NUM_EQUIP_SLOTS = 10
ITEM_TYPE_HORSE = 1
ITEM_TYPE_GOODS = 11
ITEM_TYPE_BOOK = 20
ITP_MERCHANDISE = 0x00010000
ITP_FOOD = 0x00080000
ITP_CONSUMABLE = 0x02000000
IMOD_ROTTEN = 41

FORBIDDEN_MOD_TOKENS = [
    "pendor",
    "tacheng",
    "sarleon",
    "ravenstern",
    "dshar",
    "fierdsvain",
    "noldor",
    "quigfen",
    "harold",
    "derafsh",
    "azziz",
    "lethaldiran",
    "alistair",
    "rayne",
    "frederick",
    "roland",
    "boadice",
    "adonja",
    "darlion",
    "snake_stronghold",
    "old_ruins",
    "salt_mine",
    "raw_date_fruit",
    "workshop_id_placeholder",
]


def load_csv_bytes(raw: bytes) -> List[Tuple[str, str]]:
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    if not raw:
        return []
    text = raw.decode("utf-8")
    rows: List[Tuple[str, str]] = []
    for line in text.replace("\r\n", "\n").split("\n"):
        if not line or line.lstrip().startswith("#") or "|" not in line:
            continue
        k, v = line.split("|", 1)
        if not k:
            continue
        rows.append((k, v.replace("\\n", "\n")))
    return rows


def load_csv_raw(path: Path) -> Tuple[bytes, List[Tuple[str, str]]]:
    raw = path.read_bytes()
    text = raw.decode("utf-8")
    rows: List[Tuple[str, str]] = []
    for line in text.split("\r\n"):
        if not line:
            continue
        assert "|" in line, f"Malformed CSV line in {path}: {line!r}"
        k, v = line.split("|", 1)
        rows.append((k, v))
    return raw, rows


class MockWorld:
    """In-memory Warband + WSE2 mock implementing opcodes 4000..4012 and native game.op.*."""

    def __init__(self, lang: str = "en"):
        self.lang = lang
        self.csv: Dict[str, str] = {}
        self.virtual_csv_files: Dict[str, bytes] = {}
        self.configs: Dict[str, int] = {}
        self.items: Dict[int, Dict[str, Any]] = {}
        self.troops: Dict[int, Dict[str, Any]] = {}
        self.parties: Dict[int, Dict[str, Any]] = {}
        self.scripts: Dict[str, int] = {}
        self.script_handlers: Dict[int, Any] = {}
        self.hooks: Dict[int, Any] = {}
        self.locks: set[Tuple[int, int]] = set()
        self.regs: Dict[int, int] = {}
        self.sregs: Dict[int, str] = {}
        self.gvars: Dict[str, int] = {}
        self.current_hours: int = 1000
        self.window_open: bool = False
        self.left_title: str = ""
        self.left_ordered: Tuple[int, int] = (0, -1)
        self.status_bar: Tuple[Any, ...] = ("", 0, "", 0, "", 0)
        self.status_tooltip: Tuple[str, str, str, str] = ("", "", "", "")
        self.opened_chests: List[int] = []
        self.opened_trade_troops: List[int] = []
        self.merch_probs: Dict[int, int] = {}
        self.default_merch_prob: int = 100
        self.add_merch_calls: List[Tuple[Any, ...]] = []
        self.remove_items_calls: List[Tuple[int, int, int]] = []
        self.surplus_map: Dict[Tuple[int, int], int] = {}
        self.add_merch_hook = None
        self.water_parties: set[int] = set()
        self.fixed_point_multiplier: int = 100
        self.fixed_point_history: List[int] = []

        self.lua = luajit21.LuaRuntime(unpack_returned_tuples=True)
        # Add lua/ to package.path
        lua_path = str(LUA_ROOT).replace("\\", "/")
        self.lua.execute(f'package.path = "{lua_path}/?.lua;{lua_path}/?/init.lua;" .. package.path')
        self._install_globals()

    def add_item(
        self,
        item_id: int,
        *,
        itype: int = ITEM_TYPE_GOODS,
        props: int = 0,
        value: int = 100,
        store_value: Optional[int] = None,
        weight: int = 1000,
        max_ammo: int = 0,
        diff: int = 0,
        spd: int = 0,
        man: int = 0,
        chg: int = 0,
        food_bonus: int = 0,
        faction: int = -1,
    ):
        self.items[item_id] = {
            "type": itype,
            "props": props,
            "value": value,
            "store_value": value if store_value is None else store_value,
            "weight": weight,
            "max_ammo": max_ammo,
            "diff": diff,
            "spd": spd,
            "man": man,
            "chg": chg,
            "slots": {1: food_bonus} if food_bonus else {},
            "faction": faction,
        }

    def add_troop(
        self,
        troop_no: int,
        *,
        gold: int = 0,
        level: int = 1,
        hero: bool = False,
        wounded: bool = False,
        mounted: bool = False,
        skills: Optional[Dict[int, int]] = None,
        slots: Optional[Dict[int, int]] = None,
    ):
        self.troops[troop_no] = {
            "gold": gold,
            "level": level,
            "hero": hero,
            "wounded": wounded,
            "mounted": mounted,
            "skills": dict(skills or {}),
            "slots": dict(slots or {}),
            "equip": {},
            "inv": [],  # list of dict {item_id, imod, qty, ammo}
        }

    def set_inv_slot(self, troop_no: int, slot: int, item_id: int, qty: int = 1, imod: int = 0, ammo: int = 1):
        t = self.troops[troop_no]
        if slot < NUM_EQUIP_SLOTS:
            if item_id < 0 or qty <= 0:
                t["equip"].pop(slot, None)
            else:
                t["equip"][slot] = {"item_id": item_id, "imod": imod, "qty": 1, "ammo": ammo}
            return
        idx = slot - NUM_EQUIP_SLOTS
        while len(t["inv"]) <= idx:
            t["inv"].append({"item_id": -1, "imod": 0, "qty": 0, "ammo": 0})
        if item_id < 0 or qty <= 0:
            t["inv"][idx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
        else:
            t["inv"][idx] = {"item_id": item_id, "imod": imod, "qty": qty, "ammo": ammo}

    def inv_items(self, troop_no: int) -> List[Dict[str, Any]]:
        return [e for e in self.troops[troop_no]["inv"] if e["item_id"] >= 0 and e["qty"] > 0]

    def add_party(
        self,
        party_no: int,
        *,
        name: str = "",
        faction: int = 0,
        stacks: Optional[List[Tuple[int, int, int]]] = None,
        slots: Optional[Dict[int, int]] = None,
    ):
        self.parties[party_no] = {
            "name": name or f"Party_{party_no}",
            "faction": faction,
            "stacks": list(stacks or []),  # (troop_no, size, wounded)
            "slots": dict(slots or {}),
        }

    def _compact(self, troop_no: int):
        t = self.troops[troop_no]
        stacked = self.configs.get("stack_consumables_by_unit", 0) == 1 and self.configs.get("use_dynamic_inventory", 0) == 1
        merged: List[Dict[str, Any]] = []
        for e in t["inv"]:
            if e["item_id"] < 0 or e["qty"] <= 0:
                continue
            item = self.items.get(e["item_id"], {})
            is_cons = bool(item.get("props", 0) & ITP_CONSUMABLE)
            can_merge = stacked if is_cons else True
            found = None
            if can_merge:
                for m in merged:
                    if m["item_id"] == e["item_id"] and m["imod"] == e["imod"]:
                        found = m
                        break
            if found is not None:
                found["qty"] += e["qty"]
            else:
                merged.append(dict(e))
        merged.sort(key=lambda x: self.items.get(x["item_id"], {}).get("value", 0), reverse=True)
        t["inv"] = merged

    def _add_to_inv(self, troop_no: int, item_id: int, imod: int, qty: int, force_append: bool = False) -> int:
        if item_id < 0 or qty <= 0:
            return -1
        t = self.troops[troop_no]
        stacked = self.configs.get("stack_consumables_by_unit", 0) == 1 and self.configs.get("use_dynamic_inventory", 0) == 1
        item = self.items.get(item_id, {})
        is_cons = bool(item.get("props", 0) & ITP_CONSUMABLE)
        can_merge = (stacked if is_cons else True) and not force_append
        if can_merge:
            for idx, e in enumerate(t["inv"]):
                if e["item_id"] == item_id and e["imod"] == imod and e["qty"] > 0:
                    e["qty"] += qty
                    return NUM_EQUIP_SLOTS + idx
        t["inv"].append({"item_id": item_id, "imod": imod, "qty": qty, "ammo": item.get("max_ammo", 1)})
        return NUM_EQUIP_SLOTS + len(t["inv"]) - 1

    def _install_globals(self):
        w = self

        def load_csv(rel_path: str) -> Tuple[bool, int]:
            norm = rel_path.replace("\\", "/")
            if norm in w.virtual_csv_files:
                raw = w.virtual_csv_files[norm]
            else:
                p = REPO_ROOT / norm
                if not p.is_file():
                    return (False, 0)
                raw = p.read_bytes()
            rows = load_csv_bytes(raw)
            for k, v in rows:
                w.csv[k] = v
            return (True, len(rows))

        def load_locale_csv(dir_rel: str, filename: str) -> Tuple[bool, int]:
            base = dir_rel.replace("\\", "/").rstrip("/")
            total = 0
            loaded = False
            ok_en, cnt_en = load_csv(f"{base}/en/{filename}")
            if ok_en:
                loaded = True
                total += cnt_en
            if w.lang.lower() != "en":
                ok_loc, cnt_loc = load_csv(f"{base}/{w.lang}/{filename}")
                if ok_loc:
                    loaded = True
                    total += cnt_loc
            return (loaded, total)

        def clear_csv():
            w.csv.clear()

        def loc(key: str, fallback: str = "") -> str:
            return w.csv.get(key, fallback)

        def get_config(key: str, default_val: int = 0) -> int:
            return w.configs.get(key, default_val)

        def slot_get_qty(trp: int, slot: int) -> int:
            t = w.troops.get(trp)
            if not t or slot < 0:
                return 0
            if slot < NUM_EQUIP_SLOTS:
                return 1 if slot in t["equip"] else 0
            idx = slot - NUM_EQUIP_SLOTS
            if idx >= len(t["inv"]) or t["inv"][idx]["item_id"] < 0:
                return 0
            return t["inv"][idx]["qty"]

        def slot_set_qty(trp: int, slot: int, qty: int):
            t = w.troops.get(trp)
            if not t or slot < 0:
                return
            if slot < NUM_EQUIP_SLOTS:
                if qty <= 0:
                    t["equip"].pop(slot, None)
                return
            idx = slot - NUM_EQUIP_SLOTS
            if idx >= len(t["inv"]) or t["inv"][idx]["item_id"] < 0:
                return
            if qty <= 0:
                t["inv"][idx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
            else:
                t["inv"][idx]["qty"] = qty

        def slot_add_qty(trp: int, slot: int, delta: int) -> int:
            cur = slot_get_qty(trp, slot)
            if cur <= 0:
                return 0
            nxt = cur + delta
            if nxt <= 0:
                slot_set_qty(trp, slot, 0)
                return 0
            slot_set_qty(trp, slot, nxt)
            return nxt

        def move_slot_item(src_trp: int, src_slot: int, dst_trp: int, dst_slot: int, move_qty: int) -> int:
            st = w.troops.get(src_trp)
            dt = w.troops.get(dst_trp)
            if not st or not dt or src_slot < NUM_EQUIP_SLOTS:
                return -1
            sidx = src_slot - NUM_EQUIP_SLOTS
            if sidx >= len(st["inv"]) or st["inv"][sidx]["item_id"] < 0 or st["inv"][sidx]["qty"] <= 0:
                return -1
            src = dict(st["inv"][sidx])
            qty = src["qty"] if (move_qty <= 0 or move_qty >= src["qty"]) else move_qty
            if src_trp == dst_trp and src_slot == dst_slot:
                return dst_slot
            if dst_slot == -1:
                landed = w._add_to_inv(dst_trp, src["item_id"], src["imod"], qty, force_append=(w.left_ordered == (1, dst_trp)))
                if landed >= 0:
                    st["inv"][sidx]["qty"] -= qty
                    if st["inv"][sidx]["qty"] <= 0:
                        st["inv"][sidx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
                return landed
            if dst_slot >= NUM_EQUIP_SLOTS:
                didx = dst_slot - NUM_EQUIP_SLOTS
                while len(dt["inv"]) <= didx:
                    dt["inv"].append({"item_id": -1, "imod": 0, "qty": 0, "ammo": 0})
                dst = dt["inv"][didx]
                if dst["item_id"] < 0 or dst["qty"] <= 0:
                    dt["inv"][didx] = {"item_id": src["item_id"], "imod": src["imod"], "qty": qty, "ammo": src["ammo"]}
                    st["inv"][sidx]["qty"] -= qty
                    if st["inv"][sidx]["qty"] <= 0:
                        st["inv"][sidx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
                    return dst_slot
                if dst["item_id"] == src["item_id"] and dst["imod"] == src["imod"]:
                    dst["qty"] += qty
                    st["inv"][sidx]["qty"] -= qty
                    if st["inv"][sidx]["qty"] <= 0:
                        st["inv"][sidx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
                    return dst_slot
                if qty == src["qty"]:
                    dt["inv"][didx] = src
                    st["inv"][sidx] = dst
                    return dst_slot
            return -1

        def copy_inventory(dst_trp: int, src_trp: int, mode: int):
            dt = w.troops[dst_trp]
            st = w.troops[src_trp]
            snap = [dict(e) for e in st["inv"] if e["item_id"] >= 0 and e["qty"] > 0]
            if mode == 0:
                dt["inv"] = snap
                w._compact(dst_trp)
            elif mode == 1:
                for e in snap:
                    w._add_to_inv(dst_trp, e["item_id"], e["imod"], e["qty"])
            elif mode == 2:
                dt["equip"] = {k: dict(v) for k, v in st["equip"].items()}
                dt["inv"] = snap
                w._compact(dst_trp)

        def find_item_slot(trp: int, item_id: int, imod: int, start_slot: int = NUM_EQUIP_SLOTS) -> int:
            t = w.troops.get(trp)
            if not t:
                return -1
            start = max(NUM_EQUIP_SLOTS, start_slot)
            for idx in range(start - NUM_EQUIP_SLOTS, len(t["inv"])):
                e = t["inv"][idx]
                if e["item_id"] == item_id and e["qty"] > 0 and (imod < 0 or e["imod"] == imod):
                    return NUM_EQUIP_SLOTS + idx
            return -1

        wrap_fn = self.lua.eval("function(f) return function(...) return f(...) end end")

        def is_py_fn(v):
            return callable(v) and luajit21.lua_type(v) is None

        def lf(fn):
            return wrap_fn(fn)

        def lua_map_from(d):
            return self.lua.table_from({k: lf(v) if is_py_fn(v) else v for k, v in d.items()})

        inv_tbl = lua_map_from({
            "getLanguage": lambda: w.lang,
            "getNumItems": lambda: max(w.items.keys(), default=-1) + 1 if w.items else 0,
            "getConfig": get_config,
            "loadCsv": load_csv,
            "loadLocaleCsv": load_locale_csv,
            "clearCsv": clear_csv,
            "loc": loc,
            "isWindowOpen": lambda: w.window_open,
            "slotGetQuantity": slot_get_qty,
            "slotSetQuantity": slot_set_qty,
            "slotAddQuantity": slot_add_qty,
            "moveSlotItem": move_slot_item,
            "copyInventory": copy_inventory,
            "findItemSlot": find_item_slot,
            "openChest": lambda trp: w.opened_chests.append(trp),
            "setStatusBarText": lambda l="", lc=0, r="", rc=0, c="", cc=0: setattr(w, "status_bar", (l, lc, r, rc, c, cc)),
            "setLeftTitle": lambda txt: setattr(w, "left_title", txt),
            "isItemLocked": lambda iid, imod: 1 if (iid, imod) in w.locks else 0,
            "setLeftOrderedSlots": lambda en=1, trp=-1: setattr(w, "left_ordered", (1 if en else 0, trp if en else -1)),
            "setStatusBarTooltip": lambda s1="", s2="", s3="", s4="": setattr(w, "status_tooltip", (s1, s2, s3, s4)),
            "callbacks": self.lua.table(),
            "handlers": self.lua.table(),
        })

        def _item(iid: int) -> Dict[str, Any]:
            return w.items.get(iid, {})

        def _party(pno: int) -> Dict[str, Any]:
            return w.parties.get(pno, {"slots": {}, "stacks": [], "faction": 0, "name": ""})

        def _troop(tno: int) -> Dict[str, Any]:
            return w.troops.get(tno, {"slots": {}, "inv": [], "equip": {}, "gold": 0, "skills": {}, "level": 0})

        def _op_add_merch(trp: int, itype: int, count: int):
            w.add_merch_calls.append(("global", trp, itype, count))
            if w.add_merch_hook:
                w.add_merch_hook("global", trp, -1, itype, count)

        def _op_add_merch_fac(trp: int, fac: int, itype: int, count: int):
            w.add_merch_calls.append(("faction", trp, fac, itype, count))
            if w.add_merch_hook:
                w.add_merch_hook("faction", trp, fac, itype, count)

        def _op_remove_items(trp: int, iid: int, count: int):
            w.remove_items_calls.append((trp, iid, count))
            rem = count
            t = _troop(trp)
            for idx, e in enumerate(t["inv"]):
                if rem <= 0:
                    break
                if e["item_id"] == iid and e["qty"] > 0:
                    take = min(e["qty"], rem)
                    e["qty"] -= take
                    rem -= take
                    if e["qty"] <= 0:
                        t["inv"][idx] = {"item_id": -1, "imod": 0, "qty": 0, "ammo": 0}
            w.regs[0] = (count - rem) * _item(iid).get("value", 0)

        def _op_kind_count(iid: int, trp: int) -> int:
            t = _troop(trp)
            cnt = sum(e["qty"] for e in t["inv"] if e["item_id"] == iid and e["qty"] > 0)
            cnt += sum(1 for e in t["equip"].values() if e["item_id"] == iid)
            return cnt

        def _op_call_script(no: int, *args):
            fn = w.script_handlers.get(no)
            if fn:
                return fn(*args)
            return True

        def _op_make_default_trap():
            raise AssertionError("game.op.make_default() must NEVER be called!")

        def _op_set_fp(m: int):
            w.fixed_point_multiplier = m
            w.fixed_point_history.append(m)

        ops = lua_map_from({
            "make_default": _op_make_default_trap,
            "call_script": _op_call_script,
            "set_fixed_point_multiplier": _op_set_fp,
            "store_current_hours": lambda: w.current_hours,
            "store_character_level": lambda trp: _troop(trp).get("level", 1),
            "store_skill_level": lambda skl, trp: _troop(trp).get("skills", {}).get(skl, 0),
            "store_item_value": lambda iid: _item(iid).get("store_value", 0),
            "item_get_value": lambda iid: _item(iid).get("value", 0),
            "item_get_type": lambda iid: _item(iid).get("type", -1),
            "item_get_weight": lambda iid: _item(iid).get("weight", 0),
            "item_get_max_ammo": lambda iid: _item(iid).get("max_ammo", 0),
            "item_get_difficulty": lambda iid: _item(iid).get("diff", 0),
            "item_get_horse_speed": lambda iid: _item(iid).get("spd", 0),
            "item_get_horse_maneuver": lambda iid: _item(iid).get("man", 0),
            "item_get_horse_charge_damage": lambda iid: _item(iid).get("chg", 0),
            "item_has_property": lambda iid, flag: bool(_item(iid).get("props", 0) & flag),
            "item_get_slot": lambda iid, slot: _item(iid).get("slots", {}).get(slot, 0),
            "item_set_slot": lambda iid, slot, val: _item(iid).setdefault("slots", {}).__setitem__(slot, val),
            "party_get_slot": lambda pno, slot: _party(pno)["slots"].get(slot, 0),
            "party_set_slot": lambda pno, slot, val: _party(pno)["slots"].__setitem__(slot, val),
            "party_get_num_companions": lambda pno: sum(sz for _, sz, _ in _party(pno)["stacks"]),
            "party_get_num_companion_stacks": lambda pno: len(_party(pno)["stacks"]),
            "party_stack_get_troop_id": lambda pno, si: _party(pno)["stacks"][si][0],
            "party_stack_get_size": lambda pno, si: _party(pno)["stacks"][si][1],
            "party_stack_get_num_wounded": lambda pno, si: _party(pno)["stacks"][si][2],
            "store_faction_of_party": lambda pno: _party(pno)["faction"],
            "str_store_party_name": lambda sidx, pno: w.sregs.__setitem__(sidx, _party(pno)["name"]),
            "troop_is_hero": lambda trp: _troop(trp).get("hero", False),
            "troop_is_wounded": lambda trp: _troop(trp).get("wounded", False),
            "troop_is_mounted": lambda trp: _troop(trp).get("mounted", False),
            "troop_get_slot": lambda trp, slot: _troop(trp)["slots"].get(slot, 0),
            "troop_set_slot": lambda trp, slot, val: _troop(trp)["slots"].__setitem__(slot, val),
            "troop_get_inventory_capacity": lambda trp: NUM_EQUIP_SLOTS + max(90, len(_troop(trp)["inv"]) + 16),
            "troop_get_inventory_slot": lambda trp, slot: (
                _troop(trp)["equip"].get(slot, {}).get("item_id", -1)
                if slot < NUM_EQUIP_SLOTS
                else (
                    _troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["item_id"]
                    if (slot - NUM_EQUIP_SLOTS) < len(_troop(trp)["inv"])
                    else -1
                )
            ),
            "troop_get_inventory_slot_modifier": lambda trp, slot: (
                _troop(trp)["equip"].get(slot, {}).get("imod", 0)
                if slot < NUM_EQUIP_SLOTS
                else (
                    _troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["imod"]
                    if (slot - NUM_EQUIP_SLOTS) < len(_troop(trp)["inv"])
                    else 0
                )
            ),
            "troop_set_inventory_slot": lambda trp, slot, iid: w.set_inv_slot(trp, slot, iid, 1),
            "troop_inventory_slot_get_item_amount": lambda trp, slot: (
                1 if (slot >= NUM_EQUIP_SLOTS and (slot - NUM_EQUIP_SLOTS) < len(_troop(trp)["inv"])
                      and _troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["item_id"] >= 0
                      and w.configs.get("stack_consumables_by_unit", 0) == 1
                      and bool(_item(_troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["item_id"]).get("props", 0) & ITP_CONSUMABLE))
                else (
                    _troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["ammo"]
                    if (slot >= NUM_EQUIP_SLOTS and (slot - NUM_EQUIP_SLOTS) < len(_troop(trp)["inv"])
                        and _troop(trp)["inv"][slot - NUM_EQUIP_SLOTS]["item_id"] >= 0)
                    else 0
                )
            ),
            "troop_clear_inventory": lambda trp: _troop(trp)["inv"].clear(),
            "troop_sort_inventory": lambda trp: w._compact(trp),
            "troop_add_merchandise": _op_add_merch,
            "troop_add_merchandise_with_faction": _op_add_merch_fac,
            "reset_item_probabilities": lambda val: (w.merch_probs.clear(), setattr(w, "default_merch_prob", val)),
            "set_item_probability_in_merchandise": lambda iid, val: w.merch_probs.__setitem__(iid, val),
            "store_troop_gold": lambda trp: _troop(trp)["gold"],
            "troop_add_gold": lambda trp, amt: _troop(trp).__setitem__("gold", _troop(trp)["gold"] + amt),
            "troop_remove_gold": lambda trp, amt: _troop(trp).__setitem__("gold", _troop(trp)["gold"] - amt),
            "troop_remove_items": _op_remove_items,
            "store_item_kind_count": _op_kind_count,
            "change_screen_trade": lambda trp: w.opened_trade_troops.append(trp),
        })

        # reg / sreg / gvar metatable bridges
        reg_tbl = self.lua.eval("""
            function(get_fn, set_fn)
                return setmetatable({}, {
                    __index = function(_, k) return get_fn(k) end,
                    __newindex = function(_, k, v) set_fn(k, v) end,
                })
            end
        """)

        game_tbl = lua_map_from({
            "op": ops,
            "reg": reg_tbl(lambda k: w.regs.get(k, 0), lambda k, v: w.regs.__setitem__(k, v)),
            "sreg": reg_tbl(lambda k: w.sregs.get(k, ""), lambda k, v: w.sregs.__setitem__(k, v)),
            "gvar": reg_tbl(lambda k: w.gvars.get(k, 0), lambda k, v: w.gvars.__setitem__(k, v)),
            "getScriptNo": lambda name: w.scripts.get(name, -1),
            "hookScript": lambda no, fn: w.hooks.__setitem__(no, fn) if fn is not None else w.hooks.pop(no, None),
            "getNumItems": lambda: max(w.items.keys(), default=-1) + 1 if w.items else 0,
        })

        self.inv_tbl = inv_tbl
        self.game_tbl = game_tbl
        self.lua.globals().wse2_inv = inv_tbl
        self.lua.globals().game = game_tbl

    def _to_lua(self, obj):
        if callable(obj) and luajit21.lua_type(obj) is None:
            return self.lua.eval("function(f) return function(...) return f(...) end end")(obj)
        if isinstance(obj, dict):
            return self.lua.table_from({k: self._to_lua(v) for k, v in obj.items()})
        if isinstance(obj, list):
            return self.lua.table_from([self._to_lua(v) for v in obj])
        return obj

    def setup_core(self, mod_config: Optional[Dict[str, Any]] = None):
        core = self.lua.require("wse2_inv.init")
        cfg_lua = self._to_lua(mod_config or {})
        core.setup(cfg_lua)
        return core

    def call_handler(self, name: str, *args):
        h = self.inv_tbl.handlers[name]
        assert h is not None, f"Missing handler: {name}"
        return h(*args)


def base_mod_config(lua, **extra) -> Dict[str, Any]:
    cfg: Dict[str, Any] = {
        "player_troop": 0,
        "temp_troop": 90,
        "main_party": 0,
        "skill_inventory_management": 10,
        "companions": {
            "ranges": [[10, 20], [30, 35]],
            "level_locks": [[25, [12, 13]]],
            "story_locks": [{"global": "g_story_lock", "value": 1, "troops": [14]}],
        },
        "chest": {
            "towns_begin": 100,
            "towns_end": 105,
            "town_chest_begin": 200,
            "castles_begin": 110,
            "castles_end": 115,
            "castle_chest_begin": 210,
            "exceptions": {102: 299},
            "household_troop": 250,
            "owner_slot": 7,
            "current_town_global": "current_town",
            "player_court_global": "g_player_court",
            "spouse_slot": 30,
            "spouse_center_slot": 12,
            "spouse_state_slot": 10,
        },
        "food": {
            "staple_begin": 20,
            "staple_end": 30,
            "extra_items": [35],
            "baggage_train_item": 30,
            "slot_item_food_bonus": 1,
            "food_morale_mul": 3,
            "interval_hours": 12,
        },
        "economy": {
            "trade_goods_begin": 10,
            "trade_goods_end": 30,
            "towns_begin": 100,
            "towns_end": 105,
            "villages_begin": 120,
            "villages_end": 125,
            "slot_party_prosperity": 50,
            "slot_party_besieged_by": 54,
            "slot_village_state": 35,
            "slot_village_infested": 39,
            "slot_center_original_faction": 61,
            "slot_town_weaponsmith": 21,
            "slot_town_armorer": 22,
            "slot_town_goods_merchant": 23,
            "slot_town_horse_merchant": 24,
            "slot_village_elder": 25,
        },
        "slot_troop_goods_clean_hour": 5400,
        "bazaar": {
            "staging_troop": 95,
            "current_town_global": "current_town",
        },
    }
    cfg.update(extra)
    return cfg


class TestCsvAndHygiene(unittest.TestCase):
    def test_csv_format_parity_and_cns_spacing(self):
        en_raw, en_rows = load_csv_raw(CORE_EN_CSV)
        cns_raw, cns_rows = load_csv_raw(CORE_CNS_CSV)

        # UTF-8 without BOM
        self.assertFalse(en_raw.startswith(b"\xef\xbb\xbf"), "en/core.csv has BOM")
        self.assertFalse(cns_raw.startswith(b"\xef\xbb\xbf"), "cns/core.csv has BOM")

        # Strict CRLF line endings
        for name, raw in (("en/core.csv", en_raw), ("cns/core.csv", cns_raw)):
            stripped = raw.replace(b"\r\n", b"")
            self.assertNotIn(b"\n", stripped, f"{name} contains bare LF")
            self.assertNotIn(b"\r", stripped, f"{name} contains bare CR")
            self.assertTrue(raw.endswith(b"\r\n"), f"{name} must end with CRLF")

        # Exact key set and order parity
        en_keys = [k for k, _ in en_rows]
        cns_keys = [k for k, _ in cns_rows]
        self.assertEqual(en_keys, cns_keys)
        self.assertEqual(len(en_keys), len(set(en_keys)), "Duplicate CSV keys")
        self.assertGreaterEqual(len(en_keys), 25)

        # Exact placeholder parity + strict CNS spacing validation
        w = MockWorld("cns")
        text_mod = w.lua.require("wse2_inv.text")
        ph_re = re.compile(r"\{([A-Za-z0-9_]+)\}")
        for (ek, ev), (ck, cv) in zip(en_rows, cns_rows):
            self.assertEqual(
                sorted(set(ph_re.findall(ev))),
                sorted(set(ph_re.findall(cv))),
                f"Placeholder mismatch for key {ek}",
            )
            res = text_mod.validate_cns_spacing(cv)
            if isinstance(res, tuple):
                ok, err = res
            else:
                ok, err = bool(res), ""
            self.assertTrue(ok, f"CNS spacing error in {ck}: {err} | {cv!r}")

        self.assertTrue(text_mod.load_core()[0])
        ok_mod, cnt_mod = text_mod.load_mod_csv("virtual_mod/lang", "mod.csv")
        self.assertFalse(ok_mod)
        self.assertEqual(cnt_mod, 0)

        # Fix 6: Empty (0-byte) and BOM-only CSV files return (true, 0) without error
        w.virtual_csv_files["empty.csv"] = b""
        w.virtual_csv_files["bom_only.csv"] = b"\xef\xbb\xbf"
        w.virtual_csv_files["virtual_mod/lang/en/mod.csv"] = b""
        self.assertEqual(w.inv_tbl.loadCsv("empty.csv"), (True, 0))
        self.assertEqual(w.inv_tbl.loadCsv("bom_only.csv"), (True, 0))
        self.assertEqual(w.inv_tbl.loadCsv("does_not_exist.csv"), (False, 0))
        self.assertEqual(text_mod.load_mod_csv("virtual_mod/lang", "mod.csv"), (True, 0))

    def test_mod_agnostic_and_no_forbidden_patterns(self):
        # Check no forbidden mod tokens across all of lua/ (including msfiles/)
        han_re = re.compile(r"[\u4e00-\u9fff]")
        for path in sorted(LUA_ROOT.rglob("*")):
            if not path.is_file():
                continue
            content = path.read_text(encoding="utf-8")
            low = content.lower()
            for tok in FORBIDDEN_MOD_TOKENS:
                self.assertNotIn(tok, low, f"Mod-specific token '{tok}' leaked into {path}")
            if path.suffix == ".lua":
                self.assertNotIn("io.open", content, f"Forbidden io.open in {path}")
                self.assertNotIn("make_default()", content, f"Forbidden make_default() in {path}")
                self.assertIsNone(han_re.search(content), f"Hardcoded Han UI text found in {path}")

    def test_header_operations_wse2_format_and_coverage(self):
        hdr_path = LUA_ROOT / "msfiles" / "header_operations.py"
        self.assertTrue(hdr_path.exists(), f"Missing {hdr_path}")
        raw = hdr_path.read_bytes()
        self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), "header_operations.py must not have BOM")
        self.assertNotIn(b"\r", raw, "header_operations.py must use LF line endings for WSE2 loadOperations")
        text = raw.decode("utf-8")

        # Mirror WSE2 WSELuaManager::loadOperations line preprocessing & regexes
        re_num = re.compile(r"^(\w+)=((0x[\da-fA-F]+)|(\d+)).*$")
        re_alias = re.compile(r"^(\w+)=(\w+).*$")
        re_or = re.compile(r"^(\w+)=(\w+)\|(\w+).*$")
        re_list = re.compile(r"^(\w+)(\+)?=\[.*$")

        ops: Dict[str, int] = {}
        lists: Dict[str, List[str]] = {}
        in_list: Optional[str] = None
        list_buf: List[str] = []

        for lineno, orig_line in enumerate(text.splitlines(), 1):
            line = orig_line.replace(" ", "").replace("\t", "")
            hash_pos = line.find("#")
            if hash_pos >= 0:
                line = line[:hash_pos]
            if not line:
                continue
            if in_list is not None:
                if "]" in line:
                    before = line.split("]", 1)[0]
                    list_buf.append(before)
                    entries = [tok for tok in "".join(list_buf).split(",") if tok]
                    for tok in entries:
                        self.assertIn(tok, ops, f"line {lineno}: list '{in_list}' references undefined op '{tok}'")
                    lists[in_list].extend(entries)
                    in_list = None
                    list_buf = []
                else:
                    list_buf.append(line)
                continue
            m = re_num.match(line)
            if m:
                ops[m.group(1)] = int(m.group(2), 0)
                continue
            m = re_list.match(line)
            if m:
                lname = m.group(1)
                is_ext = m.group(2) == "+"
                if is_ext:
                    self.assertIn(lname, lists, f"line {lineno}: extending undefined list '{lname}'")
                else:
                    lists.setdefault(lname, [])
                after = line.split("[", 1)[1]
                if "]" in after:
                    body = after.split("]", 1)[0]
                    entries = [tok for tok in body.split(",") if tok]
                    for tok in entries:
                        self.assertIn(tok, ops, f"line {lineno}: list '{lname}' references undefined op '{tok}'")
                    lists[lname].extend(entries)
                else:
                    in_list = lname
                    list_buf = [after]
                continue
            m = re_or.match(line)
            if m:
                ops[m.group(1)] = ops[m.group(2)] | ops[m.group(3)]
                continue
            m = re_alias.match(line)
            if m:
                ops[m.group(1)] = ops[m.group(2)]
                continue
            self.fail(f"line {lineno}: WSE2 loadOperations cannot parse line: {orig_line!r}")

        self.assertIsNone(in_list, f"Unclosed list '{in_list}' in header_operations.py")

        lhs = set(lists.get("lhs_operations", []))
        cf = set(lists.get("can_fail_operations", []))

        # Every env.op(...) in lua/wse2_inv/*.lua (and example mod lua if present) must exist
        scan_dirs = [LUA_ROOT / "wse2_inv"]
        example_lua = REPO_ROOT / "integrations" / "examples" / "pop_tacheng" / "lua"
        if example_lua.exists():
            scan_dirs.append(example_lua)
        op_re = re.compile(r'env\.op\(\s*"([^"]+)"')
        used_ops: set[str] = set()
        for d in scan_dirs:
            for p in d.rglob("*.lua"):
                for m in op_re.finditer(p.read_text(encoding="utf-8")):
                    used_ops.add(m.group(1))
        self.assertGreaterEqual(len(used_ops), 40)
        for op_name in sorted(used_ops):
            self.assertIn(op_name, ops, f"env.op('{op_name}') missing from header_operations.py")

        # Verify exact critical opcodes and LHS / can_fail classification
        expected_lhs = {
            "store_current_hours": 2270,
            "party_get_skill_level": 1685,
            "troop_inventory_slot_get_item_amount": 1537,
            "item_get_weight": 2700,
            "item_get_value": 2701,
            "item_get_difficulty": 2702,
            "item_get_max_ammo": 2710,
            "item_get_horse_speed": 2714,
            "item_get_horse_maneuver": 2715,
            "item_get_horse_charge_damage": 2722,
            "troop_inventory_slot_get_quantity": 4000,
            "troop_find_item_slot": 4005,
            "wse_inv_get_config": 4009,
            "wse_inv_is_item_locked": 4010,
        }
        for name, code in expected_lhs.items():
            self.assertEqual(ops.get(name), code, f"Wrong opcode for {name}")
            self.assertIn(name, lhs, f"{name} must be in lhs_operations")
            self.assertNotIn(name, cf, f"{name} must not be in can_fail_operations")

        expected_cf = {
            "troop_is_mounted": 152,
            "troop_is_hero": 1507,
            "troop_is_wounded": 1508,
            "item_has_property": 2723,
            "item_has_capability": 2724,
            "item_has_modifier": 2725,
            "item_has_faction": 2726,
            "wse_inv_lua_call": 4013,
        }
        for name, code in expected_cf.items():
            self.assertEqual(ops.get(name), code, f"Wrong opcode for {name}")
            self.assertIn(name, cf, f"{name} must be in can_fail_operations")
            self.assertNotIn(name, lhs, f"{name} must not be in lhs_operations")

        # Verify all 2700..2726 and 4000..4013 are present
        op_codes = set(ops.values())
        for code in list(range(2700, 2727)) + list(range(4000, 4014)):
            self.assertIn(code, op_codes, f"Opcode {code} missing from header_operations.py")

    def test_env_gvar_pcall_protection(self):
        w = MockWorld("en")
        env = w.lua.require("wse2_inv.env")
        w.lua.execute("""
            game.gvar = setmetatable({ known = 42 }, {
                __index = function(_, k) error("missing global: " .. tostring(k)) end,
                __newindex = function(_, k, _) error("readonly/missing global: " .. tostring(k)) end,
            })
        """)
        self.assertEqual(env.gvar("known"), 42)
        self.assertIsNone(env.gvar("does_not_exist"))
        self.assertIs(env.gvar("does_not_exist", 7), False)

    def test_env_build_set_and_shared_usage(self):
        w = MockWorld("en")
        env = w.lua.require("wse2_inv.env")

        # Direct env.build_set checks: nil/non-table, array list, boolean map, mixed
        s_nil = env.build_set(None)
        self.assertEqual(len(dict(s_nil)), 0)
        s_str = env.build_set("invalid")
        self.assertEqual(len(dict(s_str)), 0)
        s_arr = env.build_set(w.lua.eval("{ 10, 20, 30 }"))
        self.assertTrue(s_arr[10])
        self.assertTrue(s_arr[20])
        self.assertTrue(s_arr[30])
        self.assertIsNone(s_arr[99])
        s_map = env.build_set(w.lua.eval("{ [35] = true, [40] = false, 45 }"))
        self.assertTrue(s_map[35])
        self.assertIsNone(s_map[40])
        self.assertTrue(s_map[45])

        # Shared usage across compat, economy, food, consumables via set-style extra_items
        w.configs.update({"use_dynamic_inventory": 1, "stack_consumables_by_unit": 0})
        w.add_item(1, itype=2, value=200)
        w.add_item(35, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE, value=100, food_bonus=2)
        w.add_troop(0)
        w.add_party(0)
        w.set_inv_slot(0, 10, 1, qty=1)
        w.set_inv_slot(0, 11, 35, qty=1)
        w.scripts = {"sort_food": 3}

        core = w.setup_core(base_mod_config(
            w.lua,
            food={
                "staple_begin": 20,
                "staple_end": 30,
                "extra_items": w.lua.eval("{ [35] = true }"),
                "baggage_train_item": 30,
            },
        ))
        self.assertTrue(core.food.is_edible(35, True))
        self.assertIs(w.call_handler("econ_sell_price", 35, 0, 100, 3), False)
        self.assertFalse(w.hooks[w.scripts["sort_food"]](0))
        self.assertEqual(w.troops[0]["inv"][0]["item_id"], 35)
        w.configs["stack_consumables_by_unit"] = 1
        w.set_inv_slot(0, 10, 35, qty=3)
        self.assertEqual(core.consumables.consume_food_round_robin(2), 0)
        self.assertEqual(w.troops[0]["inv"][0]["qty"], 1)


class TestConfigAndLifecycle(unittest.TestCase):
    def test_config_schema_51_keys_and_clamping(self):
        w = MockWorld("en")
        cfg = w.lua.require("wse2_inv.config_schema")
        keys = list(cfg.list_keys().values())
        self.assertEqual(len(keys), 51, f"Expected 51 config keys (6 built-in + 45 custom), got {len(keys)}")

        cfg.configure(w.lua.table_from({"prosperity_max": 400}))
        self.assertEqual(cfg.get("inv_shop_prosperity_max"), 400)
        self.assertEqual(cfg.get("prosperity_max"), 400)

        w.configs["inv_shop_prosperity_max"] = 250
        self.assertEqual(cfg.get("inv_shop_prosperity_max"), 250)

        w.configs["disable_inventory_speed_penalty"] = 9
        self.assertEqual(cfg.get("disable_inventory_speed_penalty"), 2)

        w.configs["inv_overweight_penalty_max_pct"] = 999
        self.assertEqual(cfg.get("inv_overweight_penalty_max_pct"), 90)

        w.configs["use_dynamic_inventory"] = 1
        w.configs["use_list_inventory"] = 0
        self.assertTrue(cfg.is_list())
        self.assertTrue(cfg.is_dynamic())
        self.assertFalse(cfg.is_unit_stacked())
        w.configs["stack_consumables_by_unit"] = 1
        self.assertTrue(cfg.is_unit_stacked())

    def test_on_game_load_chaining_and_state_reset(self):
        w = MockWorld("en")
        w.configs["use_dynamic_inventory"] = 1
        prior_calls = []
        w.game_tbl.OnGameLoad = w._to_lua(lambda: prior_calls.append("prior"))
        save_calls = []
        w.game_tbl.OnSave = w._to_lua(lambda: save_calls.append("prior_save"))

        w.add_troop(0)
        w.add_party(0)
        w.add_item(0, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=1, spd=35, man=35, chg=10)
        core = w.setup_core(base_mod_config(
            w.lua,
            on_save=lambda: save_calls.append("mod_save"),
        ))

        # Handler keys must be strictly lowercase snake_case
        for k in w.inv_tbl.handlers.keys():
            self.assertRegex(k, r"^[a-z][a-z0-9_]*$", f"Bad handler key: {k}")

        # Populate caches
        core.mobility.ensure_horse_classes()
        core.mobility.calc_carry_and_speed(100)
        core.food.calc_food_status()
        core.queues.configure(w._to_lua({
            "temp_troop": 90,
            "queues": {"defs": {"q1": {"title_pending_fallback": "Q"}}},
        }))
        w.configs["use_list_inventory"] = 1
        core.queues.arm_pending("q1")
        self.assertIsNotNone(core.queues.get_active_ctx())

        # Fire OnGameLoad -> prior hook preserved + all caches cleared
        w.game_tbl.OnGameLoad()
        self.assertEqual(prior_calls, ["prior"])
        self.assertIsNone(core.queues.get_active_ctx())
        self.assertEqual(len(dict(core.mobility.get_cache())), 0)
        self.assertEqual(len(dict(core.food.get_cache())), 0)
        self.assertIsNone(core.bazaar.get_state())

        # Fire OnSave -> chained
        w.game_tbl.OnSave()
        self.assertEqual(save_calls, ["prior_save", "mod_save"])

    def test_chain_event_with_wse2_index_metatable_and_fault_isolation(self):
        w = MockWorld("en")
        env = w.lua.require("wse2_inv.env")

        logs = []
        w.lua.globals()._print = w._to_lua(lambda msg: logs.append(str(msg)))

        # WSE2-style game table: any missing key synthesizes a stub that errors when invoked
        make_wse2_game = w.lua.eval("""
            function()
                return setmetatable({}, {
                    __index = function(_, k)
                        return function()
                            error("undefined module system operation: '" .. tostring(k) .. "'")
                        end
                    end,
                })
            end
        """)

        # 1. First-time OnGameLoad registration must not capture the synthetic __index stub
        g1 = make_wse2_game()
        inv_empty = w.lua.table()
        env.set_mock(inv_empty, g1)
        calls1 = []
        self.assertTrue(env.chain_event("OnGameLoad", w._to_lua(lambda: calls1.append("reset"))))
        g1.OnGameLoad()
        self.assertEqual(calls1, ["reset"])
        self.assertEqual(logs, [])

        # Missing getNumItems on both inv and game must return 0 instead of firing __index stub
        self.assertEqual(env.get_num_items(), 0)

        # 2. Existing rawset OnGameLoad runs before the new callback in order
        g2 = make_wse2_game()
        env.set_mock(inv_empty, g2)
        calls2 = []
        w.lua.eval("function(t, f) rawset(t, 'OnGameLoad', f) end")(
            g2,
            w._to_lua(lambda: calls2.append("prev")),
        )
        self.assertTrue(env.chain_event("OnGameLoad", w._to_lua(lambda: calls2.append("next"))))
        g2.OnGameLoad()
        self.assertEqual(calls2, ["prev", "next"])
        self.assertEqual(logs, [])

        # 3. Error thrown by existing rawset OnGameLoad must not block the new callback
        g3 = make_wse2_game()
        env.set_mock(inv_empty, g3)
        calls3 = []
        prev_err = w.lua.eval("function() error('external mod boom') end")
        w.lua.eval("function(t, f) rawset(t, 'OnGameLoad', f) end")(g3, prev_err)
        self.assertTrue(env.chain_event("OnGameLoad", w._to_lua(lambda: calls3.append("after_err"))))
        g3.OnGameLoad()
        self.assertEqual(calls3, ["after_err"])
        self.assertEqual(len(logs), 1)
        self.assertIn("external mod boom", logs[0])


class TestMobilityAndFood(unittest.TestCase):
    def _build_world(self, lang: str = "en"):
        w = MockWorld(lang)
        w.configs.update({
            "use_dynamic_inventory": 1,
            "stack_consumables_by_unit": 1,
            "disable_inventory_speed_penalty": 2,
        })
        # Horses: 0=pack(diff1,35,35,10,merch), 1=light(diff1,42,40,12,merch), 2=light(diff2,40,40,18,merch), 3=war(diff4,40,40,30,merch)
        w.add_item(0, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=1, spd=35, man=35, chg=10)
        w.add_item(1, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=1, spd=42, man=40, chg=12)
        w.add_item(2, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=2, spd=40, man=40, chg=18)
        w.add_item(3, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=4, spd=40, man=40, chg=30)
        # Non-horse cargo: 10=iron (10kg/unit), 20=grain (consumable food, 50 units, 30kg/pack)
        w.add_item(10, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE, value=200, weight=10000)
        w.add_item(20, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_FOOD | ITP_CONSUMABLE, value=50, weight=30000, max_ammo=50, food_bonus=2)
        w.add_item(21, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_FOOD | ITP_CONSUMABLE, value=60, weight=20000, max_ammo=50, food_bonus=4)
        w.add_item(35, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_CONSUMABLE, value=100, weight=10000, max_ammo=25, food_bonus=3)

        # Party: player(hero, inv=4), companion(hero, wounded, inv=10), deputy(hero, inv=2), 10 footmen
        w.add_troop(0, hero=True, skills={10: 4})
        w.add_troop(10, hero=True, wounded=True, skills={10: 10})
        w.add_troop(11, hero=True, skills={10: 2})
        w.add_troop(50, hero=False, mounted=False)
        w.add_party(0, name="PlayerParty", stacks=[(0, 1, 0), (10, 1, 0), (11, 1, 0), (50, 10, 2)])
        return w

    def test_horse_classifier_and_fallback(self):
        w = self._build_world()
        core = w.setup_core(base_mod_config(w.lua))
        self.assertEqual(core.mobility.get_horse_class(0), 1)
        self.assertEqual(core.mobility.get_horse_class(1), 2)
        self.assertEqual(core.mobility.get_horse_class(2), 2)
        self.assertEqual(core.mobility.get_horse_class(3), 3)
        self.assertEqual(core.mobility.get_horse_class(10), 0)

        # Horse extra tooltips
        ok, col, txt = w.call_handler("horse_extra_text", 0, 5)
        self.assertTrue(ok)
        self.assertEqual(col, 0xCC9944)
        self.assertIn("Pack Animal", txt)

        ok2, col2, txt2 = w.call_handler("horse_extra_text", 3, 5)
        self.assertTrue(ok2)
        self.assertEqual(col2, 0x77CC77)
        self.assertIn("Riding Mount", txt2)

        # Fallback when no diff-1 merch horses exist
        w2 = MockWorld("en")
        w2.configs["use_dynamic_inventory"] = 1
        w2.add_item(0, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=2, spd=34, man=32, chg=8)
        w2.add_item(1, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=2, spd=42, man=40, chg=14)
        w2.add_item(2, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=4, spd=40, man=40, chg=28)
        core2 = w2.setup_core(base_mod_config(w2.lua))
        self.assertEqual(core2.mobility.get_horse_class(0), 1)
        self.assertEqual(core2.mobility.get_horse_class(1), 2)
        self.assertEqual(core2.mobility.get_horse_class(2), 3)

        # OnGameLoad resets cache so updated stats reclassify
        w2.items[0]["spd"] = 45
        w2.game_tbl.OnGameLoad()
        self.assertEqual(core2.mobility.get_horse_class(0), 2)

    def test_capacity_formulas_herd_overweight_and_water(self):
        w = self._build_world()
        core = w.setup_core(base_mod_config(
            w.lua,
            is_party_on_water=lambda pno: pno in w.water_parties,
        ))
        w.set_inv_slot(0, 10, 0, qty=2)   # 2 pack horses (+200 cap)
        w.set_inv_slot(0, 11, 1, qty=4)   # 4 light mounts (+100 cap)
        w.set_inv_slot(0, 12, 20, qty=25) # 25/50 grain => weight = 15000 (15kg)

        # Formula B (default): total_troops=13, base_cap = 260 + 200 + 100 = 560
        # best_skl=4, other_skl=2 (wounded troop 10 ignored!)
        # skl_flat = 4*40 + 2*25 = 210, skl_pct_x10 = 4*50 + 2*15 = 230 (23.0%)
        # capacity = (560 + 210) * 1230 // 1000 = 947
        mult, cache = core.mobility.calc_carry_and_speed(100)
        self.assertEqual(w.fixed_point_multiplier, 100)
        self.assertEqual(w.fixed_point_history[-2:], [1000, 100])
        self.assertEqual(cache["capacity"], 947)
        self.assertEqual(cache["weight_int"], 15)
        self.assertEqual(cache["mounted_foot"], 4)
        self.assertEqual(cache["foot_bonus_pct"], 6) # 4*10*2//13 = 6
        self.assertEqual(mult, 106)

        # Even if an error occurs while reading item weight, fixed_point_multiplier must restore to 100
        orig_wt = w.game_tbl.op.item_get_weight
        w.game_tbl.op.item_get_weight = w._to_lua(lambda _iid: (_ for _ in ()).throw(RuntimeError("boom")))
        with self.assertRaises(Exception):
            core.mobility.calc_carry_and_speed(100)
        self.assertEqual(w.fixed_point_multiplier, 100)
        w.game_tbl.op.item_get_weight = orig_wt

        # Formula A: sum_skl=6, skl_flat=150, skl_pct_x10=120 -> (560+150)*1120//1000 = 795
        w.configs["inv_carry_formula_mode"] = 0
        _, cache_a = core.mobility.calc_carry_and_speed(100)
        self.assertEqual(cache_a["capacity"], 795)

        # Herd penalty + overweight cap
        w.set_inv_slot(0, 10, 0, qty=40)  # total_horses=44 > herd_limit=26, excess=18, pen=18*2//13=2%
        w.set_inv_slot(0, 13, 10, qty=2000) # 20,000kg overweight -> capped at 60%
        mult_ow, cache_ow = core.mobility.calc_carry_and_speed(100)
        self.assertEqual(cache_ow["herd_pen_pct"], 2)
        self.assertEqual(cache_ow["overweight_pct"], 60)
        self.assertLess(mult_ow, 100)

        # Water exclusion returns base speed unchanged
        w.water_parties.add(0)
        _, mult_water = w.call_handler("party_speed_multiplier", 0, 100)
        self.assertEqual(mult_water, 100)

    def test_food_status_bar_and_modes_en_cns(self):
        w = self._build_world("cns")
        core = w.setup_core(base_mod_config(
            w.lua,
            calc_daily_food_consumption=lambda _ctx: (4, 12),
        ))
        w.set_inv_slot(0, 10, 20, qty=20)
        w.set_inv_slot(0, 11, 20, qty=10, imod=IMOD_ROTTEN) # rotten excluded
        w.set_inv_slot(0, 12, 35, qty=12) # extra_food_items included
        w.set_inv_slot(0, 13, 20, qty=8)  # duplicate item: adds units, NOT variety

        fc = core.food.calc_food_status()
        self.assertEqual(fc["units"], 40)
        self.assertEqual(fc["daily"], 8)
        self.assertEqual(fc["days"], 5) # (40*12//24)//4 = 5
        self.assertEqual(fc["variety"], 2)
        self.assertEqual(fc["morale"], 15) # (2+3)*3

        # Normal mode (real Lua boolean isBattleMode=False -> all 3 segments)
        w.inv_tbl.callbacks.statusBarRefresh(0, 0, False)
        l_txt, l_col, r_txt, r_col, c_txt, c_col = w.status_bar
        self.assertIn("负 重", l_txt)
        self.assertIn("行 军 速 度", r_txt)
        self.assertIn("食 物", c_txt)
        self.assertIn("5 天", c_txt)
        self.assertEqual(c_col, 0)
        self.assertIn("驮 畜", w.status_tooltip[2])
        self.assertIn("乘 骑 马", w.status_tooltip[2])

        # Battle mode (real Lua boolean isBattleMode=True) clears everything
        w.inv_tbl.callbacks.statusBarRefresh(0, 0, True)
        self.assertEqual(w.status_bar, ("", 0, "", 0, "", 0))
        self.assertEqual(w.status_tooltip, ("", "", "", ""))

        # Speed penalty disabled -> only center food segment and food tooltip
        w.configs["disable_inventory_speed_penalty"] = 0
        w.set_inv_slot(0, 10, 20, qty=8) # total 28 -> days=3 (amber warning)
        w.set_inv_slot(0, 13, -1, qty=0)
        w.inv_tbl.callbacks.statusBarRefresh(0, 0, False)
        self.assertEqual(w.status_bar[0], "")
        self.assertEqual(w.status_bar[2], "")
        self.assertEqual(w.status_bar[5], 0xFF9A4E08)
        self.assertEqual(w.status_tooltip[1], "")


class TestBazaar(unittest.TestCase):
    def _build_bazaar(self):
        w = MockWorld("en")
        w.configs["use_dynamic_inventory"] = 1
        w.add_item(1, itype=1, value=500)   # horse
        w.add_item(2, itype=2, value=300)   # weapon
        w.add_item(13, itype=13, value=400) # armor
        w.add_item(11, itype=11, value=100) # goods
        w.add_item(17, itype=17, value=600) # musket -> weaponsmith

        w.add_troop(95, gold=0) # staging
        w.add_troop(21, gold=100)
        w.add_troop(22, gold=200)
        w.add_troop(23, gold=300)
        w.add_troop(24, gold=400)
        w.set_inv_slot(21, 10, 2, qty=1)
        w.set_inv_slot(22, 10, 13, qty=1)
        w.set_inv_slot(23, 10, 11, qty=3)
        w.set_inv_slot(24, 10, 1, qty=1)

        w.add_party(100, name="Sunburg", slots={21: 21, 22: 22, 23: 23, 24: 24})
        w.gvars["current_town"] = 100
        core = w.setup_core(base_mod_config(w.lua))
        return w, core

    def test_cancel_is_lossless(self):
        w, core = self._build_bazaar()
        self.assertTrue(core.bazaar.can_open(100))
        self.assertTrue(core.bazaar.open(100))
        self.assertEqual(w.left_title, "Sunburg Grand Bazaar")
        self.assertEqual(w.troops[95]["gold"], 1000)

        # Simulate user dragging everything and changing gold, then cancelling
        w.troops[95]["gold"] = 500
        w.troops[95]["inv"].clear()
        w.inv_tbl.callbacks.windowClosed(100, 2, False, 95)

        self.assertEqual(w.troops[21]["gold"], 100)
        self.assertEqual(w.troops[22]["gold"], 200)
        self.assertEqual(w.troops[23]["gold"], 300)
        self.assertEqual(w.troops[24]["gold"], 400)
        self.assertEqual(len(w.inv_items(21)), 1)
        self.assertEqual(len(w.inv_items(23)), 1)
        self.assertIsNone(core.bazaar.get_state())

    def test_commit_routes_4_types_and_splits_gold_1121(self):
        w, core = self._build_bazaar()
        core.bazaar.open(100)
        # Add musket (type 17 -> weapon) and change gold to 1003 (q=200, rem=3 -> 200/200/403/200)
        w._add_to_inv(95, 17, 0, 1)
        w.troops[95]["gold"] = 1003
        w.inv_tbl.callbacks.windowClosed(100, 2, True, 95)

        self.assertEqual(sorted(e["item_id"] for e in w.inv_items(21)), [2, 17])
        self.assertEqual([e["item_id"] for e in w.inv_items(22)], [13])
        self.assertEqual([(e["item_id"], e["qty"]) for e in w.inv_items(23)], [(11, 3)])
        self.assertEqual([e["item_id"] for e in w.inv_items(24)], [1])
        self.assertEqual(w.troops[21]["gold"], 200)
        self.assertEqual(w.troops[22]["gold"], 200)
        self.assertEqual(w.troops[23]["gold"], 403)
        self.assertEqual(w.troops[24]["gold"], 200)
        self.assertEqual(w.troops[95]["gold"], 0)
        self.assertEqual(len(w.inv_items(95)), 0)

    def test_commit_unchanged_gold_restores_exact_snapshots(self):
        w, core = self._build_bazaar()
        core.bazaar.open(100)
        w.inv_tbl.callbacks.windowClosed(100, 2, True, 95)
        self.assertEqual(w.troops[21]["gold"], 100)
        self.assertEqual(w.troops[22]["gold"], 200)
        self.assertEqual(w.troops[23]["gold"], 300)
        self.assertEqual(w.troops[24]["gold"], 400)


class TestEconomy(unittest.TestCase):
    def _build_econ(self):
        w = MockWorld("en")
        w.configs.update({
            "use_dynamic_inventory": 1,
            "stack_consumables_by_unit": 1,
            "inv_shop_prosperity_max": 400,
            "inv_shop_min_gold_enabled": 1,
            "inv_shop_min_gold_base": 3000,
            "inv_shop_min_gold_max": 8000,
        })
        w.add_item(10, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_FOOD | ITP_CONSUMABLE, value=50, max_ammo=50)
        w.add_item(11, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE, value=200)  # bulk
        w.add_item(12, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE, value=1000) # luxury
        w.add_item(40, itype=2, value=300) # non-goods junk weapon
        w.add_item(41, itype=20, value=900) # protected book
        w.add_item(50, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=1, spd=35, man=35, chg=10)
        w.add_item(51, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=2, spd=42, man=40, chg=14)
        w.add_item(52, itype=ITEM_TYPE_HORSE, props=ITP_MERCHANDISE, diff=4, spd=40, man=40, chg=30)

        w.add_troop(21, gold=100)
        w.add_troop(22, gold=100)
        w.add_troop(23, gold=100)
        w.add_troop(24, gold=100)
        w.add_troop(25, gold=100) # village elder
        w.add_troop(70, gold=500) # special merchant

        w.add_party(100, faction=3, slots={50: 200, 54: -1, 61: 1, 21: 21, 22: 22, 23: 23, 24: 24})
        w.add_party(120, faction=1, slots={50: 200, 35: 0, 39: 0, 25: 25})
        w.add_party(121, faction=1, slots={50: 200, 35: 1, 39: 0, 25: 25}) # raided
        core = w.setup_core(base_mod_config(w.lua))
        return w, core

    def test_price_elasticity_three_tiers(self):
        w, _ = self._build_econ()
        # Food buy: town=4, village=6; alt flag 3/2
        _, p_town = w.call_handler("econ_buy_price", 10, 0, 100, 1, 100)
        _, p_vill = w.call_handler("econ_buy_price", 10, 0, 100, 1, 120)
        _, p_alt = w.call_handler("econ_buy_price", 10, 1, 100, 1, 100)
        self.assertEqual(p_town, 104)
        self.assertEqual(p_vill, 106)
        self.assertEqual(p_alt, 106)

        # Bulk buy/sell
        _, pb = w.call_handler("econ_buy_price", 11, 0, 200, 1, 100)
        _, ps = w.call_handler("econ_sell_price", 11, 0, 200, 1)
        self.assertEqual(pb, 212)
        self.assertEqual(ps, 182)

        # Luxury (val=1000): extra = (1000-450)//10 = 55; buy step=26+55=81; sell step=39+55=94
        _, lb = w.call_handler("econ_buy_price", 12, 0, 1000, 1, 100)
        _, ls = w.call_handler("econ_sell_price", 12, 0, 1000, 1)
        _, ls_alt = w.call_handler("econ_sell_price", 12, 1, 1000, 1)
        self.assertEqual(lb, 1081)
        self.assertEqual(ls, 906)
        self.assertEqual(ls_alt, 938) # 94*2//3 = 62

        # Food sell returns false so bytecode falls back to ELSE_TRY vanilla branch
        fs = w.call_handler("econ_sell_price", 10, 0, 100, 3)
        self.assertIs(fs, False)

        # Non-dynamic mode returns false for both buy and sell price handlers
        w.configs["use_dynamic_inventory"] = 0
        self.assertIs(w.call_handler("econ_buy_price", 11, 0, 200, 1, 100), False)
        self.assertIs(w.call_handler("econ_sell_price", 11, 0, 200, 1), False)
        self.assertIs(w.call_handler("econ_refresh_armor_all", 100, 102), False)
        self.assertIs(w.call_handler("econ_refresh_weapon_all", 100, 102), False)
        self.assertIs(w.call_handler("econ_refresh_horse_all", 100, 102), False)
        w.configs["use_dynamic_inventory"] = 1

    def test_econ_refresh_all_handlers(self):
        w, _ = self._build_econ()
        w.add_party(101, faction=3, slots={50: 200, 54: -1, 61: 1, 21: 21, 22: 22, 23: 23, 24: 24})

        w.add_merch_calls.clear()
        self.assertIs(w.call_handler("econ_refresh_armor_all", 100, 102), True)
        self.assertEqual(len(w.add_merch_calls), 8)

        w.add_merch_calls.clear()
        self.assertIs(w.call_handler("econ_refresh_weapon_all", 100, 102), True)
        self.assertEqual(len(w.add_merch_calls), 18)

        w.add_merch_calls.clear()
        self.assertIs(w.call_handler("econ_refresh_horse_all", 100, 102), True)
        self.assertGreaterEqual(len(w.add_merch_calls), 6)

    def test_goods_junk_cleanup_shave_and_weekly_merchants(self):
        w, core = self._build_econ()
        # p_norm = 200/400 = 50% -> gold floor = 3000 + (8000-3000)*50//100 = 5500
        self.assertEqual(core.economy.calc_prosperity_norm(100), 50)

        w.set_inv_slot(23, 10, 40, qty=1)   # junk weapon -> should be cleaned
        w.set_inv_slot(23, 11, 11, qty=10)  # bulk non-prod target = lerp(1,4,50)=2 -> 10 > 4 -> shave 4 -> 6
        w.set_inv_slot(23, 12, 12, qty=5)   # luxury non-prod target = lerp(0,2,50)=1 -> 5 > 3 -> shave 2 -> 3
        w.current_hours = 1000
        self.assertTrue(core.economy.refresh_goods_merchant(100))

        self.assertEqual(w.troops[23]["slots"][5400], 1001)
        self.assertEqual(w.troops[23]["gold"], 5500)
        self.assertEqual([e["item_id"] for e in w.inv_items(23) if e["item_id"] == 40], [])
        self.assertEqual(next(e["qty"] for e in w.inv_items(23) if e["item_id"] == 11), 6)
        self.assertEqual(next(e["qty"] for e in w.inv_items(23) if e["item_id"] == 12), 3)
        self.assertEqual(w.merch_probs.get(11), 0)

        # Within 168h, junk is NOT cleaned again
        w.set_inv_slot(23, 13, 40, qty=1)
        w.current_hours = 1100
        core.economy.refresh_goods_merchant(100)
        self.assertEqual(len([e for e in w.inv_items(23) if e["item_id"] == 40]), 1)

        # Siege gate skips all town merchant refreshes
        w.parties[100]["slots"][54] = 999
        self.assertFalse(core.economy.refresh_goods_merchant(100))
        self.assertFalse(core.economy.refresh_armor_merchant(100))
        self.assertFalse(core.economy.refresh_weapon_merchant(100))
        self.assertFalse(core.economy.refresh_horse_merchant(100))
        w.parties[100]["slots"][54] = -1

        # Post-pass trims item pushed past allow_packs during troop_add_merchandise
        w.troops[23]["inv"].clear()
        w.set_inv_slot(23, 10, 11, qty=1) # target=2, allow=2
        w.add_merch_hook = lambda _m, trp, _f, _t, _c: w._add_to_inv(trp, 11, 0, 10)
        core.economy.refresh_goods_merchant(100)
        w.add_merch_hook = None
        self.assertEqual(next(e["qty"] for e in w.inv_items(23) if e["item_id"] == 11), 2)

        # Armor & weapon weekly rotation
        w.add_merch_calls.clear()
        core.economy.refresh_armor_merchant(100)
        self.assertEqual(len(w.add_merch_calls), 4)
        self.assertEqual([c[3] for c in w.add_merch_calls], [13, 12, 14, 15])

        w.add_merch_calls.clear()
        core.economy.refresh_weapon_merchant(100)
        self.assertEqual(len(w.add_merch_calls), 9)

        # Horse rotation hits all 3 tiers and resets probs to 100
        w.add_merch_calls.clear()
        core.economy.refresh_horse_merchant(100)
        self.assertEqual(w.default_merch_prob, 100)
        self.assertGreaterEqual(len(w.add_merch_calls), 3)

        # Village raided skipped
        self.assertFalse(core.economy.refresh_village_merchant(121))
        self.assertTrue(core.economy.refresh_village_merchant(120))

        # Special merchant trim preserves protected item
        w.set_inv_slot(70, 10, 40, qty=1)
        w.set_inv_slot(70, 11, 11, qty=1)
        w.set_inv_slot(70, 12, 41, qty=1) # protected book
        w.items[40]["value"] = 500
        w.items[11]["value"] = 300
        w.items[41]["value"] = 100 # lowest value -> would be dropped unless protected!
        core.economy.refresh_special_merchant(70, 2, 41, False)
        remaining = {e["item_id"] for e in w.inv_items(70)}
        self.assertIn(41, remaining)
        self.assertEqual(len(remaining), 2)

    def test_econ_refresh_special_isolation_and_daily_maintenance(self):
        w, _ = self._build_econ()
        w.add_troop(71, gold=500)
        w.add_troop(72, gold=500)
        w.items[40]["value"] = 500
        w.items[11]["value"] = 300
        w.items[12]["value"] = 800
        w.items[41]["value"] = 100 # lowest value -> preserved only when protected

        w.setup_core(base_mod_config(
            w.lua,
            economy={
                **base_mod_config(w.lua)["economy"],
                "special_merchants": [
                    {"troop": 70, "target_slots": 3, "refill_goods": True},
                    {"troop": 71, "target_slots": 2, "protected_items": [41], "refill_goods": False},
                    {"troop": 72, "target_slots": 1, "refill_goods": False},
                ],
            },
        ))

        def seed_all():
            for tid in (70, 71, 72):
                w.troops[tid]["inv"].clear()
                w.set_inv_slot(tid, 10, 40, qty=1)
                w.set_inv_slot(tid, 11, 11, qty=1)
                w.set_inv_slot(tid, 12, 41, qty=1)
            w.add_merch_calls.clear()

        # 1. Target merchant 71 trimmed to 2 with protected_item=41 and refill_goods=0; 70 & 72 untouched
        seed_all()
        self.assertIs(w.call_handler("econ_refresh_special", 71, 2, 41, 0), True)
        self.assertEqual({e["item_id"] for e in w.inv_items(71)}, {40, 41})
        self.assertEqual(len(w.inv_items(70)), 3)
        self.assertEqual(len(w.inv_items(72)), 3)
        self.assertEqual(w.add_merch_calls, [])

        # 2. refill_goods=1 refills empty slots up to target_slots; refill_goods=0 does not
        w.troops[70]["inv"].clear()
        w.set_inv_slot(70, 10, 12, qty=1) # 1 used < target 4
        w.add_merch_calls.clear()
        self.assertIs(w.call_handler("econ_refresh_special", 70, 4, -1, 0), True)
        self.assertEqual(w.add_merch_calls, [])
        self.assertIs(w.call_handler("econ_refresh_special", 70, 4, -1, 1), True)
        self.assertEqual(w.add_merch_calls, [("global", 70, ITEM_TYPE_GOODS, 3)])
        # Other special merchants still untouched
        self.assertEqual({e["item_id"] for e in w.inv_items(71)}, {40, 41})
        self.assertEqual(len(w.inv_items(72)), 3)

        # 3. use_dynamic_inventory=0 returns False and leaves merchants untouched
        seed_all()
        w.configs["use_dynamic_inventory"] = 0
        self.assertIs(w.call_handler("econ_refresh_special", 71, 2, 41, 0), False)
        self.assertIs(w.call_handler("econ_daily_maintenance"), False)
        self.assertEqual(len(w.inv_items(71)), 3)
        self.assertEqual(w.add_merch_calls, [])
        w.configs["use_dynamic_inventory"] = 1

        # 4. econ_daily_maintenance refreshes all configured special_merchants together
        w.troops[70]["inv"].clear()
        w.set_inv_slot(70, 10, 12, qty=1) # target=3, refill=True -> add 2 goods
        self.assertIs(w.call_handler("econ_daily_maintenance"), True)
        self.assertEqual(w.add_merch_calls, [("global", 70, ITEM_TYPE_GOODS, 2)])
        self.assertEqual({e["item_id"] for e in w.inv_items(71)}, {40, 41})
        self.assertEqual({e["item_id"] for e in w.inv_items(72)}, {40})


class TestQueues(unittest.TestCase):
    def test_pending_ready_tooltip_and_close(self):
        w = MockWorld("en")
        w.configs.update({"use_list_inventory": 1, "use_dynamic_inventory": 1})
        w.add_troop(90)
        w.add_item(1, itype=2, value=100)
        w.add_item(2, itype=2, value=200)
        w.add_item(3, itype=11, value=50)

        def eval_job(item_id, _imod, _ctx):
            if item_id == 1:
                return True, 3
            if item_id == 2:
                return True, 5
            return False, 0

        core = w.setup_core(base_mod_config(
            w.lua,
            queues={
                "temp_troop": 90,
                "defs": {
                    "repair": {
                        "title_pending_fallback": "Repair Pending",
                        "title_ready_fallback": "Repair Ready",
                        "get_active_remaining": lambda _ctx: 2,
                        "eval_job": eval_job,
                    },
                },
            },
        ))

        self.assertTrue(core.queues.arm_pending("repair"))
        self.assertEqual(w.left_ordered, (1, 90))
        self.assertEqual(w.left_title, "Repair Pending")

        w.set_inv_slot(90, 10, 1, qty=1)
        w.set_inv_slot(90, 11, 2, qty=1)
        w.set_inv_slot(90, 12, 3, qty=1)

        # Slot 10: active(2) + item1(3) = 5 (cumulative); real Lua bool isLeft=True, returns (text, color)
        t1, c1 = w.inv_tbl.callbacks.itemExtraTooltip(True, 90, 10, 1, 0, 1)
        self.assertIsInstance(t1, str)
        self.assertIsInstance(c1, int)
        self.assertEqual(c1, 0xFFE9C45D)
        self.assertEqual(t1, "Est. time: 3 d (Queue total: 5 d)")

        # Slot 11: active(2) + item1(3) + item2(5) = 10
        t2, c2 = w.inv_tbl.callbacks.itemExtraTooltip(True, 90, 11, 2, 0, 2)
        self.assertEqual(c2, 0xFFE9C45D)
        self.assertEqual(t2, "Est. time: 5 d (Queue total: 10 d)")

        # Slot 12: ineligible red text
        t3, c3 = w.inv_tbl.callbacks.itemExtraTooltip(True, 90, 12, 3, 0, 3)
        self.assertEqual(c3, 0xFFFF8278)
        self.assertEqual(t3, "Not eligible for this queue")

        # Right side (isLeft=False) returns (nil, nil)
        t_right, c_right = w.inv_tbl.callbacks.itemExtraTooltip(False, 90, 10, 1, 0, 1)
        self.assertIsNone(t_right)
        self.assertIsNone(c_right)

        # Window close clears context
        w.inv_tbl.callbacks.windowClosed(0, 1, True, 90)
        self.assertIsNone(core.queues.get_active_ctx())
        t4, c4 = w.inv_tbl.callbacks.itemExtraTooltip(True, 90, 10, 1, 0, 1)
        self.assertIsNone(t4)
        self.assertIsNone(c4)

        # Ready view explicitly disables 4011
        self.assertTrue(core.queues.open_ready("repair"))
        self.assertEqual(w.left_ordered, (0, -1))
        self.assertEqual(w.left_title, "Repair Ready")


class TestConsumables(unittest.TestCase):
    def _build_cons(self):
        w = MockWorld("en")
        w.configs.update({"use_dynamic_inventory": 1, "stack_consumables_by_unit": 1})
        w.add_item(10, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_CONSUMABLE, value=200, max_ammo=10) # spice
        w.add_item(11, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_CONSUMABLE, value=200, max_ammo=10) # oil
        w.add_item(12, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE, value=400) # non-consumable velvet
        w.add_item(20, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_FOOD | ITP_CONSUMABLE, value=50, max_ammo=50, food_bonus=2)
        w.add_item(21, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_FOOD | ITP_CONSUMABLE, value=60, max_ammo=50, food_bonus=4)
        w.add_item(30, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_CONSUMABLE, value=300, max_ammo=50, food_bonus=1) # baggage train
        w.add_item(35, itype=ITEM_TYPE_GOODS, props=ITP_MERCHANDISE | ITP_CONSUMABLE, value=80, max_ammo=25, food_bonus=3) # extra food
        w.add_item(60, itype=ITEM_TYPE_GOODS, props=0, value=100) # non-consumable quest wine
        w.add_troop(0)
        w.add_troop(80) # feast chest
        core = w.setup_core(base_mod_config(w.lua))
        return w, core

    def test_round_robin_ignores_locks_and_excludes_rotten(self):
        w, core = self._build_cons()
        w.set_inv_slot(0, 10, 20, qty=5)
        w.set_inv_slot(0, 11, 21, qty=5)
        w.set_inv_slot(0, 12, 20, qty=10, imod=IMOD_ROTTEN)
        w.locks.add((20, 0)) # MUST still be consumed to avoid starvation!
        w.locks.add((21, 0))

        rem = core.consumables.consume_food_round_robin(4)
        self.assertEqual(rem, 0)
        self.assertEqual(w.troops[0]["inv"][0]["qty"], 3)
        self.assertEqual(w.troops[0]["inv"][1]["qty"], 3)
        self.assertEqual(w.troops[0]["inv"][2]["qty"], 10) # rotten untouched

    def test_feast_excludes_baggage_and_non_consumables_and_preserves_reg0(self):
        w, core = self._build_cons()
        w.set_inv_slot(80, 10, 20, qty=10)
        w.set_inv_slot(80, 11, 12, qty=5)  # non-consumable trade good
        w.set_inv_slot(80, 12, 30, qty=50) # baggage train
        w.set_inv_slot(80, 13, 10, qty=12) # spice
        w.set_inv_slot(80, 14, 11, qty=8)  # oil
        w.set_inv_slot(80, 15, 35, qty=6)  # extra food

        rating, spice_sc, oil_sc = core.consumables.rate_feast(80, 4, 1, 4, 10, 11)
        self.assertEqual(spice_sc, 3) # 12 // 4
        self.assertEqual(oil_sc, 2)   # 8 // 4
        self.assertEqual(w.regs[0], rating) # preserved after consume!
        # Non-consumable (12) and baggage (30) untouched
        self.assertEqual(w.troops[80]["inv"][1]["qty"], 5)
        self.assertEqual(w.troops[80]["inv"][2]["qty"], 50)

    def test_quest_scaling_and_freelancer_bread(self):
        w, core = self._build_cons()
        self.assertEqual(core.consumables.quest_required_qty(20, 3), 150)
        self.assertEqual(core.consumables.quest_required_qty(60, 3), 3) # non-consumable untouched!
        self.assertTrue(core.consumables.should_skip_consumable_extra_tip(20))
        self.assertFalse(core.consumables.should_skip_consumable_extra_tip(60))
        self.assertTrue(core.consumables.should_skip_meat_spoil())

        # Freelancer bread excludes baggage train
        w.set_inv_slot(0, 10, 30, qty=100) # baggage ignored
        w.set_inv_slot(0, 11, 20, qty=49)
        needs, total = core.consumables.freelancer_needs_bread(0)
        self.assertTrue(needs)
        self.assertEqual(total, 49)
        w.set_inv_slot(0, 11, 20, qty=50)
        needs2, total2 = core.consumables.freelancer_needs_bread(0)
        self.assertFalse(needs2)
        self.assertEqual(total2, 50)


class TestCompat(unittest.TestCase):
    def _build_compat(self):
        w = MockWorld("en")
        w.configs.update({"use_dynamic_inventory": 1, "stack_consumables_by_unit": 1})
        w.add_item(1, itype=2, value=200)
        w.add_item(2, itype=ITEM_TYPE_BOOK, value=500)
        w.add_item(20, itype=ITEM_TYPE_GOODS, props=ITP_CONSUMABLE | ITP_FOOD, value=100, max_ammo=50)
        w.add_item(30, itype=ITEM_TYPE_GOODS, props=ITP_CONSUMABLE, value=300, max_ammo=50) # baggage
        w.add_item(35, itype=ITEM_TYPE_GOODS, props=ITP_CONSUMABLE, value=80, max_ammo=25)  # extra food

        w.add_troop(0, gold=1000, level=20)
        w.add_troop(10, gold=0) # allowed companion
        w.add_troop(12, gold=0) # level-locked (<25)
        w.add_troop(14, gold=0) # story-locked
        w.add_troop(25, gold=0) # outside companion ranges -> hidden
        w.add_troop(40, gold=150) # merchant
        w.add_troop(80, gold=0) # village troop
        w.add_party(100, slots={7: 0})
        w.add_party(102, slots={7: 0})
        w.gvars["current_town"] = 100
        w.gvars["g_player_court"] = 100
        w.scripts = {
            "copy_inventory": 1,
            "get_troop_item_amount": 2,
            "sort_food": 3,
            "auto_sell": 4,
            "mod_val": 5,
            "mod_factor": 6,
        }
        w.script_handlers[5] = lambda iid, _imod: w.regs.__setitem__(0, w.items[iid]["value"])
        w.script_handlers[6] = lambda _iid, _m: w.regs.__setitem__(0, 50)
        core = w.setup_core(base_mod_config(
            w.lua,
            auto_sell={"value_script": "mod_val", "sell_factor_script": "mod_factor"},
        ))
        return w, core

    def test_unit_value_companions_and_chests(self):
        w, core = self._build_compat()
        self.assertEqual(core.compat.get_item_unit_value(20, 10), 20)
        self.assertEqual(core.compat.get_item_unit_value(20, 1), 2)
        self.assertEqual(core.compat.get_item_unit_value(1, 3), 600)

        # Companion switch rules
        self.assertEqual(w.inv_tbl.callbacks.canSwitchInventoryTroop(10, 0), 1)
        self.assertEqual(w.inv_tbl.callbacks.canSwitchInventoryTroop(12, 0), -1)
        self.assertEqual(w.inv_tbl.callbacks.canSwitchInventoryTroop(25, 0), 0)
        w.gvars["g_story_lock"] = 1
        self.assertEqual(w.inv_tbl.callbacks.canSwitchInventoryTroop(14, 0), -1)

        # Center chest resolver + exception
        self.assertEqual(core.compat.get_center_chest_troop(100), 200)
        self.assertEqual(core.compat.get_center_chest_troop(102), 299)
        self.assertEqual(core.compat.get_center_chest_troop(111), 211)
        self.assertEqual(core.compat.get_center_chest_troop(999), -1)

        # Open chests (4006)
        ok_f, ct = w.call_handler("open_fief_chest", 102)
        self.assertTrue(ok_f)
        self.assertEqual(ct, 299)
        self.assertEqual(w.left_title, "")
        ok_h, ht = w.call_handler("open_household_chest", 100)
        self.assertTrue(ok_h)
        self.assertEqual(ht, 250)
        self.assertEqual(w.left_title, "Household Chest")
        self.assertEqual(w.opened_chests, [299, 250])

        # Household chest uses localized CNS title when CNS core CSV is loaded
        w.lang = "cns"
        w.inv_tbl.clearCsv()
        w.inv_tbl.loadLocaleCsv("lua/wse2_inv/lang", "core.csv")
        ok_h_cns, _ = w.call_handler("open_household_chest", 100)
        self.assertTrue(ok_h_cns)
        self.assertEqual(w.left_title, "家 族 储 物 箱 ")

    def test_auto_sell_locks_books_baggage_and_gold_cap(self):
        w, core = self._build_compat()
        w.set_inv_slot(0, 10, 2, qty=1)   # book -> skipped
        w.set_inv_slot(0, 11, 30, qty=50) # baggage -> skipped
        w.set_inv_slot(0, 12, 1, qty=1)   # locked weapon -> skipped
        w.locks.add((1, 0))
        w.set_inv_slot(0, 13, 20, qty=100) # 100 units @ unit_val=50 => 100 gold total; merchant has 150
        w.set_inv_slot(0, 14, 1, qty=1, imod=1) # unlocked weapon @ 100 gold > remaining 50 -> skipped

        hook = w.hooks[w.scripts["auto_sell"]]
        self.assertFalse(hook(0, 40)) # blocks original script
        self.assertEqual(w.troops[40]["gold"], 50)
        self.assertEqual(w.troops[0]["gold"], 1100)
        self.assertEqual(w.regs[0], 100)
        self.assertEqual(len([e for e in w.inv_items(0) if e["item_id"] == 2]), 1)
        self.assertEqual(len([e for e in w.inv_items(0) if e["item_id"] == 30]), 1)

    def test_village_halve_budget_retirement_and_hooks(self):
        w, core = self._build_compat()
        w.set_inv_slot(80, 10, 20, qty=15)
        _, rem = w.call_handler("village_take_food_halve", 80, 10)
        self.assertEqual(rem, 8) # removes 7

        w.set_inv_slot(0, 10, 20, qty=120) # 2 packs of consumable
        w.set_inv_slot(0, 11, 1, qty=3)
        core.compat.budget_count_inputs(0, 20, 5, 1, 5)
        c1, c2 = core.compat.budget_count_inputs(0, 20, 5, 1, 5)
        self.assertEqual((c1, c2), (2, 3))
        core.compat.budget_remove_inputs(0, 20, 2, 1, 1)
        self.assertEqual(w.remove_items_calls, [(0, 20, 100), (0, 1, 1)])

        # get_troop_item_amount hook sets reg0 and returns false
        gt_hook = w.hooks[w.scripts["get_troop_item_amount"]]
        self.assertFalse(gt_hook(0, 20))
        self.assertEqual(w.regs[0], 20)

        # auction stock value scaling
        _, av = w.call_handler("auction_stock_value", 20, 12000, 10) # 12000*10/50/1200 = 2
        self.assertEqual(av, 2)

        # retirement inventory value scaling
        w.set_inv_slot(0, 10, 20, qty=10) # 100*10//50 = 20
        w.set_inv_slot(0, 11, 1, qty=2)   # 200*2 = 400
        _, rv = w.call_handler("retirement_inventory_value", 0)
        self.assertEqual(rv, 420)

        # auto_sell partial stack sale capped by merchant gold
        w.troops[40]["gold"] = 30
        w.troops[0]["gold"] = 0
        w.troops[0]["inv"].clear()
        w.set_inv_slot(0, 10, 20, qty=100) # worth 100 gold total, merchant has 30 -> sell 30 units
        self.assertFalse(w.hooks[w.scripts["auto_sell"]](0, 40))
        self.assertEqual(w.troops[40]["gold"], 0)
        self.assertEqual(w.troops[0]["gold"], 30)
        self.assertEqual(w.inv_items(0)[0]["qty"], 70)

        # copy_inventory hook (4004 mode 2) and u_key_copy (4004 mode 0)
        w.add_troop(91)
        w.set_inv_slot(0, 0, 1, qty=1) # equip slot
        self.assertFalse(w.hooks[w.scripts["copy_inventory"]](0, 91))
        self.assertIn(0, w.troops[91]["equip"])
        self.assertEqual(w.inv_items(91)[0]["qty"], 70)

        w.add_troop(92)
        ok_u = w.call_handler("u_key_copy", 0, 92)
        self.assertTrue(ok_u)
        self.assertEqual(len(w.troops[92]["equip"]), 0)
        self.assertEqual(w.inv_items(92)[0]["qty"], 70)

        # sort_food hook (non-stacked compacts food + extra_food_items to front)
        w.configs["stack_consumables_by_unit"] = 0
        w.troops[0]["inv"].clear()
        w.set_inv_slot(0, 10, 1, qty=1)
        w.set_inv_slot(0, 11, 35, qty=1) # extra_food_items
        self.assertFalse(w.hooks[w.scripts["sort_food"]](0))
        self.assertEqual(w.troops[0]["inv"][0]["item_id"], 35)

    def test_hook_passthrough_returns_true_and_slot_value_handlers(self):
        w, _ = self._build_compat()
        w.set_inv_slot(0, 10, 20, qty=10) # 100*10//50 = 20
        w.set_inv_slot(0, 11, 1, qty=2)   # 200*2 = 400

        # Dynamic mode slot_value handlers
        self.assertEqual(w.call_handler("barter_slot_value", 0, 10), (True, 20))
        self.assertEqual(w.call_handler("barter_slot_value", 0, 11), (True, 400))
        self.assertEqual(w.call_handler("barter_slot_value", 0, 50), (True, 0))
        self.assertEqual(w.call_handler("auction_slot_value", 0, 10, 12000), (True, 2))
        self.assertEqual(w.call_handler("auction_slot_value", 0, 50, 12000), (True, 0))
        self.assertEqual(w.call_handler("retirement_slot_value", 0, 10), (True, 20))
        self.assertEqual(w.call_handler("retirement_slot_value", 0, 11), (True, 400))
        self.assertEqual(w.call_handler("retirement_slot_value", 0, 50), (True, 0))

        # Non-dynamic mode: ALL 4 hookScript callbacks MUST return True (never None!)
        w.configs["use_dynamic_inventory"] = 0
        for name in ("copy_inventory", "get_troop_item_amount", "sort_food", "auto_sell"):
            hook = w.hooks[w.scripts[name]]
            res = hook(0, 40)
            self.assertIs(res, True, f"hook '{name}' passthrough must return True, got {res!r}")

        # Non-dynamic mode: slot_value handlers return False
        self.assertIs(w.call_handler("barter_slot_value", 0, 10), False)
        self.assertIs(w.call_handler("auction_slot_value", 0, 10, 12000), False)
        self.assertIs(w.call_handler("retirement_slot_value", 0, 10), False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
