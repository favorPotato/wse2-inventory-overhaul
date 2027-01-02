local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")
local mobility = require("wse2_inv.mobility")

local food = {}

local FOOD_WARN_DAYS = 3

local _mod = {
    player_troop = 0,
    main_party = 0,
    staple_begin = -1,
    staple_end = -1,
    extra_item_set = {},
    baggage_train_item = -1,
    slot_item_food_bonus = 1,
    food_morale_mul = 3,
    default_interval_hours = 12,
    calc_daily_food_consumption = nil,
}

local _food_cache = {}

function food.configure(mod_config)
    mod_config = mod_config or {}
    local fd = mod_config.food or {}
    _mod.player_troop = mod_config.player_troop or 0
    _mod.main_party = mod_config.main_party or 0
    _mod.staple_begin = fd.staple_begin ~= nil and fd.staple_begin or -1
    _mod.staple_end = fd.staple_end ~= nil and fd.staple_end or -1
    _mod.extra_item_set = env.build_set(fd.extra_items)
    _mod.baggage_train_item = fd.baggage_train_item ~= nil and fd.baggage_train_item or -1
    _mod.slot_item_food_bonus = fd.slot_item_food_bonus ~= nil and fd.slot_item_food_bonus or 1
    _mod.food_morale_mul = fd.food_morale_mul ~= nil and fd.food_morale_mul or 3
    _mod.default_interval_hours = fd.interval_hours ~= nil and math.max(1, fd.interval_hours) or 12
    _mod.calc_daily_food_consumption = mod_config.calc_daily_food_consumption
    food.reset()
end

function food.reset()
    _food_cache = {}
end

function food.get_cache()
    return _food_cache
end

function food.is_edible(item_id, include_baggage)
    if item_id == nil or item_id < 0 then return false end
    if _mod.staple_begin >= 0 and _mod.staple_end > _mod.staple_begin then
        if item_id >= _mod.staple_begin and item_id < _mod.staple_end then
            return true
        end
    end
    if _mod.extra_item_set[item_id] then
        return true
    end
    if include_baggage ~= false and _mod.baggage_train_item >= 0 and item_id == _mod.baggage_train_item then
        return true
    end
    return false
end

local function compute_consumption()
    local interval_hours = _mod.default_interval_hours
    if type(_mod.calc_daily_food_consumption) == "function" then
        local r1, r2 = _mod.calc_daily_food_consumption({
            main_party = _mod.main_party,
            player_troop = _mod.player_troop,
            interval_hours = interval_hours,
        })
        if type(r1) == "table" then
            interval_hours = math.max(1, r1.interval_hours or interval_hours)
            if r1.needed ~= nil then
                local needed = math.max(0, math.floor(r1.needed))
                local daily = r1.daily
                if daily == nil then
                    if needed <= 0 then
                        daily = 0
                    elseif 24 % interval_hours == 0 then
                        daily = needed * (24 / interval_hours)
                    else
                        daily = math.max(1, env.int_div(needed * 24 + env.int_div(interval_hours, 2), interval_hours))
                    end
                end
                return needed, interval_hours, daily
            end
            local daily = math.max(0, math.floor(r1.daily or 0))
            local needed = daily > 0 and math.max(1, env.int_div(daily * interval_hours, 24)) or 0
            return needed, interval_hours, daily
        elseif type(r1) == "number" then
            if type(r2) == "number" and r2 > 0 then
                interval_hours = math.max(1, math.floor(r2))
            end
            local needed = math.max(0, math.floor(r1))
            local daily = 0
            if needed > 0 then
                if 24 % interval_hours == 0 then
                    daily = needed * (24 / interval_hours)
                else
                    daily = math.max(1, env.int_div(needed * 24 + env.int_div(interval_hours, 2), interval_hours))
                end
            end
            return needed, interval_hours, daily
        end
    end

    local num_comp = env.op("party_get_num_companions", _mod.main_party) or 0
    local needed = 0
    if num_comp > 0 then
        needed = math.max(1, env.int_div(num_comp, 3))
    end
    local daily = 0
    if needed > 0 then
        if 24 % interval_hours == 0 then
            daily = needed * (24 / interval_hours)
        else
            daily = math.max(1, env.int_div(needed * 24 + env.int_div(interval_hours, 2), interval_hours))
        end
    end
    return needed, interval_hours, daily
end

