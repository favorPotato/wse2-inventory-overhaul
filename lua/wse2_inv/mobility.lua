local env = require("wse2_inv.env")
local cfg = require("wse2_inv.config_schema")
local text = require("wse2_inv.text")

local mobility = {}

local _mod = {
    player_troop = 0,
    main_party = 0,
    skill_inventory_management = 0,
    is_party_on_water = nil,
}

local _horse_classes = nil
local _mobility_cache = {}

function mobility.configure(mod_config)
    mod_config = mod_config or {}
    _mod.player_troop = mod_config.player_troop or 0
    _mod.main_party = mod_config.main_party or 0
    _mod.skill_inventory_management = mod_config.skill_inventory_management or 0
    _mod.is_party_on_water = mod_config.is_party_on_water
    mobility.reset()
end

function mobility.reset()
    _horse_classes = nil
    _mobility_cache = {}
end

function mobility.get_cache()
    return _mobility_cache
end

-- Two-pass pure-attribute horse classifier:
-- 0 = non-horse, 1 = pack animal, 2 = light mount (diff <= 2), 3 = war mount (diff >= 3).
function mobility.init_horse_classes()
    local num_items = env.get_num_items()
    local classes = {}
    local min_spd = 999999
    local min_man = 999999
    local base_count = 0
    local min_diff = 999999

    -- Pass 1a: merchandise horses at difficulty == 1, tracking minimum difficulty fallback.
    for it = 0, num_items - 1 do
        classes[it] = env.const.HORSE_CLASS_NONE
        if env.op("item_get_type", it) == env.const.ITEM_TYPE_HORSE then
            if env.has_item_property(it, env.const.ITP_MERCHANDISE) then
                local diff = env.op("item_get_difficulty", it) or 0
                if diff < min_diff then min_diff = diff end
                if diff == 1 then
                    base_count = base_count + 1
                    local spd = env.op("item_get_horse_speed", it) or 0
                    local man = env.op("item_get_horse_maneuver", it) or 0
                    if spd < min_spd then
                        min_spd = spd
                        min_man = man
                    elseif spd == min_spd and man < min_man then
                        min_man = man
                    end
                end
            end
        end
    end

    -- Pass 1b: fallback to lowest difficulty present if no difficulty-1 merchandise horses exist.
    if base_count > 0 then
        min_diff = 1
    elseif min_diff < 999999 then
        for it = 0, num_items - 1 do
            if env.op("item_get_type", it) == env.const.ITEM_TYPE_HORSE
                and env.has_item_property(it, env.const.ITP_MERCHANDISE)
                and (env.op("item_get_difficulty", it) or 0) == min_diff then
                base_count = base_count + 1
                local spd = env.op("item_get_horse_speed", it) or 0
                local man = env.op("item_get_horse_maneuver", it) or 0
                if spd < min_spd then
                    min_spd = spd
                    min_man = man
                elseif spd == min_spd and man < min_man then
                    min_man = man
                end
            end
        end
    end

    -- Pass 2: assign tier 1/2/3 purely from stats.
    for it = 0, num_items - 1 do
        if env.op("item_get_type", it) == env.const.ITEM_TYPE_HORSE then
            local diff = env.op("item_get_difficulty", it) or 0
            local spd = env.op("item_get_horse_speed", it) or 0
            local man = env.op("item_get_horse_maneuver", it) or 0
            local chg = env.op("item_get_horse_charge_damage", it) or 0
            local is_merch = env.has_item_property(it, env.const.ITP_MERCHANDISE)
            if base_count > 0 and is_merch and diff <= min_diff and spd <= min_spd and man <= min_man and chg <= 12 then
                classes[it] = env.const.HORSE_CLASS_PACK
            elseif diff <= 2 then
                classes[it] = env.const.HORSE_CLASS_LIGHT
            else
                classes[it] = env.const.HORSE_CLASS_WAR
            end
        end
    end

    _horse_classes = classes
    return classes
end

function mobility.ensure_horse_classes()
    if _horse_classes == nil then
        mobility.init_horse_classes()
    end
    return _horse_classes
end

function mobility.get_horse_class(item_id)
    local classes = mobility.ensure_horse_classes()
    return classes[item_id] or env.const.HORSE_CLASS_NONE
end

