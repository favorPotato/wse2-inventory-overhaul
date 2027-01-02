local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")
local compat = require("wse2_inv.compat")
local queues = require("wse2_inv.queues")
local mobility = require("wse2_inv.mobility")
local food = require("wse2_inv.food")
local economy = require("wse2_inv.economy")
local bazaar = require("wse2_inv.bazaar")
local consumables = require("wse2_inv.consumables")

local M = {
    env = env,
    config = cfg,
    text = text,
    compat = compat,
    queues = queues,
    mobility = mobility,
    food = food,
    economy = economy,
    bazaar = bazaar,
    consumables = consumables,
}

function M.reset_state()
    mobility.reset()
    food.reset()
    bazaar.reset()
    queues.reset()
end

local function load_extra_csvs(locale_csv)
    if type(locale_csv) ~= "table" then return end
    if locale_csv.dir and locale_csv.file then
        text.load_mod_csv(locale_csv.dir, locale_csv.file)
        return
    end
    for _, entry in ipairs(locale_csv) do
        if type(entry) == "table" and entry.dir and entry.file then
            text.load_mod_csv(entry.dir, entry.file)
        end
    end
end

local function normalize_list(fn_or_list)
    local out = {}
    if type(fn_or_list) == "function" then
        out[1] = fn_or_list
    elseif type(fn_or_list) == "table" then
        for _, fn in ipairs(fn_or_list) do
            if type(fn) == "function" then
                out[#out + 1] = fn
            end
        end
    end
    return out
end

function M.setup(mod_config)
    mod_config = mod_config or {}

    cfg.configure(mod_config.defaults)
    text.load_core()
    load_extra_csvs(mod_config.locale_csv)

    compat.configure(mod_config)
    queues.configure(mod_config)
    mobility.configure(mod_config)
    food.configure(mod_config)
    economy.configure(mod_config)
    bazaar.configure(mod_config)
    consumables.configure(mod_config)

    local inv = env.inv()
    if inv then
        inv.callbacks = inv.callbacks or {}
        inv.handlers = inv.handlers or {}

        local mod_cbs = mod_config.callbacks or {}
        local extra_switch = mod_cbs.canSwitchInventoryTroop
        local extra_status = normalize_list(mod_cbs.statusBarRefresh)
        local extra_closed = normalize_list(mod_cbs.windowClosed)
        local extra_tooltip = normalize_list(mod_cbs.itemExtraTooltip)

        inv.callbacks.canSwitchInventoryTroop = function(troop_no, mode)
            if type(extra_switch) == "function" then
                local res = extra_switch(troop_no, mode)
                if res ~= nil then return res end
            end
            return compat.can_switch_inventory_troop(troop_no, mode)
        end

        inv.callbacks.statusBarRefresh = function(center_no, mode, is_battle)
            food.status_bar_refresh(center_no, mode, is_battle)
            for _, fn in ipairs(extra_status) do
                fn(center_no, mode, is_battle)
            end
        end

        inv.callbacks.windowClosed = function(center_no, orig_mode, committed, left_troop_no)
            bazaar.on_window_closed(center_no, orig_mode, committed, left_troop_no)
            queues.on_window_closed(center_no, orig_mode, committed, left_troop_no)
            for _, fn in ipairs(extra_closed) do
                fn(center_no, orig_mode, committed, left_troop_no)
            end
        end

        inv.callbacks.itemExtraTooltip = function(is_left, troop_no, slot_no, item_id, imod, ordered_rank)
            local str, col = queues.item_extra_tooltip(is_left, troop_no, slot_no, item_id, imod, ordered_rank)
            if type(str) == "string" and str ~= "" then
                return str, col or 0
            end
            for _, fn in ipairs(extra_tooltip) do
                local es, ec = fn(is_left, troop_no, slot_no, item_id, imod, ordered_rank)
                if type(es) == "string" and es ~= "" then
                    return es, ec or 0
                end
            end
            return nil, nil
        end

        compat.register_handlers(inv.handlers)
        queues.register_handlers(inv.handlers)
        mobility.register_handlers(inv.handlers)
        economy.register_handlers(inv.handlers)
        bazaar.register_handlers(inv.handlers)
        consumables.register_handlers(inv.handlers)
    end

    env.chain_event("OnGameLoad", M.reset_state)
    if type(mod_config.on_load_save) == "function" then
        env.chain_event("OnLoadSave", mod_config.on_load_save)
    end
    if type(mod_config.on_save) == "function" then
        env.chain_event("OnSave", mod_config.on_save)
    end

    compat.install_hooks(mod_config)
    return M
end

return M
