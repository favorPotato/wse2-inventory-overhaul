local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")

local compat = {}

local _mod = {
    player_troop = 0,
    temp_troop = -1,
    companions = { ranges = {}, level_locks = {}, story_locks = {} },
    chest = {
        towns_begin = -1,
        towns_end = -1,
        town_chest_begin = -1,
        castles_begin = -1,
        castles_end = -1,
        castle_chest_begin = -1,
        exceptions = {},
        household_troop = -1,
        owner_slot = 7,
        current_town_global = "current_town",
        player_court_global = "g_player_court",
        spouse_slot = 30,
        spouse_center_slot = 12,
        spouse_state_slot = 10,
    },
    food = {
        staple_begin = -1,
        staple_end = -1,
        extra_items = {},
        extra_item_set = {},
        baggage_train_item = -1,
    },
    auto_sell = {
        value_script = nil,
        sell_factor_script = nil,
        baggage_train_item = -1,
        skip_item_types = { [20] = true }, --Warband itp_type_book = 20
        skip_items = {},
    },
    hooks = {},
}

function compat.configure(mod_config)
    mod_config = mod_config or {}
    _mod.player_troop = mod_config.player_troop or 0
    _mod.temp_troop = mod_config.temp_troop ~= nil and mod_config.temp_troop or -1

    local comp = mod_config.companions or {}
    _mod.companions = {
        ranges = comp.ranges or {},
        level_locks = comp.level_locks or {},
        story_locks = comp.story_locks or {},
    }

    local ch = mod_config.chest or {}
    _mod.chest = {
        towns_begin = ch.towns_begin ~= nil and ch.towns_begin or -1,
        towns_end = ch.towns_end ~= nil and ch.towns_end or -1,
        town_chest_begin = ch.town_chest_begin ~= nil and ch.town_chest_begin or -1,
        castles_begin = ch.castles_begin ~= nil and ch.castles_begin or -1,
        castles_end = ch.castles_end ~= nil and ch.castles_end or -1,
        castle_chest_begin = ch.castle_chest_begin ~= nil and ch.castle_chest_begin or -1,
        exceptions = ch.exceptions or {},
        household_troop = ch.household_troop ~= nil and ch.household_troop or -1,
        owner_slot = ch.owner_slot ~= nil and ch.owner_slot or 7,
        current_town_global = ch.current_town_global or "current_town",
        player_court_global = ch.player_court_global,
        spouse_slot = ch.spouse_slot ~= nil and ch.spouse_slot or 30,
        spouse_center_slot = ch.spouse_center_slot ~= nil and ch.spouse_center_slot or 12,
        spouse_state_slot = ch.spouse_state_slot ~= nil and ch.spouse_state_slot or 10,
    }

    local fd = mod_config.food or {}
    _mod.food = {
        staple_begin = fd.staple_begin ~= nil and fd.staple_begin or -1,
        staple_end = fd.staple_end ~= nil and fd.staple_end or -1,
        extra_items = fd.extra_items or {},
        extra_item_set = env.build_set(fd.extra_items),
        baggage_train_item = fd.baggage_train_item ~= nil and fd.baggage_train_item or -1,
    }

    local as = mod_config.auto_sell or {}
    local skip_types = as.skip_item_types and env.build_set(as.skip_item_types) or { [20] = true }
    local skip_items = env.build_set(as.skip_items)
    local bt = as.baggage_train_item ~= nil and as.baggage_train_item or _mod.food.baggage_train_item
    if bt and bt >= 0 then
        skip_items[bt] = true
    end
    _mod.auto_sell = {
        value_script = as.value_script,
        sell_factor_script = as.sell_factor_script,
        baggage_train_item = bt,
        skip_item_types = skip_types,
        skip_items = skip_items,
    }

    _mod.hooks = mod_config.hooks or {}
end

local function is_consumable_unit_scaled(item_id)
    if not cfg.is_unit_stacked() then return false, 0 end
    if not env.has_item_property(item_id, env.const.ITP_CONSUMABLE) then return false, 0 end
    local max_ammo = env.op("item_get_max_ammo", item_id) or 0
    if max_ammo <= 0 then return false, 0 end
    return true, max_ammo
