local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")

local consumables = {}

local _mod = {
    player_troop = 0,
    trade_begin = -1,
    staple_begin = -1,
    staple_end = -1,
    extra_item_set = {},
    baggage_train_item = -1,
    interval_hours = 12,
    slot_item_food_bonus = 1,
}

function consumables.configure(mod_config)
    mod_config = mod_config or {}
    local fd = mod_config.food or {}
    local ec = mod_config.economy or {}
    _mod.player_troop = mod_config.player_troop or 0
    _mod.trade_begin = ec.trade_goods_begin ~= nil and ec.trade_goods_begin or -1
    _mod.staple_begin = fd.staple_begin ~= nil and fd.staple_begin or -1
    _mod.staple_end = fd.staple_end ~= nil and fd.staple_end or -1
    _mod.extra_item_set = env.build_set(fd.extra_items)
    _mod.baggage_train_item = fd.baggage_train_item ~= nil and fd.baggage_train_item or -1
    _mod.interval_hours = fd.interval_hours ~= nil and math.max(1, fd.interval_hours) or 12
    _mod.slot_item_food_bonus = fd.slot_item_food_bonus ~= nil and fd.slot_item_food_bonus or 1
end

local function is_edible(item_id, include_baggage)
    if _mod.staple_begin >= 0 and _mod.staple_end > _mod.staple_begin then
        if item_id >= _mod.staple_begin and item_id < _mod.staple_end then
            return true
        end
    end
    if _mod.extra_item_set[item_id] then
        return true
    end
    if include_baggage and _mod.baggage_train_item >= 0 and item_id == _mod.baggage_train_item then
        return true
    end
    return false
end

local function is_feast_item(item_id)
    local in_range = false
    if _mod.trade_begin >= 0 and _mod.staple_end > _mod.trade_begin then
        in_range = (item_id >= _mod.trade_begin and item_id < _mod.staple_end)
    end
    if not in_range and not _mod.extra_item_set[item_id] then
        return false
    end
    if _mod.baggage_train_item >= 0 and item_id == _mod.baggage_train_item then
        return false
    end
    return env.has_item_property(item_id, env.const.ITP_CONSUMABLE)
end

-- Round-robin unit depletion using a local seen set.
-- Intentionally ignores UI item locks (4010) so locked rations never starve the party.
local function round_robin_consume(troop_no, needed, matcher, exclude_rotten)
    local rem = math.max(0, math.floor(needed or 0))
    if rem == 0 then return 0 end
    local inv = env.inv()
    while rem > 0 do
        local deducted = 0
        local seen = {}
        local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
        for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
            if rem <= 0 then break end
            local it = env.op("troop_get_inventory_slot", troop_no, slot) or -1
            if it >= 0 and not seen[it] and matcher(it) then
                local ok = true
                if exclude_rotten then
                    local imod = env.op("troop_get_inventory_slot_modifier", troop_no, slot) or 0
                    if imod == env.const.IMOD_ROTTEN then
                        ok = false
                    end
                end
                if ok then
                    local qty = inv.slotGetQuantity(troop_no, slot) or 0
                    if qty > 0 then
                        inv.slotAddQuantity(troop_no, slot, -1)
                        seen[it] = true
                        rem = rem - 1
                        deducted = deducted + 1
                    end
                end
            end
        end
        if deducted == 0 then break end
    end
    return rem
end

function consumables.consume_food_round_robin(needed)
    if not cfg.is_unit_stacked() then
        return needed
    end
    return round_robin_consume(
        _mod.player_troop,
        needed,
        function(it) return is_edible(it, true) end,
        true
    )
end

function consumables.feast_consume_round_robin(troop_no, needed)
    if not cfg.is_unit_stacked() then
        return needed
    end
    return round_robin_consume(
        troop_no,
        needed,
        is_feast_item,
        false
    )
end

function consumables.calc_food_days_message(needed)
    if needed == nil or needed <= 0 then
        return false, 0, ""
    end
    local inv = env.inv()
    local stacked = cfg.is_unit_stacked()
    local total = 0
    local cap = env.op("troop_get_inventory_capacity", _mod.player_troop) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", _mod.player_troop, slot) or -1
        if it >= 0 and is_edible(it, true) then
            local imod = env.op("troop_get_inventory_slot_modifier", _mod.player_troop, slot) or 0
            if imod ~= env.const.IMOD_ROTTEN then
                local qty
                if stacked then
                    qty = inv.slotGetQuantity(_mod.player_troop, slot) or 0
                else
                    qty = env.op("troop_inventory_slot_get_item_amount", _mod.player_troop, slot) or 0
                end
                if qty > 0 then
                    total = total + qty
                end
            end
        end
    end
    local days = env.int_div(env.int_div(total * _mod.interval_hours, 24), needed)
    if days <= 0 then
        return false, 0, ""
    end
    local msg = text.fmt("wse2_inv_food_days_msg", { days = days })
    return true, days, msg
end

function consumables.should_skip_meat_spoil()
    return cfg.is_unit_stacked()
end

