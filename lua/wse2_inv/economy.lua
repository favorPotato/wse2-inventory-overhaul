local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local mobility = require("wse2_inv.mobility")

local economy = {}

local ARMOR_TYPE_WEIGHTS = {
    { 13, 16 },
    { 12, 16 },
    { 14, 8 },
    { 15, 4 },
}
local ARMOR_WEIGHT_SUM = 44

local WEAPON_TYPE_WEIGHTS = {
    { 2, 9 },
    { 3, 4 },
    { 4, 4 },
    { 7, 8 },
    { 8, 5 },
    { 9, 3 },
    { 10, 2 },
    { 5, 3 },
    { 6, 2 },
}
local WEAPON_WEIGHT_SUM = 40

local _mod = {
    trade_goods_begin = -1,
    trade_goods_end = -1,
    extra_food_set = {},
    towns_begin = -1,
    towns_end = -1,
    villages_begin = -1,
    villages_end = -1,
    slot_party_prosperity = 50,
    slot_party_besieged_by = 54,
    slot_village_state = 35,
    slot_village_infested = 39,
    slot_center_original_faction = 61,
    slot_town_weaponsmith = 21,
    slot_town_armorer = 22,
    slot_town_goods_merchant = 23,
    slot_town_horse_merchant = 24,
    slot_village_elder = 25,
    slot_troop_goods_clean_hour = 5400,
    special_merchants = {},
    get_surplus = nil,
}

function economy.configure(mod_config)
    mod_config = mod_config or {}
    local ec = mod_config.economy or {}
    local fd = mod_config.food or {}
    local ch = mod_config.chest or {}
    _mod.trade_goods_begin = ec.trade_goods_begin ~= nil and ec.trade_goods_begin or -1
    _mod.trade_goods_end = ec.trade_goods_end ~= nil and ec.trade_goods_end or -1
    _mod.extra_food_set = env.build_set(fd.extra_items)
    _mod.towns_begin = ec.towns_begin ~= nil and ec.towns_begin or (ch.towns_begin ~= nil and ch.towns_begin or -1)
    _mod.towns_end = ec.towns_end ~= nil and ec.towns_end or (ch.towns_end ~= nil and ch.towns_end or -1)
    _mod.villages_begin = ec.villages_begin ~= nil and ec.villages_begin or -1
    _mod.villages_end = ec.villages_end ~= nil and ec.villages_end or -1
    _mod.slot_party_prosperity = ec.slot_party_prosperity ~= nil and ec.slot_party_prosperity or 50
    _mod.slot_party_besieged_by = ec.slot_party_besieged_by ~= nil and ec.slot_party_besieged_by or 54
    _mod.slot_village_state = ec.slot_village_state ~= nil and ec.slot_village_state or 35
    _mod.slot_village_infested = ec.slot_village_infested ~= nil and ec.slot_village_infested or 39
    _mod.slot_center_original_faction = ec.slot_center_original_faction ~= nil and ec.slot_center_original_faction or 61
    _mod.slot_town_weaponsmith = ec.slot_town_weaponsmith ~= nil and ec.slot_town_weaponsmith or 21
    _mod.slot_town_armorer = ec.slot_town_armorer ~= nil and ec.slot_town_armorer or 22
    _mod.slot_town_goods_merchant = ec.slot_town_goods_merchant ~= nil and ec.slot_town_goods_merchant or 23
    _mod.slot_town_horse_merchant = ec.slot_town_horse_merchant ~= nil and ec.slot_town_horse_merchant or 24
    _mod.slot_village_elder = ec.slot_village_elder ~= nil and ec.slot_village_elder or 25
    _mod.slot_troop_goods_clean_hour = mod_config.slot_troop_goods_clean_hour ~= nil and mod_config.slot_troop_goods_clean_hour
        or (ec.slot_troop_goods_clean_hour ~= nil and ec.slot_troop_goods_clean_hour or 5400)
    _mod.special_merchants = ec.special_merchants or mod_config.special_merchants or {}
    _mod.get_surplus = ec.get_surplus