function mobility.calc_carry_and_speed(base_mult)
    base_mult = base_mult or 100
    local cur_mult = base_mult
    local classes = mobility.ensure_horse_classes()

    local use_dyn = cfg.is_dynamic()
    local stack_unit = cfg.is_unit_stacked()
    local formula_mode = cfg.get("inv_carry_formula_mode")
    local per_troop = cfg.get("inv_carry_per_troop")
    local pack_cap = cfg.get("inv_carry_pack_horse")
    local mount_cap = cfg.get("inv_carry_mount_horse")
    local a_flat = cfg.get("inv_carry_skl_a_flat")
    local a_pct_x10 = cfg.get("inv_carry_skl_a_pct_x10")
    local b_lead_flat = cfg.get("inv_carry_skl_b_lead_flat")
    local b_lead_pct_x10 = cfg.get("inv_carry_skl_b_lead_pct_x10")
    local b_dep_flat = cfg.get("inv_carry_skl_b_dep_flat")
    local b_dep_pct_x10 = cfg.get("inv_carry_skl_b_dep_pct_x10")
    local pct_cap = cfg.get("inv_carry_skl_pct_cap")
    local horse_bonus_pct = cfg.get("inv_horse_footman_bonus_pct")
    local horse_cap_pct = cfg.get("inv_horse_footman_cap_pct")
    local herd_ratio = cfg.get("inv_herd_ratio")
    local herd_pen_pct = cfg.get("inv_herd_penalty_pct")
    local ow_max_pct = cfg.get("inv_overweight_penalty_max_pct")

    local total_troops = math.max(1, env.op("party_get_num_companions", _mod.main_party) or 0)
    local footmen = 0
    local sum_skl = 0
    local best_skl = 0
    local num_stacks = env.op("party_get_num_companion_stacks", _mod.main_party) or 0

    for si = 0, num_stacks - 1 do
        local st_trp = env.op("party_stack_get_troop_id", _mod.main_party, si) or -1
        local st_size = env.op("party_stack_get_size", _mod.main_party, si) or 0
        local st_wnd = env.op("party_stack_get_num_wounded", _mod.main_party, si) or 0
        local st_healthy = math.max(0, st_size - st_wnd)

        if st_healthy > 0 and not env.is_troop_mounted(st_trp) then
            footmen = footmen + st_healthy
        end

        if env.is_troop_hero(st_trp) and not env.is_troop_wounded(st_trp) then
            local cur_skl = math.max(0, env.op("store_skill_level", _mod.skill_inventory_management, st_trp) or 0)
            sum_skl = sum_skl + cur_skl
            if cur_skl > best_skl then
                best_skl = cur_skl
            end
        end
    end

    local other_skl = math.max(0, sum_skl - best_skl)

    env.op("set_fixed_point_multiplier", 1000)
    local pack_horses = 0
    local mount_horses = 0
    local cargo_x1000 = 0
    local scan_ok, scan_err = pcall(function()
        local inv = env.inv()
        local inv_cap = env.op("troop_get_inventory_capacity", _mod.player_troop) or env.const.NUM_EQUIP_SLOTS

        for slot = env.const.NUM_EQUIP_SLOTS, inv_cap - 1 do
            local item_id = env.op("troop_get_inventory_slot", _mod.player_troop, slot) or -1
            if item_id >= 0 then
                local qty = use_dyn and (inv.slotGetQuantity(_mod.player_troop, slot) or 0) or 1
                if qty > 0 then
                    local itype = env.op("item_get_type", item_id) or -1
                    if itype == env.const.ITEM_TYPE_HORSE then
                        local hclass = classes[item_id] or 0
                        if hclass == env.const.HORSE_CLASS_PACK then
                            pack_horses = pack_horses + qty
                        elseif hclass >= env.const.HORSE_CLASS_LIGHT then
                            mount_horses = mount_horses + qty
                        end
                    else
                        local wt_x1000 = env.op("item_get_weight", item_id) or 0
                        if stack_unit and env.has_item_property(item_id, env.const.ITP_CONSUMABLE) then
                            local max_ammo = env.op("item_get_max_ammo", item_id) or 0
                            if max_ammo > 0 then
                                wt_x1000 = env.int_div(wt_x1000 * qty, max_ammo)
                            else
                                wt_x1000 = wt_x1000 * qty
                            end
                        else
                            wt_x1000 = wt_x1000 * qty
                        end
                        cargo_x1000 = cargo_x1000 + wt_x1000
                    end
                end
            end
        end
    end)
    env.op("set_fixed_point_multiplier", 100)
    if not scan_ok then
        error(scan_err, 0)
    end

    local troop_cap = total_troops * per_troop
    local pack_cap_total = pack_horses * pack_cap
    local mount_cap_total = mount_horses * mount_cap
    local base_cap = troop_cap + pack_cap_total + mount_cap_total

    local skl_flat, skl_pct_x10
    if formula_mode == 0 then
        skl_flat = sum_skl * a_flat
        skl_pct_x10 = sum_skl * a_pct_x10
    else
        skl_flat = best_skl * b_lead_flat + other_skl * b_dep_flat
        skl_pct_x10 = best_skl * b_lead_pct_x10 + other_skl * b_dep_pct_x10
    end

    skl_pct_x10 = env.clamp(skl_pct_x10, 0, pct_cap * 10)
    local capacity = env.int_div((base_cap + skl_flat) * (1000 + skl_pct_x10), 1000)
    if capacity < 1 then capacity = 1 end

    -- 1) Footmen riding bonus (light & war mounts).
    local mounted_foot = math.min(footmen, mount_horses)
    local foot_bonus_pct = 0
    if mounted_foot > 0 and horse_bonus_pct > 0 and horse_cap_pct > 0 then
        foot_bonus_pct = env.int_div(mounted_foot * 10 * horse_bonus_pct, total_troops)
        foot_bonus_pct = env.clamp(foot_bonus_pct, 0, horse_cap_pct)
        cur_mult = env.int_div(cur_mult * (100 + foot_bonus_pct), 100)
    end

    -- 2) Herd penalty when pack + mount horses exceed total_troops * inv_herd_ratio.
    local total_horses = pack_horses + mount_horses
    local herd_limit = total_troops * herd_ratio
    local herd_pen = 0
    if total_horses > herd_limit and herd_pen_pct > 0 then
        local excess = total_horses - herd_limit
        herd_pen = env.int_div(excess * herd_pen_pct, total_troops)
        herd_pen = env.clamp(herd_pen, 0, 50)
        if herd_pen > 0 then
            cur_mult = env.int_div(cur_mult * (100 - herd_pen), 100)
        end
    end

    -- 3) Overweight linear penalty up to inv_overweight_penalty_max_pct.
    local cargo_int = env.int_div(cargo_x1000, 1000)
    local ow_pct = 0
    if cargo_int > capacity and ow_max_pct > 0 then
        local excess = cargo_int - capacity
        ow_pct = env.int_div(excess * 100, capacity)
        ow_pct = env.clamp(ow_pct, 1, ow_max_pct)
        cur_mult = env.int_div(cur_mult * (100 - ow_pct), 100)
    end

    if cur_mult < 10 then cur_mult = 10 end
    local net_delta = cur_mult - base_mult

    _mobility_cache = {
        weight_x1000 = cargo_x1000,
        weight_int = cargo_int,
        capacity = capacity,
        pack_horses = pack_horses,
        mount_horses = mount_horses,
        total_horses = total_horses,
        overweight_pct = ow_pct,
        total_troops = total_troops,
        troop_cap = troop_cap,
        pack_cap = pack_cap_total,
        mount_cap = mount_cap_total,
        skl_flat = skl_flat,
        skl_pct_x10 = skl_pct_x10,
        mounted_foot = mounted_foot,
        foot_bonus_pct = foot_bonus_pct,
        herd_limit = herd_limit,
        herd_pen_pct = herd_pen,
        net_speed_delta = net_delta,
        speed_mult = cur_mult,
    }
    return cur_mult, _mobility_cache