-- Feast rating with spice/oil divisor fix and baggage train exclusion.
-- When mode == 1 and unit-stacked, consumes via round-robin while preserving reg0 rating.
function consumables.rate_feast(troop_no, target, mode, divisor, spice_item, oil_item)
    divisor = (divisor ~= nil and divisor > 0) and divisor or 1
    local inv = env.inv()
    local stacked = cfg.is_unit_stacked()
    local totals = {}
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS

    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if it >= 0 and is_feast_item(it) then
            local qty
            if stacked then
                qty = inv.slotGetQuantity(troop_no, slot) or 0
            else
                qty = env.op("troop_inventory_slot_get_item_amount", troop_no, slot) or 0
            end
            if qty > 0 then
                totals[it] = (totals[it] or 0) + qty
            end
        end
    end

    local food_score = 0
    for it, q in pairs(totals) do
        if it ~= spice_item and it ~= oil_item then
            local bonus = env.op("item_get_slot", it, _mod.slot_item_food_bonus) or 0
            food_score = food_score + math.min(q, divisor) * math.max(1, bonus)
        end
    end

    -- Fix: both spice and oil divide their own quantity by the same feast divisor.
    local spice_score = 0
    if spice_item ~= nil and totals[spice_item] then
        spice_score = env.int_div(totals[spice_item], divisor)
    end
    local oil_score = 0
    if oil_item ~= nil and totals[oil_item] then
        oil_score = env.int_div(totals[oil_item], divisor)
    end

    local rating = food_score + spice_score + oil_score
    env.reg(0, rating)

    if mode == 1 and stacked then
        local saved_rating = env.reg(0)
        consumables.feast_consume_round_robin(troop_no, target)
        env.reg(0, saved_rating)
    end

    return rating, spice_score, oil_score
end

function consumables.quest_required_qty(item_id, packs)
    local req = math.max(0, math.floor(packs or 0))
    if item_id == nil or item_id < 0 or req == 0 then
        return req
    end
    if cfg.is_unit_stacked() and env.has_item_property(item_id, env.const.ITP_CONSUMABLE) then
        local max_ammo = math.max(1, env.op("item_get_max_ammo", item_id) or 1)
        return req * max_ammo
    end
    return req
end

function consumables.quest_has_enough(troop_no, item_id, packs)
    local req = consumables.quest_required_qty(item_id, packs)
    local count = env.op("store_item_kind_count", item_id, troop_no) or 0
    return count >= req, count, req
end

function consumables.quest_remove_items(troop_no, item_id, packs)
    local req = consumables.quest_required_qty(item_id, packs)
    if req > 0 then
        env.op("troop_remove_items", troop_no, item_id, req)
    end
    return req
end

function consumables.freelancer_needs_bread(troop_no)
    if not cfg.is_unit_stacked() then
        return false, 0
    end
    local trp = troop_no ~= nil and troop_no or _mod.player_troop
    local inv = env.inv()
    local total = 0
    local cap = env.op("troop_get_inventory_capacity", trp) or env.const.NUM_EQUIP_SLOTS
    for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
        local it = env.op("troop_get_inventory_slot", trp, slot) or -1
        if it >= 0 and is_edible(it, false) then
            local imod = env.op("troop_get_inventory_slot_modifier", trp, slot) or 0
            if imod ~= env.const.IMOD_ROTTEN then
                total = total + (inv.slotGetQuantity(trp, slot) or 0)
            end
        end
    end
    return total < env.const.FREELANCER_MIN_FOOD_UNITS, total
end

function consumables.should_skip_consumable_extra_tip(item_id)
    if not cfg.is_unit_stacked() then return false end
    return env.has_item_property(item_id, env.const.ITP_CONSUMABLE)
end

function consumables.register_handlers(handlers)
    handlers.consume_food_round_robin = function(needed)
        local rem = consumables.consume_food_round_robin(needed)
        return true, rem
    end
    handlers.feast_consume_round_robin = function(troop_no, needed)
        local rem = consumables.feast_consume_round_robin(troop_no, needed)
        return true, rem
    end
    handlers.food_days_message = function(needed)
        local ok, days, msg = consumables.calc_food_days_message(needed)
        if not ok then return false, 0, "" end
        return true, days, msg
    end
    handlers.should_skip_meat_spoil = function()
        local skip = consumables.should_skip_meat_spoil()
        return skip, skip and 1 or 0
    end
    handlers.rate_feast = function(troop_no, target, mode, divisor, spice_item, oil_item)
        local rating = consumables.rate_feast(troop_no, target, mode, divisor, spice_item, oil_item)
        return true, rating
    end
    handlers.quest_required_qty = function(item_id, packs)
        return true, consumables.quest_required_qty(item_id, packs)
    end
    handlers.quest_has_enough = function(troop_no, item_id, packs)
        local ok, count, req = consumables.quest_has_enough(troop_no, item_id, packs)
        env.reg(1, count)
        env.reg(2, req)
        return ok, ok and 1 or 0
    end
    handlers.quest_remove_items = function(troop_no, item_id, packs)
        return true, consumables.quest_remove_items(troop_no, item_id, packs)
    end
    handlers.freelancer_needs_bread = function(troop_no)
        local needs, total = consumables.freelancer_needs_bread(troop_no)
        env.reg(1, total)
        return needs, needs and 1 or 0
    end
    handlers.should_skip_consumable_extra_tip = function(item_id)
        local skip = consumables.should_skip_consumable_extra_tip(item_id)
        return skip, skip and 1 or 0
    end
end

return consumables