end

local function lerp(lo, hi, p_norm)
    return lo + env.int_div((hi - lo) * p_norm, 100)
end

local function set_troop_gold(troop_no, target)
    target = math.max(0, math.floor(target))
    local cur = env.op("store_troop_gold", troop_no) or 0
    if cur > target then
        env.op("troop_remove_gold", troop_no, cur - target)
    elseif target > cur then
        env.op("troop_add_gold", troop_no, target - cur)
    end
end

local function is_food_item(item_id)
    if _mod.extra_food_set[item_id] then return true end
    return env.has_item_property(item_id, env.const.ITP_FOOD)
end

local function select_town_faction(town_no)
    if cfg.get("inv_shop_use_current_faction") == 1 then
        return env.op("store_faction_of_party", town_no) or 0
    end
    return env.op("party_get_slot", town_no, _mod.slot_center_original_faction) or 0
end

local function get_item_surplus(center_no, item_id)
    if type(_mod.get_surplus) == "function" then
        return _mod.get_surplus(center_no, item_id) or 0
    end
    if env.script_no("center_get_production") and env.script_no("center_get_consumption") then
        env.call_script("center_get_production", center_no, item_id)
        local prod = env.reg(0) or 0
        env.call_script("center_get_consumption", center_no, item_id)
        local cons = env.reg(0) or 0
        return prod - cons
    end
    return 0
end

function economy.calc_prosperity_norm(center_no)
    local p_max = cfg.get("inv_shop_prosperity_max")
    if p_max <= 0 then p_max = 100 end
    local prosp = env.op("party_get_slot", center_no, _mod.slot_party_prosperity) or 0
    return env.clamp(env.int_div(prosp * 100, p_max), 0, 100)
end

function economy.apply_gold_floor(merch_trp, center_no)
    if cfg.get("inv_shop_min_gold_enabled") ~= 1 then return end
    local p_norm = economy.calc_prosperity_norm(center_no)
    local base = cfg.get("inv_shop_min_gold_base")
    local max_g = cfg.get("inv_shop_min_gold_max")
    local floor_gold = math.max(0, lerp(base, max_g, p_norm))
    local cur = env.op("store_troop_gold", merch_trp) or 0
    if floor_gold > cur then
        env.op("troop_add_gold", merch_trp, floor_gold - cur)
    end
end

function economy.count_used_slots(troop_no)
    local used = 0
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if it >= 0 then
            used = used + 1
        end
    end
    return used
end

local function normalize_protected_set(protected)
    local s = {}
    if type(protected) == "number" and protected >= 0 then
        s[protected] = true
    elseif type(protected) == "table" then
        for k, v in pairs(protected) do
            if type(k) == "number" and v == true then
                s[k] = true
            elseif type(v) == "number" and v >= 0 then
                s[v] = true
            end
        end
    end
    return s
end

function economy.trim_merchant_to_target(merch_trp, target, protected_items)
    target = math.max(0, math.floor(target or 0))
    local prot = normalize_protected_set(protected_items)
    env.op("troop_sort_inventory", merch_trp)
    local used = economy.count_used_slots(merch_trp)
    if used <= target then return end
    local to_drop = used - target
    local inv = env.inv()
    local cap = env.op("troop_get_inventory_capacity", merch_trp) or env.const.NUM_EQUIP_SLOTS
    for slot = cap - 1, env.const.NUM_EQUIP_SLOTS, -1 do
        if to_drop <= 0 then break end
        local it = env.op("troop_get_inventory_slot", merch_trp, slot) or -1
        if it >= 0 and not prot[it] then
            inv.slotSetQuantity(merch_trp, slot, 0)
            to_drop = to_drop - 1
        end
    end
    env.op("troop_sort_inventory", merch_trp)
end