end

function compat.get_item_unit_value(item_id, qty)
    if item_id == nil or item_id < 0 or qty == nil or qty <= 0 then
        return 0
    end
    local val = env.item_base_value(item_id)
    local scaled, max_ammo = is_consumable_unit_scaled(item_id)
    if scaled then
        local out = env.int_div(val * qty, max_ammo)
        if val > 0 and out < 1 then
            out = 1
        end
        return out
    end
    return val * qty
end

-- Returns 1 = allowed, -1 = restricted (greyed), 0 = hidden.
function compat.can_switch_inventory_troop(troop_no, _mode)
    if troop_no == nil then return 0 end
    local allowed = false
    for _, rng in ipairs(_mod.companions.ranges) do
        local lo, hi = rng[1], rng[2]
        if lo ~= nil and hi ~= nil and troop_no >= lo and troop_no < hi then
            allowed = true
            break
        end
    end
    if not allowed then
        return 0
    end

    local plvl = env.op("store_character_level", _mod.player_troop) or 0
    local restricted = false

    for _, rule in ipairs(_mod.companions.level_locks) do
        local need_lvl = rule.min_level or rule[1] or 0
        local troops = rule.troops or rule[2] or {}
        for _, tn in ipairs(troops) do
            if troop_no == tn and plvl < need_lvl then
                restricted = true
                break
            end
        end
        if restricted then break end
    end

    if not restricted then
        for _, rule in ipairs(_mod.companions.story_locks) do
            local gv = rule.global
            local target_val = rule.value
            local troops = rule.troops or {}
            if gv and env.gvar(gv) == target_val then
                for _, tn in ipairs(troops) do
                    if troop_no == tn then
                        restricted = true
                        break
                    end
                end
            end
            if restricted then break end
        end
    end

    if restricted then
        return -1
    end
    return 1
end

function compat.get_center_chest_troop(center_no)
    if center_no == nil or center_no < 0 then return -1 end
    local ch = _mod.chest
    local exc = ch.exceptions[center_no]
    if exc ~= nil then
        return exc
    end
    if ch.towns_begin >= 0 and ch.towns_end > ch.towns_begin and ch.town_chest_begin >= 0 then
        if center_no >= ch.towns_begin and center_no < ch.towns_end then
            return ch.town_chest_begin + (center_no - ch.towns_begin)
        end
    end
    if ch.castles_begin >= 0 and ch.castles_end > ch.castles_begin and ch.castle_chest_begin >= 0 then
        if center_no >= ch.castles_begin and center_no < ch.castles_end then
            return ch.castle_chest_begin + (center_no - ch.castles_begin)
        end
    end
    return -1
end

function compat.can_open_fief_chest(center_no)
    if not cfg.is_dynamic() then return false end
    local center = center_no ~= nil and center_no or env.gvar(_mod.chest.current_town_global)
    if center == nil or center < 0 then return false end
    local owner = env.op("party_get_slot", center, _mod.chest.owner_slot)
    if owner ~= _mod.player_troop then return false end
    return compat.get_center_chest_troop(center) >= 0
end

function compat.open_fief_chest(center_no)
    local center = center_no ~= nil and center_no or env.gvar(_mod.chest.current_town_global)
    if not compat.can_open_fief_chest(center) then return false, -1 end
    local chest_trp = compat.get_center_chest_troop(center)
    env.inv().openChest(chest_trp)
    return true, chest_trp
end

function compat.can_open_household_chest(center_no)
    if not cfg.is_dynamic() then return false end
    local ch = _mod.chest
    if ch.household_troop < 0 then return false end
    local center = center_no ~= nil and center_no or env.gvar(ch.current_town_global)
    if center == nil or center < 0 then return false end
    if ch.player_court_global and env.gvar(ch.player_court_global) == center then
        return true
    end
    local spouse = env.op("troop_get_slot", _mod.player_troop, ch.spouse_slot) or 0
    if spouse > 0 then
        local spouse_center = env.op("troop_get_slot", spouse, ch.spouse_center_slot)
        local spouse_state = env.op("troop_get_slot", spouse, ch.spouse_state_slot) or 0
        if spouse_center == center and spouse_state < 1 then
            return true
        end
    end
    return false