end

function mobility.party_speed_multiplier(party_no, base_speed)
    if party_no ~= _mod.main_party then
        return base_speed
    end
    if cfg.speed_penalty_mode() == 0 then
        return base_speed
    end
    if type(_mod.is_party_on_water) == "function" and _mod.is_party_on_water(party_no) then
        return base_speed
    end
    local adjusted = mobility.calc_carry_and_speed(base_speed)
    return adjusted
end

function mobility.horse_extra_text(item_id, extra_text_id)
    if extra_text_id ~= 5 then return false, 0, nil end
    if env.op("item_get_type", item_id) ~= env.const.ITEM_TYPE_HORSE then
        return false, 0, nil
    end
    if not cfg.is_dynamic() or cfg.speed_penalty_mode() == 0 then
        return false, 0, nil
    end
    local hclass = mobility.get_horse_class(item_id)
    if hclass == env.const.HORSE_CLASS_PACK then
        return true, env.const.HORSE_TIP_COLOR_PACK, text.get("wse2_inv_pack_horse_tip")
    elseif hclass >= env.const.HORSE_CLASS_LIGHT then
        return true, env.const.HORSE_TIP_COLOR_MOUNT, text.get("wse2_inv_riding_horse_tip")
    end
    return false, 0, nil
end

function mobility.register_handlers(handlers)
    handlers.party_speed_multiplier = function(party_no, base_speed)
        local mult = mobility.party_speed_multiplier(party_no, base_speed)
        return true, mult
    end
    handlers.horse_extra_text = function(item_id, extra_text_id)
        local ok, col, str = mobility.horse_extra_text(item_id, extra_text_id)
        if not ok then return false, 0, "" end
        return true, col, str
    end
end

return mobility
