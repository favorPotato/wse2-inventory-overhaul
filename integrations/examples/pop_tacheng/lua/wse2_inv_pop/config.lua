local env = require("wse2_inv.env")
local queues_pop = require("wse2_inv_pop.queues_pop")

local M = {}

local function resolve_chest_exceptions(raw_exc, syms)
    local out = {}
    if type(raw_exc) ~= "table" then return out end
    local parties = syms.parties or {}
    local troops = syms.troops or {}
    for k, v in pairs(raw_exc) do
        local p_id = (type(k) == "number") and k or parties[k]
        local t_id = (type(v) == "number") and v or troops[v]
        if p_id ~= nil and t_id ~= nil then
            out[p_id] = t_id
        end
    end
    return out
end

local function resolve_troop_set(raw_list, syms)
    local out = {}
    if type(raw_list) ~= "table" then return out end
    local troops = syms.troops or {}
    for k, v in pairs(raw_list) do
        if type(k) == "number" and v == true then
            out[k] = true
        elseif type(k) == "string" and v == true then
            local tid = troops[k]
            if tid ~= nil then out[tid] = true end
        elseif type(v) == "number" then
            out[v] = true
        elseif type(v) == "string" then
            local tid = troops[v]
            if tid ~= nil then out[tid] = true end
        end
    end
    return out
end

local function tracking_divisor(trk)
    if trk <= 0 then return 27 end
    if trk <= 2 then return 30 end
    if trk <= 5 then return 35 end
    if trk <= 8 then return 43 end
    if trk <= 11 then return 54 end
    if trk <= 13 then return 75 end
    return 100
end