end

function compat.open_household_chest(center_no)
    if not compat.can_open_household_chest(center_no) then return false, -1 end
    local inv = env.inv()
    if inv.setLeftTitle then
        inv.setLeftTitle(text.get("wse2_inv_household_chest_title", "Household Chest"))
    end
    inv.openChest(_mod.chest.household_troop)
    return true, _mod.chest.household_troop
end

local function is_sort_food_item(item_id)
    local fd = _mod.food
    if fd.staple_begin >= 0 and fd.staple_end > fd.staple_begin then
        if item_id >= fd.staple_begin and item_id < fd.staple_end then
            return true
        end
    end
    return fd.extra_item_set[item_id] == true
end

function compat.hook_copy_inventory(src_trp, dst_trp)
    if not cfg.is_dynamic() then return true end
    env.inv().copyInventory(dst_trp, src_trp, 2)
    return false
end

function compat.hook_get_troop_item_amount(troop_no, item_id)
    if not cfg.is_dynamic() then return true end
    local cnt = env.op("store_item_kind_count", item_id, troop_no) or 0
    env.reg(0, cnt)
    return false
end

function compat.hook_sort_food(troop_no)
    if not cfg.is_dynamic() then return true end
    if cfg.is_unit_stacked() then
        env.op("troop_sort_inventory", troop_no)
        return false
    end
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
    local write_slot = env.const.NUM_EQUIP_SLOTS
    local inv = env.inv()
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local item_id = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if item_id >= 0 and is_sort_food_item(item_id) then
            if slot ~= write_slot then
                inv.moveSlotItem(troop_no, slot, troop_no, write_slot, 0)
            end
            write_slot = write_slot + 1
        end
    end
    return false
end

local function compute_sell_unit_price(item_id, imod, merch_trp)
    local unit_val
    if _mod.auto_sell.value_script and env.script_no(_mod.auto_sell.value_script) then
        env.call_script(_mod.auto_sell.value_script, item_id, imod)
        unit_val = env.reg(0) or 0
    else
        unit_val = env.item_base_value(item_id)
    end
    if _mod.auto_sell.sell_factor_script and env.script_no(_mod.auto_sell.sell_factor_script) then
        env.call_script(_mod.auto_sell.sell_factor_script, item_id, merch_trp)
        local factor = env.reg(0) or 100
        if factor > 0 and factor ~= 100 then
            unit_val = env.int_div(unit_val * factor, 100)
        end
    end
    return math.max(0, unit_val)
end

local function calc_sell_total(unit_price, item_id, qty)
    local scaled, max_ammo = is_consumable_unit_scaled(item_id)
    if scaled then
        local total = env.int_div(unit_price * qty, max_ammo)
        if unit_price > 0 and total < 1 then total = 1 end
        return total
    end
    return unit_price * qty
end