local function get_item_packs(merch_trp, item_id, stack_on)
    local inv = env.inv()
    local total = 0
    local cap = env.op("troop_get_inventory_capacity", merch_trp) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        if (env.op("troop_get_inventory_slot", merch_trp, slot) or -1) == item_id then
            total = total + (inv.slotGetQuantity(merch_trp, slot) or 0)
        end
    end
    if stack_on and env.has_item_property(item_id, env.const.ITP_CONSUMABLE) then
        local max_ammo = env.op("item_get_max_ammo", item_id) or 0
        if max_ammo > 0 then
            total = env.int_div(total, max_ammo)
        end
    end
    return total
end

local function trim_item_to_packs(merch_trp, item_id, target_packs, stack_on)
    target_packs = math.max(0, target_packs)
    local target_qty = target_packs
    if stack_on and env.has_item_property(item_id, env.const.ITP_CONSUMABLE) then
        local max_ammo = env.op("item_get_max_ammo", item_id) or 0
        if max_ammo > 0 then
            target_qty = target_packs * max_ammo
        end
    end
    local inv = env.inv()
    local cur_qty = 0
    local cap = env.op("troop_get_inventory_capacity", merch_trp) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        if (env.op("troop_get_inventory_slot", merch_trp, slot) or -1) == item_id then
            cur_qty = cur_qty + (inv.slotGetQuantity(merch_trp, slot) or 0)
        end
    end
    if cur_qty <= target_qty then return end
    local excess = cur_qty - target_qty
    for slot = cap - 1, env.const.NUM_EQUIP_SLOTS, -1 do
        if excess <= 0 then break end
        if (env.op("troop_get_inventory_slot", merch_trp, slot) or -1) == item_id then
            local q = inv.slotGetQuantity(merch_trp, slot) or 0
            if excess >= q then
                inv.slotSetQuantity(merch_trp, slot, 0)
                excess = excess - q
            else
                inv.slotSetQuantity(merch_trp, slot, q - excess)
                excess = 0
            end
        end
    end
end

function economy.goods_restock_common(center_no, merch_trp, is_village)
    if _mod.trade_goods_begin < 0 or _mod.trade_goods_end <= _mod.trade_goods_begin then
        return false
    end
    local p_norm = economy.calc_prosperity_norm(center_no)
    local stack_on = cfg.is_unit_stacked()
    local food_min = cfg.get("inv_shop_food_min_units")
    local food_max = cfg.get("inv_shop_food_max_units")
    local lux_thresh = cfg.get("inv_shop_luxury_price_threshold")
    local bulk_prod_min = cfg.get("inv_shop_bulk_prod_min")
    local bulk_prod_max = cfg.get("inv_shop_bulk_prod_max")
    local lux_prod_min = cfg.get("inv_shop_luxury_prod_min")
    local lux_prod_max = cfg.get("inv_shop_luxury_prod_max")
    local lux_nonprod_max = cfg.get("inv_shop_luxury_nonprod_max")

    local allow_packs_map = {}

    for it = _mod.trade_goods_begin, _mod.trade_goods_end - 1 do
        allow_packs_map[it] = 0
        if env.has_item_property(it, env.const.ITP_MERCHANDISE) then
            local surplus = get_item_surplus(center_no, it)
            local target_packs
            if is_food_item(it) then
                local target_units = lerp(food_min, food_max, p_norm)
                if surplus > 0 then
                    local bonus = math.max(0, food_max - target_units)
                    target_units = math.min(food_max, target_units + env.int_div(bonus, 2))
                end
                if is_village then
                    target_units = env.int_div(target_units * 2, 3)
                end
                target_packs = 1
                if env.has_item_property(it, env.const.ITP_CONSUMABLE) then
                    local max_ammo = env.op("item_get_max_ammo", it) or 0
                    if max_ammo > 0 then
                        target_packs = math.max(1, env.int_div(target_units, max_ammo))
                    end
                end
            else
                local base_val = env.item_raw_value(it)
                if base_val < lux_thresh then
                    if is_village then
                        target_packs = surplus > 0 and lerp(4, 10, p_norm) or lerp(0, 2, p_norm)
                    else
                        target_packs = surplus > 0 and lerp(bulk_prod_min, bulk_prod_max, p_norm) or lerp(1, 4, p_norm)
                    end
                else
                    if is_village then
                        target_packs = surplus > 0 and lerp(1, 2, p_norm) or lerp(0, 1, p_norm)
                    else
                        target_packs = surplus > 0 and lerp(lux_prod_min, lux_prod_max, p_norm) or lerp(0, lux_nonprod_max, p_norm)
                    end
                end
            end

            target_packs = math.max(0, target_packs)
            local cur_packs = get_item_packs(merch_trp, it, stack_on)
            local allow_packs = target_packs

            if cur_packs > target_packs + 2 then
                local shave = math.max(1, env.int_div(cur_packs - target_packs, 2))
                local after_shave = cur_packs - shave
                trim_item_to_packs(merch_trp, it, after_shave, stack_on)
                allow_packs = math.max(target_packs, after_shave)
            elseif cur_packs > target_packs then
                allow_packs = cur_packs
            end

            if cur_packs >= target_packs then
                env.op("set_item_probability_in_merchandise", it, 0)
            end
            allow_packs_map[it] = allow_packs
        end
    end

    local add_count = is_village and lerp(2, 10, p_norm) or lerp(14, 36, p_norm)
    if add_count > 0 then
        env.op("troop_add_merchandise", merch_trp, env.const.ITEM_TYPE_GOODS, add_count)
    end

    for it = _mod.trade_goods_begin, _mod.trade_goods_end - 1 do
        if env.has_item_property(it, env.const.ITP_MERCHANDISE) then
            local allow_packs = allow_packs_map[it] or 0
            local cur_packs = get_item_packs(merch_trp, it, stack_on)
            if cur_packs > allow_packs then
                trim_item_to_packs(merch_trp, it, allow_packs, stack_on)
            end
        end
    end

    env.op("troop_sort_inventory", merch_trp)
    return true