function M.build(generated_override)
    local gen = generated_override or require("wse2_inv_pop.config_generated")
    local syms = gen.symbols or {}
    local items = syms.items or {}
    local troops = syms.troops or {}
    local parties = syms.parties or {}
    local skills = syms.skills or {}
    local scripts = syms.scripts or {}

    local player_troop = troops.trp_player or 0
    local temp_troop = troops.trp_temp_troop or -1
    local staging_troop = troops.trp_temp_troop_2 or -1
    local main_party = parties.p_main_party or 0
    local skl_inv = skills.skl_inventory_management or 12
    local skl_trk = skills.skl_tracking or 16

    local food_exempt_set = resolve_troop_set(gen.food_exempt_troops, syms)
    local chest_exceptions = resolve_chest_exceptions(gen.chest_exceptions, syms)

    local special_merchants = {}
    if troops.trp_salt_mine_merchant ~= nil then
        special_merchants[#special_merchants + 1] = {
            troop = troops.trp_salt_mine_merchant,
            target_slots = 36,
            refill_goods = true,
        }
    end
    if troops.trp_order_quartermaster ~= nil then
        special_merchants[#special_merchants + 1] = {
            troop = troops.trp_order_quartermaster,
            target_slots = 24,
            refill_goods = false,
        }
    end
    if troops.trp_noldor_merchant ~= nil then
        special_merchants[#special_merchants + 1] = {
            troop = troops.trp_noldor_merchant,
            target_slots = 30,
            refill_goods = false,
        }
    end
    if troops.trp_quigfen ~= nil then
        local protected = items.itm_book_noldor_1 and { items.itm_book_noldor_1 } or nil
        special_merchants[#special_merchants + 1] = {
            troop = troops.trp_quigfen,
            target_slots = 15,
            protected_items = protected,
            refill_goods = false,
        }
    end

    local level_locks = {}
    if troops.trp_npc_lethaldiran ~= nil then
        level_locks[#level_locks + 1] = {
            min_level = 30,
            troops = { troops.trp_npc_lethaldiran },
        }
    end
    local lvl25 = {}
    for _, name in ipairs({
        "trp_npc_alistair",
        "trp_npc_rayne",
        "trp_npc_frederick",
        "trp_npc_roland",
        "trp_npc_boadice",
    }) do
        if troops[name] ~= nil then
            lvl25[#lvl25 + 1] = troops[name]
        end
    end
    if #lvl25 > 0 then
        level_locks[#level_locks + 1] = {
            min_level = 25,
            troops = lvl25,
        }
    end

    local comp_ranges = {}
    if troops.trp_npc_adonja ~= nil and troops.trp_kingdom_1_lord ~= nil then
        comp_ranges[#comp_ranges + 1] = { troops.trp_npc_adonja, troops.trp_kingdom_1_lord }
    end
    if troops.trp_npc_01 ~= nil and troops.trp_hero_red_sir_actus ~= nil then
        comp_ranges[#comp_ranges + 1] = { troops.trp_npc_01, troops.trp_hero_red_sir_actus }
    end

    local story_locks = {}
    if troops.trp_kingdom_1_pretender ~= nil then
        story_locks[#story_locks + 1] = {
            global = "g_darlion",
            value = 1,
            troops = { troops.trp_kingdom_1_pretender },
        }
    end

    local extra_food_items = {}
    if items.itm_raw_date_fruit ~= nil then
        extra_food_items[1] = items.itm_raw_date_fruit
    end

    local spoil_meat_items = {}
    for _, name in ipairs({ "itm_cattle_meat", "itm_chicken", "itm_pork" }) do
        if items[name] ~= nil then
            spoil_meat_items[#spoil_meat_items + 1] = items[name]
        end
    end

    return {
        defaults = {
            inv_shop_prosperity_max = 400,
        },
        locale_csv = {
            dir = "lua/wse2_inv_pop/lang",
            file = "pop_tacheng.csv",
        },
        player_troop = player_troop,
        temp_troop = temp_troop,
        main_party = main_party,
        skill_inventory_management = skl_inv,
        skill_tracking = skl_trk,
        slot_troop_goods_clean_hour = 5400,
        is_party_on_water = function(party_no)
            local ref = env.script_no("cf_is_party_on_water") or scripts.cf_is_party_on_water
            if ref == nil then return false end
            return env.call_script(ref, party_no)
        end,
        companions = {
            ranges = comp_ranges,
            level_locks = level_locks,
            story_locks = story_locks,
        },
        chest = {
            towns_begin = parties.p_town_1 or -1,
            towns_end = parties.p_castle_1 or -1,
            town_chest_begin = troops.trp_town_1_seneschal_chest or -1,
            castles_begin = parties.p_castle_1 or -1,
            castles_end = parties.p_village_1 or -1,
            castle_chest_begin = troops.trp_castle_1_seneschal or -1,
            exceptions = chest_exceptions,
            household_troop = troops.trp_household_possessions or -1,
            owner_slot = 7,
            current_town_global = "current_town",
            player_court_global = "g_player_court",
            spouse_slot = 30,
            spouse_center_slot = 12,
            spouse_state_slot = 10,
        },
        food = {
            staple_begin = items.itm_smoked_fish or -1,
            staple_end = items.itm_baggage_train or -1,
            extra_items = extra_food_items,
            baggage_train_item = items.itm_baggage_train or -1,
            slot_item_food_bonus = 1,
            food_morale_mul = 3,
            interval_hours = 12,
            feast_spice_item = items.itm_spice or -1,
            feast_oil_item = items.itm_oil or -1,
            spoil_meat_items = spoil_meat_items,
        },
        calc_daily_food_consumption = function(ctx)
            local party_no = (ctx and ctx.main_party) or main_party
            local new_econ = env.gvar("g_the_new_system_of_economics") or 0
            local num_stacks = env.op("party_get_num_companion_stacks", party_no) or 0
            local headcount = 0
            for si = 0, num_stacks - 1 do
                local tid = env.op("party_stack_get_troop_id", party_no, si) or -1
                local sz = env.op("party_stack_get_size", party_no, si) or 0
                if sz > 0 and (new_econ == 0 or not food_exempt_set[tid]) then
                    headcount = headcount + sz
                end
            end
            local trk = env.op("party_get_skill_level", party_no, skl_trk) or 0
            local needed = env.int_div(headcount * 10, tracking_divisor(trk))
            if needed == 0 and (new_econ == 0 or headcount > 0) then
                needed = 1
            end
            return needed, 12
        end,
        auto_sell = {
            baggage_train_item = items.itm_baggage_train or -1,
            skip_item_types = { 20 },
        },
        economy = {
            trade_goods_begin = items.itm_spice or -1,
            trade_goods_end = items.itm_baggage_train or -1,
            towns_begin = parties.p_town_1 or -1,
            towns_end = parties.p_castle_1 or -1,
            villages_begin = parties.p_village_1 or -1,
            villages_end = parties.p_salt_mine or -1,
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
            special_merchants = special_merchants,
        },
        bazaar = {
            staging_troop = staging_troop,
            current_town_global = "current_town",
            slot_town_weaponsmith = 21,
            slot_town_armorer = 22,
            slot_town_goods_merchant = 23,
            slot_town_horse_merchant = 24,
        },
        queues = {
            temp_troop = temp_troop,
            defs = queues_pop.build_defs(syms),
        },
        hooks = {
            copy_inventory = "copy_inventory",
            get_troop_item_amount = "get_troop_item_amount",
            sort_food = "sort_food",
            auto_sell = "auto_sell",
        },
        steal_goods = {
            player_troop = player_troop,
            take_script = "cf_steal_goods_take",
            clear_script = "steal_goods_clear_loot",
            take_script_id = scripts.cf_steal_goods_take,
            clear_script_id = scripts.steal_goods_clear_loot,
            merchant_global = "g_steal_goods_merchant",
            slot_global = "g_steal_goods_slot",
            item_global = "g_steal_goods_item",
            count_global = "g_steal_goods_count",
        },
        quests = {
            grain_item = items.itm_grain or -1,
            dried_meat_item = items.itm_dried_meat or -1,
            ale_item = items.itm_ale or -1,
        },
        food_exempt_set = food_exempt_set,
    }
end

return M
