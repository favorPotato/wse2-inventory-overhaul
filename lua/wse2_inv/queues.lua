local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")

local queues = {}

local _temp_troop = -1
local _defs = {}
local _active_ctx = nil

function queues.configure(mod_config)
    mod_config = mod_config or {}
    local qc = mod_config.queues or {}
    _temp_troop = qc.temp_troop ~= nil and qc.temp_troop or (mod_config.temp_troop ~= nil and mod_config.temp_troop or -1)
    _defs = qc.defs or {}
    _active_ctx = nil
end

function queues.reset()
    _active_ctx = nil
end

function queues.get_active_ctx()
    return _active_ctx
end

local function resolve_title(key, fallback)
    if type(key) == "string" and key ~= "" then
        return text.get(key, fallback or key)
    end
    return fallback or ""
end

-- Must be called BEFORE populating the queue staging troop so opcode 1530 does not merge identical items.
function queues.arm_pending(queue_id)
    if not cfg.is_list() then return false end
    local def = _defs[queue_id]
    if not def then return false end
    local target = def.pending_troop ~= nil and def.pending_troop or (def.troop ~= nil and def.troop or _temp_troop)
    local title = resolve_title(def.title_pending_key or def.title_key, def.title_pending_fallback or "")
    local inv = env.inv()
    if inv.setLeftTitle then inv.setLeftTitle(title) end
    if inv.setLeftOrderedSlots then inv.setLeftOrderedSlots(1, target) end
    _active_ctx = {
        queue_id = queue_id,
        troop = target,
        is_pending = true,
    }
    return true
end

function queues.open_pending(queue_id)
    return queues.arm_pending(queue_id)
end

function queues.open_ready(queue_id)
    if not cfg.is_list() then return false end
    local def = _defs[queue_id]
    if not def then return false end
    local title = resolve_title(def.title_ready_key or def.title_key, def.title_ready_fallback or "")
    local inv = env.inv()
    if inv.setLeftTitle then inv.setLeftTitle(title) end
    if inv.setLeftOrderedSlots then inv.setLeftOrderedSlots(0, -1) end
    _active_ctx = nil
    return true
end

function queues.expand_sync_qty(troop_no, slot_no)
    if not cfg.is_dynamic() then return 1 end
    return env.inv().slotGetQuantity(troop_no, slot_no) or 0
end

function queues.on_window_closed(_center_no, _orig_mode, _committed, left_troop_no)
    if not _active_ctx then return end
    if _active_ctx.troop < 0 or left_troop_no == _active_ctx.troop then
        _active_ctx = nil
    end
end

-- Returns (text, color_argb) or (nil, nil) if tooltip does not apply.
function queues.item_extra_tooltip(is_left, troop_no, slot_no, _item_id, _imod, ordered_rank)
    if not (is_left == true or is_left == 1) or (ordered_rank or 0) < 1 or not _active_ctx or not _active_ctx.is_pending then
        return nil, nil
    end
    if _active_ctx.troop >= 0 and troop_no ~= _active_ctx.troop then
        return nil, nil
    end
    if (slot_no or -1) < env.const.NUM_EQUIP_SLOTS then
        return nil, nil
    end
    local def = _defs[_active_ctx.queue_id]
    if not def or type(def.eval_job) ~= "function" then
        return nil, nil
    end

    local cum = 0
    if type(def.get_active_remaining) == "function" then
        local rem = def.get_active_remaining(_active_ctx) or 0
        if rem > 0 then cum = rem end
    end

    local item_days = 0
    local valid = false
    for k = env.const.NUM_EQUIP_SLOTS, slot_no do
        local it_k = env.op("troop_get_inventory_slot", troop_no, k) or -1
        if it_k >= 0 then
            local mod_k = env.op("troop_get_inventory_slot_modifier", troop_no, k) or 0
            local ok, days = def.eval_job(it_k, mod_k, _active_ctx)
            local elig = (ok == true or ok == 1)
            days = days or 0
            if elig and days > 0 then
                cum = cum + days
            end
            if k == slot_no then
                valid = elig
                item_days = days
            end
        end
    end

    if valid and item_days > 0 then
        if cum > item_days then
            return text.fmt("wse2_inv_queue_eta_cum", {
                item_days = item_days,
                total_days = cum,
            }), env.const.QUEUE_COLOR_ETA
        end
        return text.fmt("wse2_inv_queue_eta_single", {
            item_days = item_days,
        }), env.const.QUEUE_COLOR_ETA
    end
    return text.get("wse2_inv_queue_ineligible"), env.const.QUEUE_COLOR_INELIGIBLE
end

function queues.register_handlers(handlers)
    handlers.queue_arm_pending = function(queue_id)
        return queues.arm_pending(queue_id)
    end
    handlers.queue_open_pending = function(queue_id)
        return queues.open_pending(queue_id)
    end
    handlers.queue_open_ready = function(queue_id)
        return queues.open_ready(queue_id)
    end
    handlers.queue_expand_qty = function(troop_no, slot_no)
        return true, queues.expand_sync_qty(troop_no, slot_no)
    end
end

return queues