end

function economy.refresh_goods_merchant(town_no)
    if not cfg.is_dynamic() then return false end
    if (env.op("party_get_slot", town_no, _mod.slot_party_besieged_by) or -1) ~= -1 then
        return false
    end
    local merch_trp = env.op("party_get_slot", town_no, _mod.slot_town_goods_merchant) or -1
    if merch_trp < 0 then return false end

    local now = env.get_current_hours()
    local last_clean = env.op("troop_get_slot", merch_trp, _mod.slot_troop_goods_clean_hour) or 0
    if last_clean == 0 or (now - last_clean + 1) >= env.const.WEEK_HOURS then
        local inv = env.inv()
        local cap = env.op("troop_get_inventory_capacity", merch_trp) or env.const.NUM_EQUIP_SLOTS
        for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
            local it = env.op("troop_get_inventory_slot", merch_trp, slot) or -1
            if it >= 0 and (it < _mod.trade_goods_begin or it >= _mod.trade_goods_end) then
                inv.slotSetQuantity(merch_trp, slot, 0)
            end
        end
        env.op("troop_set_slot", merch_trp, _mod.slot_troop_goods_clean_hour, now + 1)
    end

    economy.goods_restock_common(town_no, merch_trp, false)
    economy.apply_gold_floor(merch_trp, town_no)
    return true
end

function economy.refresh_armor_merchant(town_no)
    if not cfg.is_dynamic() then return false end
    if (env.op("party_get_slot", town_no, _mod.slot_party_besieged_by) or -1) ~= -1 then
        return false
    end
    local merch_trp = env.op("party_get_slot", town_no, _mod.slot_town_armorer) or -1
    if merch_trp < 0 then return false end
    local fac = select_town_faction(town_no)
    env.op("troop_clear_inventory", merch_trp)
    local target = math.max(1, cfg.get("inv_shop_armor_target"))
    for _, pair in ipairs(ARMOR_TYPE_WEIGHTS) do
        local qty = math.max(1, env.int_div(target * pair[2], ARMOR_WEIGHT_SUM))
        env.op("troop_add_merchandise_with_faction", merch_trp, fac, pair[1], qty)
    end
    env.op("troop_sort_inventory", merch_trp)
    economy.apply_gold_floor(merch_trp, town_no)
    return true