function compat.auto_sell(src_trp, merch_trp)
    if not cfg.is_dynamic() then return true end
    local inv = env.inv()
    local cap = env.op("troop_get_inventory_capacity", src_trp) or env.const.NUM_EQUIP_SLOTS
    local total_sold_gold = 0
    local as = _mod.auto_sell

    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local item_id = env.op("troop_get_inventory_slot", src_trp, slot) or -1
        if item_id >= 0 and not as.skip_items[item_id] then
            local itype = env.op("item_get_type", item_id) or -1
            if not as.skip_item_types[itype] then
                local imod = env.op("troop_get_inventory_slot_modifier", src_trp, slot) or 0
                local locked = inv.isItemLocked and inv.isItemLocked(item_id, imod)
                if locked == 0 or locked == false or locked == nil then
                    local qty = inv.slotGetQuantity(src_trp, slot) or 0
                    if qty > 0 then
                        local merch_gold = env.op("store_troop_gold", merch_trp) or 0
                        local unit_price = compute_sell_unit_price(item_id, imod, merch_trp)
                        local total_price = calc_sell_total(unit_price, item_id, qty)
                        local sell_qty = 0
                        if total_price <= merch_gold then
                            sell_qty = qty
                        elseif qty > 1 and total_price > 0 then
                            sell_qty = math.min(qty, env.int_div(merch_gold * qty, total_price))
                            if sell_qty > 0 then
                                total_price = calc_sell_total(unit_price, item_id, sell_qty)
                            end
                        end
                        if sell_qty > 0 and total_price <= merch_gold then
                            local landed = inv.moveSlotItem(src_trp, slot, merch_trp, -1, sell_qty)
                            if landed ~= nil and landed >= 0 then
                                if total_price > 0 then
                                    env.op("troop_remove_gold", merch_trp, total_price)
                                    env.op("troop_add_gold", src_trp, total_price)
                                    total_sold_gold = total_sold_gold + total_price
                                end
                            end
                        end
                    end
                end
            end
        end
    end

    env.reg(0, total_sold_gold)
    return false
end

function compat.budget_count_inputs(troop_no, item1, need1, item2, need2)
    local inv = env.inv()
    local c1, c2 = 0, 0
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if it == item1 or it == item2 then
            local qty = cfg.is_dynamic() and (inv.slotGetQuantity(troop_no, slot) or 0) or 1
            local scaled, max_ammo = is_consumable_unit_scaled(it)
            if scaled then
                qty = env.int_div(qty, max_ammo)
            end
            if it == item1 then
                c1 = math.min(c1 + qty, need1)
            elseif it == item2 then
                c2 = math.min(c2 + qty, need2)
            end
        end
    end
    return c1, c2
end

function compat.budget_remove_inputs(troop_no, item1, count1, item2, count2)
    local function scaled_remove(item_id, count)
        if item_id == nil or item_id < 0 or count == nil or count <= 0 then return end
        local rem = count
        if cfg.is_dynamic() then
            local scaled, max_ammo = is_consumable_unit_scaled(item_id)
            if scaled then
                rem = rem * max_ammo
            end
        end
        env.op("troop_remove_items", troop_no, item_id, rem)
    end
    scaled_remove(item1, count1)
    scaled_remove(item2, count2)
    return true
end

function compat.retirement_inventory_value(troop_no)
    local inv = env.inv()
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
    local sum = 0
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local item_id = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if item_id >= 0 then
            if cfg.is_dynamic() then
                local qty = inv.slotGetQuantity(troop_no, slot) or 0
                sum = sum + compat.get_item_unit_value(item_id, qty)
            else
                sum = sum + env.item_base_value(item_id)
            end
        end
    end
    return sum
end

function compat.auction_stock_value(item_id, raw_val, qty)
    local val = raw_val or 0
    if cfg.is_dynamic() then
        val = val * (qty or 1)
        local scaled, max_ammo = is_consumable_unit_scaled(item_id)
        if scaled then
            val = env.int_div(val, max_ammo)
        end
    end
    return env.int_div(val, 1200)
end

function compat.village_take_food_halve(village_troop, slot_no)
    if not cfg.is_dynamic() then
        env.op("troop_set_inventory_slot", village_troop, slot_no, -1)
        return 0
    end
    local item_id = env.op("troop_get_inventory_slot", village_troop, slot_no) or -1
    if item_id < 0 then return 0 end
    local qty = env.inv().slotGetQuantity(village_troop, slot_no) or 0
    if qty <= 0 then return 0 end
    local remove_qty = math.max(1, env.int_div(qty, 2))
    local rem = env.inv().slotAddQuantity(village_troop, slot_no, -remove_qty)
    return rem or math.max(0, qty - remove_qty)
end

function compat.u_key_copy(src_trp, dst_trp)
    if not cfg.is_dynamic() then return false end
    env.inv().copyInventory(dst_trp, src_trp, 0)
    return true
