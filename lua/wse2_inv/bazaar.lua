local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")
local economy = require("wse2_inv.economy")

local bazaar = {}

local _mod = {
    staging_troop = -1,
    current_town_global = "current_town",
    slot_town_weaponsmith = 21,
    slot_town_armorer = 22,
    slot_town_goods_merchant = 23,
    slot_town_horse_merchant = 24,
}

local _state = nil

function bazaar.configure(mod_config)
    mod_config = mod_config or {}
    local bz = mod_config.bazaar or {}
    local ec = mod_config.economy or {}
    _mod.staging_troop = bz.staging_troop ~= nil and bz.staging_troop or -1
    _mod.current_town_global = bz.current_town_global or "current_town"
    _mod.slot_town_weaponsmith = bz.slot_town_weaponsmith or ec.slot_town_weaponsmith or 21
    _mod.slot_town_armorer = bz.slot_town_armorer or ec.slot_town_armorer or 22
    _mod.slot_town_goods_merchant = bz.slot_town_goods_merchant or ec.slot_town_goods_merchant or 23
    _mod.slot_town_horse_merchant = bz.slot_town_horse_merchant or ec.slot_town_horse_merchant or 24
    bazaar.reset()
end

function bazaar.reset()
    _state = nil
end

function bazaar.get_state()
    return _state
end

local function get_merchants(town_no)
    local w = env.op("party_get_slot", town_no, _mod.slot_town_weaponsmith) or 0
    local a = env.op("party_get_slot", town_no, _mod.slot_town_armorer) or 0
    local g = env.op("party_get_slot", town_no, _mod.slot_town_goods_merchant) or 0
    local h = env.op("party_get_slot", town_no, _mod.slot_town_horse_merchant) or 0
    return w, a, g, h
end

function bazaar.can_open(town_no)
    if not cfg.is_dynamic() then return false end
    if _mod.staging_troop < 0 then return false end
    local t = town_no ~= nil and town_no or env.gvar(_mod.current_town_global)
    if t == nil or t < 0 then return false end
    local w, a, g, h = get_merchants(t)
    return w >= 1 and a >= 1 and g >= 1 and h >= 1
end

function bazaar.open(town_no)
    local t = town_no ~= nil and town_no or env.gvar(_mod.current_town_global)
    if not bazaar.can_open(t) then return false end

    local inv = env.inv()
    local staging = _mod.staging_troop
    env.op("troop_clear_inventory", staging)
    economy.set_troop_gold(staging, 0)

    local w, a, g, h = get_merchants(t)
    inv.copyInventory(staging, w, 1)
    inv.copyInventory(staging, a, 1)
    inv.copyInventory(staging, g, 1)
    inv.copyInventory(staging, h, 1)

    local g21 = env.op("store_troop_gold", w) or 0
    local g22 = env.op("store_troop_gold", a) or 0
    local g23 = env.op("store_troop_gold", g) or 0
    local g24 = env.op("store_troop_gold", h) or 0
    local start_sum = math.max(0, g21 + g22 + g23 + g24)

    _state = {
        town_no = t,
        staging_troop = staging,
        g21 = g21,
        g22 = g22,
        g23 = g23,
        g24 = g24,
        start_sum = start_sum,
    }

    economy.set_troop_gold(staging, start_sum)
    env.op("str_store_party_name", 1, t)
    local town_name = env.sreg(1) or ""
    local title = text.fmt("wse2_inv_bazaar_title", { town = town_name })
    inv.setLeftTitle(title)
    env.op("change_screen_trade", staging)
    return true
end

function bazaar.on_window_closed(_center_no, orig_mode, committed, left_troop_no)
    if orig_mode ~= env.const.WINDOW_MODE_TRADE then return end
    if not _state then return end
    if left_troop_no ~= _state.staging_troop then return end

    local st = _state
    local inv = env.inv()
    local staging = st.staging_troop

    if committed == true or committed == 1 then
        local w, a, g, h = get_merchants(st.town_no)
        env.op("troop_clear_inventory", w)
        env.op("troop_clear_inventory", a)
        env.op("troop_clear_inventory", g)
        env.op("troop_clear_inventory", h)

        local cap = env.op("troop_get_inventory_capacity", staging) or env.const.NUM_EQUIP_SLOTS
        for slot = env.const.NUM_EQUIP_SLOTS, cap - 1 do
            local it = env.op("troop_get_inventory_slot", staging, slot) or -1
            if it >= 0 then
                local itype = env.op("item_get_type", it) or -1
                local dst = g
                if itype == env.const.ITEM_TYPE_HORSE then
                    dst = h
                elseif itype >= 12 and itype <= 15 then
                    dst = a
                elseif (itype >= 2 and itype <= 10) or (itype >= 16 and itype <= 18) then
                    dst = w
                end
                inv.moveSlotItem(staging, slot, dst, -1, 0)
            end
        end

        env.op("troop_sort_inventory", w)
        env.op("troop_sort_inventory", a)
        env.op("troop_sort_inventory", g)
        env.op("troop_sort_inventory", h)

        local end_gold = math.max(0, env.op("store_troop_gold", staging) or 0)
        if end_gold == st.start_sum then
            economy.set_troop_gold(w, st.g21)
            economy.set_troop_gold(a, st.g22)
            economy.set_troop_gold(g, st.g23)
            economy.set_troop_gold(h, st.g24)
        else
            -- Distribute gold 1:1:2:1 (weapon:armor:goods:horse) with remainder going to goods merchant.
            local q = env.int_div(end_gold, 5)
            local rem = end_gold - q * 5
            economy.set_troop_gold(w, q)
            economy.set_troop_gold(a, q)
            economy.set_troop_gold(h, q)
            economy.set_troop_gold(g, q * 2 + rem)
        end
    end

    env.op("troop_clear_inventory", staging)
    economy.set_troop_gold(staging, 0)
    _state = nil
end

function bazaar.register_handlers(handlers)
    handlers.bazaar_can_open = function(town_no)
        local ok = bazaar.can_open(town_no)
        return ok, ok and 1 or 0
    end
    handlers.bazaar_open = function(town_no)
        return bazaar.open(town_no)
    end
end

return bazaar