end

function economy.refresh_weapon_merchant(town_no)
    if not cfg.is_dynamic() then return false end
    if (env.op("party_get_slot", town_no, _mod.slot_party_besieged_by) or -1) ~= -1 then
        return false
    end
    local merch_trp = env.op("party_get_slot", town_no, _mod.slot_town_weaponsmith) or -1
    if merch_trp < 0 then return false end
    local fac = select_town_faction(town_no)
    env.op("troop_clear_inventory", merch_trp)
    local target = math.max(1, cfg.get("inv_shop_weapon_target"))
    for _, pair in ipairs(WEAPON_TYPE_WEIGHTS) do
        local qty = math.max(1, env.int_div(target * pair[2], WEAPON_WEIGHT_SUM))
        env.op("troop_add_merchandise_with_faction", merch_trp, fac, pair[1], qty)
    end
    env.op("troop_sort_inventory", merch_trp)
    economy.apply_gold_floor(merch_trp, town_no)
    return true
end

local function enable_horse_class(target_class)
    local classes = mobility.ensure_horse_classes()
    env.op("reset_item_probabilities", 0)
    local num_items = env.get_num_items()
    for it = 0, num_items - 1 do
        if env.op("item_get_type", it) == env.const.ITEM_TYPE_HORSE and classes[it] == target_class then
            env.op("set_item_probability_in_merchandise", it, 100)
        end
    end
end

local function count_horse_class_in_troop(merch_trp, target_class)
    local classes = mobility.ensure_horse_classes()
    local inv = env.inv()
    local total = 0
    local cap = env.op("troop_get_inventory_capacity", merch_trp) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", merch_trp, slot) or -1
        if it >= 0 and classes[it] == target_class then
            total = total + (inv.slotGetQuantity(merch_trp, slot) or 0)
        end
    end
    return total
end

function economy.refresh_horse_merchant(town_no)
    if not cfg.is_dynamic() then return false end
    if (env.op("party_get_slot", town_no, _mod.slot_party_besieged_by) or -1) ~= -1 then
        return false
    end
    mobility.ensure_horse_classes()
    local merch_trp = env.op("party_get_slot", town_no, _mod.slot_town_horse_merchant) or -1
    if merch_trp < 0 then return false end
    local fac = select_town_faction(town_no)
    env.op("troop_clear_inventory", merch_trp)
    local p_norm = economy.calc_prosperity_norm(town_no)

    local war_target = math.max(0, lerp(cfg.get("inv_shop_horse_war_min"), cfg.get("inv_shop_horse_war_max"), p_norm))
    local light_target = math.max(0, lerp(cfg.get("inv_shop_horse_light_min"), cfg.get("inv_shop_horse_light_max"), p_norm))
    local pack_target = math.max(0, lerp(cfg.get("inv_shop_horse_pack_min"), cfg.get("inv_shop_horse_pack_max"), p_norm))

    if war_target > 0 then
        enable_horse_class(env.const.HORSE_CLASS_WAR)
        env.op("troop_add_merchandise_with_faction", merch_trp, fac, env.const.ITEM_TYPE_HORSE, war_target)
        local got = count_horse_class_in_troop(merch_trp, env.const.HORSE_CLASS_WAR)
        if got < war_target then
            env.op("troop_add_merchandise", merch_trp, env.const.ITEM_TYPE_HORSE, war_target - got)
        end
    end

    if light_target > 0 then
        enable_horse_class(env.const.HORSE_CLASS_LIGHT)
        env.op("troop_add_merchandise_with_faction", merch_trp, fac, env.const.ITEM_TYPE_HORSE, light_target)
        local got = count_horse_class_in_troop(merch_trp, env.const.HORSE_CLASS_LIGHT)
        if got < light_target then
            env.op("troop_add_merchandise", merch_trp, env.const.ITEM_TYPE_HORSE, light_target - got)
        end
    end

    if pack_target > 0 then
        enable_horse_class(env.const.HORSE_CLASS_PACK)
        env.op("troop_add_merchandise", merch_trp, env.const.ITEM_TYPE_HORSE, pack_target)
    end

    env.op("reset_item_probabilities", 100)
    env.op("troop_sort_inventory", merch_trp)
    economy.apply_gold_floor(merch_trp, town_no)
    return true
