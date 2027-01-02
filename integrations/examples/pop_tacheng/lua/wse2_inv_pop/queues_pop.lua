local M = {}

function M.build_defs(syms)
    local env = require("wse2_inv.env")
    local parties = (syms and syms.parties) or {}
    local scripts = (syms and syms.scripts) or {}

    local p_old_ruins = parties.p_old_ruins
    local p_stronghold = parties.p_snake_stronghold
    local sc_worker_slots = scripts.old_ruins_repair_get_worker_slots or "old_ruins_repair_get_worker_slots"
    local sc_ruins_eval = scripts.old_ruins_repair_eval_job or "old_ruins_repair_eval_job"
    local sc_cko_eval = scripts.order_stronghold_upgrade_eval_job or "order_stronghold_upgrade_eval_job"

    local function ruins_remaining(worker_id)
        if p_old_ruins == nil then return 0 end
        local slots_ref = env.script_no("old_ruins_repair_get_worker_slots") or sc_worker_slots
        if not env.call_script(slots_ref, worker_id) then return 0 end
        local act_item_slot = env.reg(4) or 0
        local act_rem_slot = env.reg(6) or 0
        local act_item = env.op("party_get_slot", p_old_ruins, act_item_slot) or 0
        local act_rem = env.op("party_get_slot", p_old_ruins, act_rem_slot) or 0
        if act_item > 0 and act_rem > 0 then
            return act_rem
        end
        return 0
    end

    local function eval_ruins_item(worker_id, item_id, imod)
        local eval_ref = env.script_no("old_ruins_repair_eval_job") or sc_ruins_eval
        env.call_script(eval_ref, worker_id, item_id, imod or 0)
        return (env.reg(0) or 0) == 1, env.reg(3) or 0
    end

    local function cko_remaining()
        if p_stronghold == nil then return 0 end
        local act_item = env.op("party_get_slot", p_stronghold, 2145) or 0
        local act_rem = env.op("party_get_slot", p_stronghold, 2147) or 0
        if act_item > 0 and act_rem > 0 then
            return act_rem
        end
        return 0
    end

    local function eval_cko_item(item_id, imod)
        local eval_ref = env.script_no("order_stronghold_upgrade_eval_job") or sc_cko_eval
        env.call_script(eval_ref, item_id, imod or 0)
        return (env.reg(0) or 0) == 1, env.reg(2) or 0
    end

    return {
        camp_bs_pending = {
            worker = 0,
            title_pending_key = "pop_title_camp_bs_pending",
            eval_job = function(item_id, imod)
                return eval_ruins_item(0, item_id, imod)
            end,
            get_active_remaining = function()
                return ruins_remaining(0)
            end,
        },
        camp_bs_ready = {
            worker = 0,
            title_ready_key = "pop_title_camp_bs_ready",
        },
        camp_vet_pending = {
            worker = 1,
            title_pending_key = "pop_title_camp_vet_pending",
            eval_job = function(item_id, imod)
                return eval_ruins_item(1, item_id, imod)
            end,
            get_active_remaining = function()
                return ruins_remaining(1)
            end,
        },
        camp_vet_ready = {
            worker = 1,
            title_ready_key = "pop_title_camp_vet_ready",
        },
        order_bs_pending = {
            title_pending_key = "pop_title_order_bs_pending",
            eval_job = function(item_id, imod)
                return eval_cko_item(item_id, imod)
            end,
            get_active_remaining = function()
                return cko_remaining()
            end,
        },
        order_bs_ready = {
            title_ready_key = "pop_title_order_bs_ready",
        },
    }
end

return M