end

function compat.install_hooks(mod_config)
    local hooks = (mod_config and mod_config.hooks) or _mod.hooks or {}
    if hooks.copy_inventory ~= false then
        env.hook_script(hooks.copy_inventory or "copy_inventory", compat.hook_copy_inventory)
    end
    if hooks.get_troop_item_amount ~= false then
        env.hook_script(hooks.get_troop_item_amount or "get_troop_item_amount", compat.hook_get_troop_item_amount)
    end
    if hooks.sort_food ~= false then
        env.hook_script(hooks.sort_food or "sort_food", compat.hook_sort_food)
    end
    if hooks.auto_sell ~= false then
        env.hook_script(hooks.auto_sell or "auto_sell", compat.auto_sell)
    end
end

function compat.register_handlers(handlers)
    handlers.get_item_unit_value = function(item_id, qty)
        return true, compat.get_item_unit_value(item_id, qty)
    end
    handlers.get_center_chest_troop = function(center_no)
        local t = compat.get_center_chest_troop(center_no)
        return t >= 0, t
    end
    handlers.can_open_fief_chest = function(center_no)
        local ok = compat.can_open_fief_chest(center_no)
        return ok, ok and 1 or 0
    end
    handlers.open_fief_chest = function(center_no)
        local ok, trp = compat.open_fief_chest(center_no)
        return ok, trp
    end
    handlers.can_open_household_chest = function(center_no)
        local ok = compat.can_open_household_chest(center_no)
        return ok, ok and 1 or 0
    end
    handlers.open_household_chest = function(center_no)
        local ok, trp = compat.open_household_chest(center_no)
        return ok, trp
    end
    handlers.budget_count_inputs = function(troop_no, item1, need1, item2, need2)
        local c1, c2 = compat.budget_count_inputs(troop_no, item1, need1, item2, need2)
        env.reg(1, c1)
        env.reg(2, c2)
        return true, c1
    end
    handlers.budget_remove_inputs = function(troop_no, item1, count1, item2, count2)
        return compat.budget_remove_inputs(troop_no, item1, count1, item2, count2)
    end
    handlers.retirement_inventory_value = function(troop_no)
        return true, compat.retirement_inventory_value(troop_no)
    end
    handlers.retirement_slot_value = function(troop_no, slot_no)
        if not cfg.is_dynamic() then return false end
        local item_id = env.op("troop_get_inventory_slot", troop_no, slot_no) or -1
        if item_id < 0 then return true, 0 end
        local qty = env.inv().slotGetQuantity(troop_no, slot_no) or 0
        return true, compat.get_item_unit_value(item_id, qty)
    end
    handlers.barter_item_value = function(item_id, qty)
        return true, compat.get_item_unit_value(item_id, qty)
    end
    handlers.barter_slot_value = function(troop_no, slot_no)
        if not cfg.is_dynamic() then return false end
        local item_id = env.op("troop_get_inventory_slot", troop_no, slot_no) or -1
        if item_id < 0 then return true, 0 end
        local qty = env.inv().slotGetQuantity(troop_no, slot_no) or 0
        return true, compat.get_item_unit_value(item_id, qty)
    end
    handlers.auction_stock_value = function(item_id, raw_val, qty)
        return true, compat.auction_stock_value(item_id, raw_val, qty)
    end
    handlers.auction_slot_value = function(troop_no, slot_no, raw_val)
        if not cfg.is_dynamic() then return false end
        local item_id = env.op("troop_get_inventory_slot", troop_no, slot_no) or -1
        if item_id < 0 then return true, 0 end
        local qty = env.inv().slotGetQuantity(troop_no, slot_no) or 0
        return true, compat.auction_stock_value(item_id, raw_val, qty)
    end
    handlers.village_take_food_halve = function(village_troop, slot_no)
        return true, compat.village_take_food_halve(village_troop, slot_no)
    end
    handlers.u_key_copy = function(src_trp, dst_trp)
        return compat.u_key_copy(src_trp, dst_trp)
    end
end

return compat