end

function economy.refresh_village_merchant(village_no)
    if not cfg.is_dynamic() then return false end
    if (env.op("party_get_slot", village_no, _mod.slot_village_state) or 0) ~= 0 then
        return false
    end
    if (env.op("party_get_slot", village_no, _mod.slot_village_infested) or 0) ~= 0 then
        return false
    end
    local elder = env.op("party_get_slot", village_no, _mod.slot_village_elder) or -1
    if elder < 0 then return false end
    economy.goods_restock_common(village_no, elder, true)
    return true
end

function economy.refresh_special_merchant(merch_trp, target_slots, protected_items, refill_goods)
    if not cfg.is_dynamic() then return false end
    economy.trim_merchant_to_target(merch_trp, target_slots, protected_items)
    if refill_goods then
        local used = economy.count_used_slots(merch_trp)
        if used < target_slots then
            env.op("troop_add_merchandise", merch_trp, env.const.ITEM_TYPE_GOODS, target_slots - used)
            env.op("troop_sort_inventory", merch_trp)
        end
    end
    return true
end

function economy.daily_maintenance()
    if not cfg.is_dynamic() then return false end
    for _, spec in ipairs(_mod.special_merchants) do
        if spec.troop ~= nil and spec.target_slots ~= nil then
            economy.refresh_special_merchant(spec.troop, spec.target_slots, spec.protected_items, spec.refill_goods)
        end
    end
    return true
end

local function calc_buy_delta(item_id, enc_party)
    if is_food_item(item_id) then
        if _mod.villages_begin >= 0 and _mod.villages_end > _mod.villages_begin
            and enc_party ~= nil and enc_party >= _mod.villages_begin and enc_party < _mod.villages_end then
            return cfg.get("inv_shop_staple_buy_step_village")
        end
        return cfg.get("inv_shop_staple_buy_step_town")
    end
    local base_val = env.item_raw_value(item_id)
    local lux_thresh = cfg.get("inv_shop_luxury_price_threshold")
    if base_val < lux_thresh then
        return cfg.get("inv_shop_bulk_buy_step")
    end
    local step = cfg.get("inv_shop_luxury_buy_step")
    local extra_base = cfg.get("inv_shop_luxury_extra_base")
    local extra_div = math.max(1, cfg.get("inv_shop_luxury_extra_div"))
    local extra = math.max(0, base_val - extra_base)
    return step + env.int_div(extra, extra_div)
end

local function calc_sell_delta(item_id, orig_delta)
    if is_food_item(item_id) then
        return orig_delta or 0
    end
    local base_val = env.item_raw_value(item_id)
    local lux_thresh = cfg.get("inv_shop_luxury_price_threshold")
    if base_val < lux_thresh then
        return cfg.get("inv_shop_bulk_sell_step")
    end
    local step = cfg.get("inv_shop_luxury_sell_step")
    local extra_base = cfg.get("inv_shop_luxury_extra_base")
    local extra_div = math.max(1, cfg.get("inv_shop_luxury_extra_div"))
    local extra = math.max(0, base_val - extra_base)
    return step + env.int_div(extra, extra_div)
end

function economy.adjust_buy_price(item_id, is_alt_flag, cur_price, orig_delta, enc_party)
    if not cfg.is_dynamic() then
        return cur_price + (orig_delta or 0)
    end
    local delta = calc_buy_delta(item_id, enc_party)
    if is_alt_flag ~= 0 and is_alt_flag ~= false and is_alt_flag ~= nil then
        delta = math.max(1, env.int_div(delta * 3, 2))
    end
    return cur_price + delta
