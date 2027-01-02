local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")

local M = {}

local _ledger = {}
local _opts = {
    player_troop = 0,
    take_script = "cf_steal_goods_take",
    clear_script = "steal_goods_clear_loot",
    take_script_id = nil,
    clear_script_id = nil,
    merchant_global = "g_steal_goods_merchant",
    slot_global = "g_steal_goods_slot",
    item_global = "g_steal_goods_item",
    count_global = "g_steal_goods_count",
}

function M.reset()
    _ledger = {}
end

local function fail_take()
    env.reg(0, 0)
    local g = env.game()
    if g and type(g.fail) == "function" then
        g.fail()
    end
    return false
end

local function find_item_slot(inv, troop_no, item_id, imod, start_slot)
    if type(inv.findItemSlot) == "function" then
        return inv.findItemSlot(troop_no, item_id, imod, start_slot) or -1
    end
    local cap = env.op("troop_get_inventory_capacity", troop_no) or env.const.NUM_EQUIP_SLOTS
    for slot = start_slot, cap - 1 do
        local it = env.op("troop_get_inventory_slot", troop_no, slot) or -1
        if it == item_id then
            local mod = env.op("troop_get_inventory_slot_modifier", troop_no, slot) or 0
            if imod < 0 or mod == imod then
                return slot
            end
        end
    end
    return -1
end

function M.take()
    if not cfg.is_dynamic() then
        return true
    end
    local inv = env.inv()
    local player = _opts.player_troop
    local merch = env.gvar(_opts.merchant_global)
    local slot = env.gvar(_opts.slot_global)
    local expected_item = env.gvar(_opts.item_global)

    if merch == nil or merch < 0 or slot == nil or slot < env.const.NUM_EQUIP_SLOTS then
        return fail_take()
    end

    local item_id = env.op("troop_get_inventory_slot", merch, slot) or -1
    if item_id < 0 or item_id ~= expected_item then
        return fail_take()
    end

    local src_qty = inv.slotGetQuantity(merch, slot) or 0
    if src_qty <= 0 then
        return fail_take()
    end

    local imod = env.op("troop_get_inventory_slot_modifier", merch, slot) or 0
    local landed = inv.moveSlotItem(merch, slot, player, -1, 1)
    if landed == nil or landed < 0 then
        return fail_take()
    end

    _ledger[#_ledger + 1] = {
        merchant = merch,
        item_id = item_id,
        imod = imod,
        qty = 1,
    }
    env.gvar(_opts.count_global, (env.gvar(_opts.count_global) or 0) + 1)
    env.reg(0, 1)
    return false
end

local function drain_ledger_entries(inv, player, filter_fn, consume_slot_fn)
    for _, entry in ipairs(_ledger) do
        if entry.qty > 0 and (filter_fn == nil or filter_fn(entry)) then
            local rem = entry.qty
            local start_slot = env.const.NUM_EQUIP_SLOTS
            while rem > 0 do
                local found = find_item_slot(inv, player, entry.item_id, entry.imod, start_slot)
                if found < 0 then break end
                local cur_qty = inv.slotGetQuantity(player, found) or 0
                if cur_qty > 0 then
                    local take = math.min(rem, cur_qty)
                    if not consume_slot_fn(found, take, entry) then
                        break
                    end
                    rem = rem - take
                    if cur_qty > take then
                        start_slot = found + 1
                    end
                else
                    start_slot = found + 1
                end
            end
        end
    end
end

function M.clear_loot(mode)
    if not cfg.is_dynamic() then
        return true
    end
    local inv = env.inv()
    local player = _opts.player_troop
    local active_merch = env.gvar(_opts.merchant_global)

    if mode == 1 then
        drain_ledger_entries(
            inv,
            player,
            function(entry) return entry.merchant == active_merch end,
            function(found, take, entry)
                local landed = inv.moveSlotItem(player, found, entry.merchant, -1, take)
                return landed ~= nil and landed >= 0
            end
        )
    elseif mode == 2 then
        drain_ledger_entries(
            inv,
            player,
            nil,
            function(found, take, _entry)
                inv.slotAddQuantity(player, found, -take)
                return true
            end
        )
    end

    _ledger = {}
    return false
end

local function hook_with_fallback(name, fallback_id, fn)
    local target = env.script_no(name) and name or fallback_id
    if target ~= nil then
        return env.hook_script(target, fn)
    end
    return false
end

function M.install(mod_config)
    local sg = (mod_config and mod_config.steal_goods) or {}
    _opts = {
        player_troop = sg.player_troop ~= nil and sg.player_troop or ((mod_config and mod_config.player_troop) or 0),
        take_script = sg.take_script or "cf_steal_goods_take",
        clear_script = sg.clear_script or "steal_goods_clear_loot",
        take_script_id = sg.take_script_id,
        clear_script_id = sg.clear_script_id,
        merchant_global = sg.merchant_global or "g_steal_goods_merchant",
        slot_global = sg.slot_global or "g_steal_goods_slot",
        item_global = sg.item_global or "g_steal_goods_item",
        count_global = sg.count_global or "g_steal_goods_count",
    }
    M.reset()
    env.chain_event("OnGameLoad", M.reset)
    hook_with_fallback(_opts.take_script, _opts.take_script_id, M.take)
    hook_with_fallback(_opts.clear_script, _opts.clear_script_id, M.clear_loot)
    return M
end

return M
