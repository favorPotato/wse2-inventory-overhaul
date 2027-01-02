"""LuaJIT (`lupa`) test harness booting installed `lua/wse2_inv` + `lua/wse2_inv_pop`."""

from __future__ import annotations

import os
from typing import Dict

try:
    from lupa import LuaRuntime  # type: ignore
except ImportError:
    LuaRuntime = None


def load_installed_lua(mod_dir: str):
    """Boot installed `lua/wse2_inv` + `lua/wse2_inv_pop` inside real LuaJIT via `lupa`."""
    assert LuaRuntime is not None, "lupa is required for cross-layer LuaJIT tests"
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua_root = os.path.join(mod_dir, "lua").replace("\\", "/")

    csv_map: Dict[str, str] = {}

    def _load_csv_file(dir_rel: str, fname: str) -> bool:
        path = os.path.join(mod_dir, dir_rel, "en", fname)
        if not os.path.exists(path):
            return False
        with open(path, encoding="utf-8") as fh:
            for ln in fh:
                ln = ln.rstrip("\r\n")
                if "|" in ln:
                    k, v = ln.split("|", 1)
                    csv_map[k] = v
        return True

    def _loc(key: str, fallback: str = "") -> str:
        return csv_map.get(key, fallback or key)

    lua.execute(
        f"""
        package.path = "{lua_root}/?.lua;{lua_root}/?/init.lua"
        _state = {{
            cfg = {{
                use_list_inventory = 1,
                use_dynamic_inventory = 1,
                stack_consumables_by_unit = 1,
                disable_inventory_speed_penalty = 1,
            }},
            inv = {{}},   -- troop -> {{ {{item=id, imod=m, qty=q}}, ... }}
            slots = {{}}, -- party -> {{ slot -> val }}
            tslots = {{}},-- troop -> {{ slot -> val }}
            gold = {{}},  -- troop -> gold
            items = {{}}, -- item -> meta table
            gvars = {{}},
            reg = {{}},
            sreg = {{}},
            scripts = {{
                cf_is_party_on_water = 1165,
                cf_steal_goods_take = 1780,
                steal_goods_clear_loot = 1781,
                center_get_production = 161,
                center_get_consumption = 162,
                old_ruins_repair_get_worker_slots = 631,
                old_ruins_repair_eval_job = 635,
                order_stronghold_upgrade_eval_job = 617,
            }},
            hooked = {{}},
            left_title = "",
            ordered_slots = {{ enabled = 0, troop = -1 }},
            opened_chest = -1,
            trade_screen = -1,
            failed = false,
            hours = 200,
        }}
        local function ensure_inv(t)
            _state.inv[t] = _state.inv[t] or {{}}
            return _state.inv[t]
        end
        local function meta(it)
            return _state.items[it] or {{ type = 11, value = 100, weight = 1000, max_ammo = 1, props = 0, diff = 1, spd = 40, man = 40, chg = 10, food_bonus = 2 }}
        end
        _G.wse2_inv = {{
            callbacks = {{}},
            handlers = {{}},
            getConfig = function(key, def)
                if _state.cfg[key] ~= nil then return _state.cfg[key] end
                return def
            end,
            getNumItems = function() return 200 end,
            slotGetQuantity = function(t, s)
                local e = ensure_inv(t)[s]
                return e and e.qty or 0
            end,
            slotSetQuantity = function(t, s, q)
                local inv = ensure_inv(t)
                if q <= 0 then inv[s] = nil
                elseif inv[s] then inv[s].qty = q end
            end,
            slotAddQuantity = function(t, s, dq)
                local inv = ensure_inv(t)
                local e = inv[s]
                if not e then return 0 end
                e.qty = e.qty + dq
                if e.qty <= 0 then inv[s] = nil; return 0 end
                return e.qty
            end,
            moveSlotItem = function(st, ss, dt, ds, mq)
                local sinv = ensure_inv(st)
                local e = sinv[ss]
                if not e or e.qty <= 0 then return -1 end
                local take = (mq == nil or mq <= 0) and e.qty or math.min(mq, e.qty)
                local dinv = ensure_inv(dt)
                local target = ds
                if target == nil or target < 0 then
                    for s = 10, 120 do
                        if dinv[s] and dinv[s].item == e.item and dinv[s].imod == e.imod then
                            target = s
                            break
                        end
                    end
                    if target == nil or target < 0 then
                        target = 10
                        while dinv[target] ~= nil do target = target + 1 end
                    end
                end
                if dinv[target] and dinv[target].item == e.item and dinv[target].imod == e.imod then
                    dinv[target].qty = dinv[target].qty + take
                else
                    dinv[target] = {{ item = e.item, imod = e.imod, qty = take }}
                end
                e.qty = e.qty - take
                if e.qty <= 0 then sinv[ss] = nil end
                return target
            end,
            copyInventory = function(dt, st, _mode)
                local dinv = {{}}
                for s, e in pairs(ensure_inv(st)) do
                    dinv[s] = {{ item = e.item, imod = e.imod, qty = e.qty }}
                end
                _state.inv[dt] = dinv
            end,
            findItemSlot = function(t, it, imod, start_slot)
                local inv = ensure_inv(t)
                for s = start_slot or 10, 120 do
                    local e = inv[s]
                    if e and e.item == it and (imod < 0 or e.imod == imod) then return s end
                end
                return -1
            end,
            setLeftTitle = function(txt) _state.left_title = txt end,
            setLeftOrderedSlots = function(en, t) _state.ordered_slots = {{ enabled = en, troop = t or -1 }} end,
            openChest = function(t) _state.opened_chest = t end,
            setStatusBarText = function() end,
            setStatusBarTooltip = function() end,
            isItemLocked = function() return 0 end,
        }}
        _G.game = {{
            reg = _state.reg,
            sreg = _state.sreg,
            gvar = _state.gvars,
            script = _state.scripts,
            getScriptNo = function(name) return _state.scripts[name] end,
            hookScript = function(no, fn) _state.hooked[no] = fn end,
            fail = function() _state.failed = true end,
            op = {{
                call_script = function(no, ...)
                    if no == 1165 then return false end
                    return true
                end,
                store_current_hours = function() return _state.hours end,
                item_has_property = function(it, flag)
                    local p = meta(it).props or 0
                    return (math.floor(p / flag) % 2) == 1
                end,
                item_get_type = function(it) return meta(it).type or 11 end,
                item_get_value = function(it) return meta(it).value or 100 end,
                store_item_value = function(it) return meta(it).value or 100 end,
                item_get_weight = function(it) return meta(it).weight or 1000 end,
                item_get_max_ammo = function(it) return meta(it).max_ammo or 1 end,
                item_get_difficulty = function(it) return meta(it).diff or 1 end,
                item_get_horse_speed = function(it) return meta(it).spd or 40 end,
                item_get_horse_maneuver = function(it) return meta(it).man or 40 end,
                item_get_horse_charge_damage = function(it) return meta(it).chg or 10 end,
                item_get_slot = function(it, sl)
                    if sl == 1 then return meta(it).food_bonus or 2 end
                    return 0
                end,
                troop_get_inventory_capacity = function(_t) return 106 end,
                troop_get_inventory_slot = function(t, s)
                    local e = ensure_inv(t)[s]
                    return e and e.item or -1
                end,
                troop_get_inventory_slot_modifier = function(t, s)
                    local e = ensure_inv(t)[s]
                    return e and e.imod or 0
                end,
                troop_inventory_slot_get_item_amount = function(t, s)
                    local e = ensure_inv(t)[s]
                    return e and e.qty or 0
                end,
                troop_clear_inventory = function(t) _state.inv[t] = {{}} end,
                troop_sort_inventory = function() end,
                troop_remove_items = function() end,
                troop_add_gold = function(t, g) _state.gold[t] = (_state.gold[t] or 0) + g end,
                troop_remove_gold = function(t, g) _state.gold[t] = math.max(0, (_state.gold[t] or 0) - g) end,
                store_troop_gold = function(t) return _state.gold[t] or 0 end,
                party_get_slot = function(p, s) return (_state.slots[p] or {{}})[s] or 0 end,
                party_set_slot = function(p, s, v) _state.slots[p] = _state.slots[p] or {{}}; _state.slots[p][s] = v end,
                troop_get_slot = function(t, s) return (_state.tslots[t] or {{}})[s] or 0 end,
                troop_set_slot = function(t, s, v) _state.tslots[t] = _state.tslots[t] or {{}}; _state.tslots[t][s] = v end,
                party_get_num_companions = function() return 10 end,
                party_get_num_companion_stacks = function() return 1 end,
                party_stack_get_troop_id = function() return 1 end,
                party_stack_get_size = function() return 10 end,
                party_stack_get_num_wounded = function() return 0 end,
                troop_is_hero = function() return 0 end,
                troop_is_wounded = function() return 0 end,
                troop_is_mounted = function() return 0 end,
                store_skill_level = function() return 2 end,
                party_get_skill_level = function() return 0 end,
                set_fixed_point_multiplier = function() end,
                store_item_kind_count = function(it, t)
                    local tot = 0
                    for _, e in pairs(ensure_inv(t)) do
                        if e.item == it then tot = tot + e.qty end
                    end
                    return tot
                end,
                change_screen_trade = function(t) _state.trade_screen = t end,
                str_store_party_name = function(sr) _state.sreg[sr] = "Sarleon" end,
                reset_item_probabilities = function() end,
                set_item_probability_in_merchandise = function() end,
                troop_add_merchandise = function() end,
                troop_add_merchandise_with_faction = function() end,
            }},
        }}
        """
    )

    lua.globals()._py_load_csv = _load_csv_file
    lua.globals()._py_loc = _loc
    lua.execute(
        """
        _G.wse2_inv.loadLocaleCsv = function(dir_rel, fname) return _py_load_csv(dir_rel, fname) end
        _G.wse2_inv.loc = function(key, fb) return _py_loc(key, fb) end
        local pop = require("wse2_inv_pop.init")
        pop.setup()
        _G._pop = pop
        """
    )
    return lua