end

function economy.adjust_sell_price(item_id, is_alt_flag, cur_price, orig_delta)
    if not cfg.is_dynamic() then
        return cur_price - (orig_delta or 0)
    end
    if is_food_item(item_id) then
        return cur_price - (orig_delta or 0)
    end
    local delta = calc_sell_delta(item_id, orig_delta)
    if is_alt_flag ~= 0 and is_alt_flag ~= false and is_alt_flag ~= nil then
        delta = math.max(1, env.int_div(delta * 2, 3))
    end
    return cur_price - delta
end

economy.set_troop_gold = set_troop_gold

function economy.register_handlers(handlers)
    handlers.econ_calc_pnorm = function(center_no)
        return true, economy.calc_prosperity_norm(center_no)
    end
    handlers.econ_apply_gold_floor = function(merch_trp, center_no)
        economy.apply_gold_floor(merch_trp, center_no)
        return true
    end
    handlers.econ_refresh_goods = function(town_no)
        return economy.refresh_goods_merchant(town_no)
    end
    handlers.econ_refresh_armor = function(town_no)
        return economy.refresh_armor_merchant(town_no)
    end
    handlers.econ_refresh_armor_all = function(towns_begin, towns_end)
        if not cfg.is_dynamic() then return false end
        local lo = towns_begin ~= nil and towns_begin or _mod.towns_begin
        local hi = towns_end ~= nil and towns_end or _mod.towns_end
        if lo < 0 or hi <= lo then return false end
        for t = lo, hi - 1 do
            economy.refresh_armor_merchant(t)
        end
        return true
    end
    handlers.econ_refresh_weapon = function(town_no)
        return economy.refresh_weapon_merchant(town_no)
    end
    handlers.econ_refresh_weapon_all = function(towns_begin, towns_end)
        if not cfg.is_dynamic() then return false end
        local lo = towns_begin ~= nil and towns_begin or _mod.towns_begin
        local hi = towns_end ~= nil and towns_end or _mod.towns_end
        if lo < 0 or hi <= lo then return false end
        for t = lo, hi - 1 do
            economy.refresh_weapon_merchant(t)
        end
        return true
    end
    handlers.econ_refresh_horse = function(town_no)
        return economy.refresh_horse_merchant(town_no)
    end
    handlers.econ_refresh_horse_all = function(towns_begin, towns_end)
        if not cfg.is_dynamic() then return false end
        local lo = towns_begin ~= nil and towns_begin or _mod.towns_begin
        local hi = towns_end ~= nil and towns_end or _mod.towns_end
        if lo < 0 or hi <= lo then return false end
        for t = lo, hi - 1 do
            economy.refresh_horse_merchant(t)
        end
        return true
    end
    handlers.econ_refresh_village = function(village_no)
        return economy.refresh_village_merchant(village_no)
    end
    handlers.econ_refresh_special = function(merch_trp, target_slots, protected_item, refill_goods)
        return economy.refresh_special_merchant(
            merch_trp,
            target_slots,
            (protected_item ~= nil and protected_item >= 0) and protected_item or nil,
            refill_goods == 1 or refill_goods == true
        )
    end
    handlers.econ_daily_maintenance = function()
        return economy.daily_maintenance()
    end
    handlers.econ_buy_price = function(item_id, is_alt_flag, cur_price, orig_delta, enc_party)
        if not cfg.is_dynamic() then return false end
        local enc = enc_party ~= nil and enc_party or env.gvar("g_encountered_party")
        return true, economy.adjust_buy_price(item_id, is_alt_flag, cur_price, orig_delta, enc)
    end
    handlers.econ_sell_price = function(item_id, is_alt_flag, cur_price, orig_delta)
        if not cfg.is_dynamic() or is_food_item(item_id) then return false end
        return true, economy.adjust_sell_price(item_id, is_alt_flag, cur_price, orig_delta)
    end
end

return economy
