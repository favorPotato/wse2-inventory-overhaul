local core = require("wse2_inv.init")
local env = require("wse2_inv.env")
local cfg_schema = require("wse2_inv.config_schema")
local consumables = require("wse2_inv.consumables")
local text = require("wse2_inv.text")
local pop_config = require("wse2_inv_pop.config")
local queues_pop = require("wse2_inv_pop.queues_pop")
local steal_goods = require("wse2_inv_pop.steal_goods")

local M = {
    config = pop_config,
    queues = queues_pop,
    steal_goods = steal_goods,
}

local function scale_pack_qty(item_id, packs)
    local amt = consumables.quest_required_qty(item_id, packs)
    local is_units = item_id ~= nil and item_id >= 0
        and cfg_schema.is_unit_stacked()
        and env.has_item_property(item_id, env.const.ITP_CONSUMABLE)
    return amt, is_units
end

local function register_quest_text_handlers(handlers, mod_cfg)
    local q = (mod_cfg and mod_cfg.quests) or {}
    local grain_id = q.grain_item or -1
    local dried_id = q.dried_meat_item or -1
    local ale_id = q.ale_item or -1

    local function set_grain_text(packs, key_units, key_packs)
        local amt, is_units = scale_pack_qty(grain_id, packs)
        env.reg(5, amt)
        local msg = text.fmt(is_units and key_units or key_packs, { reg5 = amt })
        env.sreg(0, msg)
        return true, amt, msg
    end

    handlers.pop_grain_accept_text = function(packs)
        return set_grain_text(packs, "pop_qst_grain_accept_units", "pop_qst_grain_accept_packs")
    end

    handlers.pop_grain_turnin_text = function(packs)
        return set_grain_text(packs, "pop_qst_grain_turnin_units", "pop_qst_grain_turnin_packs")
    end

    handlers.pop_grain_log_text = function(packs)
        local amt, is_units = scale_pack_qty(grain_id, packs)
        env.reg(5, amt)
        local msg = text.fmt(is_units and "pop_qst_grain_log_units" or "pop_qst_grain_log_packs", {
            s3 = env.sreg(3),
            reg5 = amt,
        })
        env.sreg(0, msg)
        return true, amt, msg
    end

    handlers.pop_camp_supplies_log_text = function(dried_packs, ale_packs)
        local d_amt, d_units = scale_pack_qty(dried_id, dried_packs)
        local a_amt, a_units = scale_pack_qty(ale_id, ale_packs)
        env.reg(1, d_amt)
        env.reg(2, a_amt)
        local use_units = d_units or a_units
        local msg = text.fmt(
            use_units and "pop_qst_camp_supplies_log_units" or "pop_qst_camp_supplies_log_packs",
            {
                s54 = env.sreg(54),
                s2 = env.sreg(2),
                reg1 = d_amt,
                reg2 = a_amt,
            }
        )
        env.sreg(0, msg)
        return true, d_amt, msg
    end
end

local QUEUE_ID_BY_INT = {
    [1] = "camp_bs_pending",
    [2] = "camp_bs_ready",
    [3] = "camp_vet_pending",
    [4] = "camp_vet_ready",
    [5] = "order_bs_pending",
    [6] = "order_bs_ready",
}

local function normalize_queue_id(queue_id)
    if type(queue_id) == "number" then
        return QUEUE_ID_BY_INT[queue_id] or queue_id
    end
    return queue_id
end

local function install_bytecode_compat_wrappers(handlers)
    for _, hname in ipairs({ "queue_arm_pending", "queue_open_pending", "queue_open_ready" }) do
        local orig = handlers[hname]
        if type(orig) == "function" then
            handlers[hname] = function(queue_id)
                return orig(normalize_queue_id(queue_id))
            end
        end
    end

    local orig_freelancer = handlers.freelancer_needs_bread
    if type(orig_freelancer) == "function" then
        handlers.freelancer_needs_bread = function(troop_no)
            if not cfg_schema.is_unit_stacked() then
                return false, -1
            end
            return orig_freelancer(troop_no)
        end
    end
end

function M.setup(generated_override)
    local cfg = pop_config.build(generated_override)
    core.setup(cfg)
    steal_goods.install(cfg)

    local inv = env.inv()
    if inv then
        inv.handlers = inv.handlers or {}
        install_bytecode_compat_wrappers(inv.handlers)
        register_quest_text_handlers(inv.handlers, cfg)
    end
    return M
end

return M