function food.calc_food_status()
    local needed, interval_hours, daily_use = compute_consumption()
    local use_dyn = cfg.is_dynamic()
    local stack_unit = cfg.is_unit_stacked()
    local inv = env.inv()
    local cap = env.op("troop_get_inventory_capacity", _mod.player_troop) or env.const.NUM_EQUIP_SLOTS

    local seen = {}
    local total_units = 0
    local variety = 0
    local morale = 0

    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", _mod.player_troop, slot) or -1
        if it >= 0 and food.is_edible(it, true) then
            local imod = env.op("troop_get_inventory_slot_modifier", _mod.player_troop, slot) or 0
            if imod ~= env.const.IMOD_ROTTEN then
                local units
                if use_dyn and stack_unit then
                    units = inv.slotGetQuantity(_mod.player_troop, slot) or 0
                else
                    units = env.op("troop_inventory_slot_get_item_amount", _mod.player_troop, slot) or 0
                end
                if units > 0 then
                    total_units = total_units + units
                    if not seen[it] then
                        seen[it] = true
                        variety = variety + 1
                        local fbonus = env.op("item_get_slot", it, _mod.slot_item_food_bonus) or 0
                        morale = morale + fbonus * _mod.food_morale_mul
                    end
                end
            end
        end
    end

    local days = -1
    if needed > 0 then
        days = env.int_div(env.int_div(total_units * interval_hours, 24), needed)
    end

    _food_cache = {
        units = total_units,
        daily = daily_use,
        needed = needed,
        interval_hours = interval_hours,
        days = days,
        variety = variety,
        morale = morale,
    }
    return _food_cache
end

local function format_food_segment(fc)
    local vars = {
        days = fc.days,
        total = fc.units,
        daily = fc.daily,
        variety = fc.variety,
        morale = fc.morale,
    }
    if fc.days < 0 then
        return text.get("wse2_inv_status_food_enough"),
               text.fmt("wse2_inv_tip_food_enough", vars),
               env.const.STATUS_COLOR_DEFAULT
    elseif fc.units == 0 then
        vars.days = 0
        return text.fmt("wse2_inv_status_food_days", vars),
               text.fmt("wse2_inv_tip_food_days", vars),
               env.const.STATUS_COLOR_OVERWEIGHT
    elseif fc.days == 0 then
        return text.get("wse2_inv_status_food_sub1"),
               text.fmt("wse2_inv_tip_food_sub1", vars),
               env.const.STATUS_COLOR_OVERWEIGHT
    else
        local col = (fc.days <= FOOD_WARN_DAYS) and env.const.STATUS_COLOR_WARNING or env.const.STATUS_COLOR_DEFAULT
        return text.fmt("wse2_inv_status_food_days", vars),
               text.fmt("wse2_inv_tip_food_days", vars),
               col
    end
end

function food.status_bar_refresh(_center_no, _mode, is_battle)
    local inv = env.inv()
    if is_battle == true or is_battle == 1 then
        inv.setStatusBarText("", env.const.STATUS_COLOR_DEFAULT, "", 0, "", 0)
        inv.setStatusBarTooltip("", "", "", "")
        return
    end

    if cfg.speed_penalty_mode() == 0 then
        local fc = food.calc_food_status()
        local food_txt, food_tip, food_col = format_food_segment(fc)
        inv.setStatusBarText("", 0, "", 0, food_txt, food_col)
        inv.setStatusBarTooltip(food_tip, "", "", "")
        return
    end

    local _, mc = mobility.calc_carry_and_speed(100)
    local fc = food.calc_food_status()
    local food_txt, food_tip, food_col = format_food_segment(fc)

    local carry_vars = {
        weight = mc.weight_int,
        capacity = mc.capacity,
        troops = mc.total_troops,
        troop_cap = mc.troop_cap,
        pack_count = mc.pack_horses,
        pack_cap = mc.pack_cap,
        mount_count = mc.mount_horses,
        mount_cap = mc.mount_cap,
        skl_flat = mc.skl_flat,
        skl_pct_w = env.int_div(mc.skl_pct_x10, 10),
        skl_pct_f = mc.skl_pct_x10 % 10,
        ow_pct = mc.overweight_pct,
    }
    local left_txt = text.fmt("wse2_inv_status_carry", carry_vars)
    local left_col = (mc.overweight_pct > 0) and env.const.STATUS_COLOR_OVERWEIGHT or env.const.STATUS_COLOR_DEFAULT

    local right_txt, right_col
    if mc.net_speed_delta > 0 then
        right_txt = text.fmt("wse2_inv_status_speed_pos", { delta = mc.net_speed_delta })
        right_col = env.const.STATUS_COLOR_BONUS
    elseif mc.net_speed_delta < 0 then
        right_txt = text.fmt("wse2_inv_status_speed_neg", { delta = mc.net_speed_delta })
        right_col = env.const.STATUS_COLOR_OVERWEIGHT
    else
        right_txt = text.get("wse2_inv_status_speed_norm")
        right_col = env.const.STATUS_COLOR_DEFAULT
    end

    local carry_tip = (mc.overweight_pct > 0)
        and text.fmt("wse2_inv_tip_carry_over", carry_vars)
        or text.fmt("wse2_inv_tip_carry_ok", carry_vars)

    local march_vars = {
        mounted_foot = mc.mounted_foot,
        foot_bonus = mc.foot_bonus_pct,
        total_horses = mc.total_horses,
        herd_limit = mc.herd_limit,
        herd_pen = mc.herd_pen_pct,
    }
    local march_tip = (mc.herd_pen_pct > 0)
        and text.fmt("wse2_inv_tip_march_herd", march_vars)
        or text.fmt("wse2_inv_tip_march_ok", march_vars)

    inv.setStatusBarText(left_txt, left_col, right_txt, right_col, food_txt, food_col)
    inv.setStatusBarTooltip(carry_tip, food_tip, march_tip, "")
end

return food
