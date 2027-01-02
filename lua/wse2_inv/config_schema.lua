local env = require("wse2_inv.env")

local config = {}

local DEFAULTS = {
    -- Built-in feature switches (6 keys)
    enable_log = 0,
    use_list_inventory = 0,
    use_dynamic_inventory = 0,
    stack_consumables_by_unit = 0,
    can_stash_horses = 0,
    disable_inventory_speed_penalty = 0,

    -- Custom mobility & carry capacity keys (16 keys)
    inv_carry_formula_mode = 1,
    inv_carry_per_troop = 20,
    inv_carry_pack_horse = 100,
    inv_carry_mount_horse = 25,
    inv_carry_skl_a_flat = 25,
    inv_carry_skl_a_pct_x10 = 20,
    inv_carry_skl_b_lead_flat = 40,
    inv_carry_skl_b_lead_pct_x10 = 50,
    inv_carry_skl_b_dep_flat = 25,
    inv_carry_skl_b_dep_pct_x10 = 15,
    inv_carry_skl_pct_cap = 100,
    inv_horse_footman_bonus_pct = 2,
    inv_horse_footman_cap_pct = 30,
    inv_herd_ratio = 2,
    inv_herd_penalty_pct = 2,
    inv_overweight_penalty_max_pct = 60,

    -- Custom shop & economy keys (28 keys)
    inv_shop_use_current_faction = 0,
    inv_shop_prosperity_max = 100,
    inv_shop_weapon_target = 60,
    inv_shop_armor_target = 64,
    inv_shop_food_min_units = 200,
    inv_shop_food_max_units = 600,
    inv_shop_bulk_prod_min = 12,
    inv_shop_bulk_prod_max = 25,
    inv_shop_bulk_buy_step = 12,
    inv_shop_bulk_sell_step = 18,
    inv_shop_luxury_price_threshold = 500,
    inv_shop_luxury_prod_min = 3,
    inv_shop_luxury_prod_max = 8,
    inv_shop_luxury_nonprod_max = 2,
    inv_shop_luxury_buy_step = 26,
    inv_shop_luxury_sell_step = 39,
    inv_shop_luxury_extra_base = 450,
    inv_shop_luxury_extra_div = 10,
    inv_shop_horse_pack_min = 6,
    inv_shop_horse_pack_max = 20,
    inv_shop_horse_light_min = 10,
    inv_shop_horse_light_max = 30,
    inv_shop_horse_war_min = 1,
    inv_shop_horse_war_max = 6,
    inv_shop_min_gold_enabled = 0,
    inv_shop_min_gold_base = 3000,
    inv_shop_min_gold_max = 8000,
    inv_shop_staple_buy_step_town = 4,
    inv_shop_staple_buy_step_village = 6,
}

local RANGES = {
    enable_log = { 0, 1 },
    use_list_inventory = { 0, 1 },
    use_dynamic_inventory = { 0, 1 },
    stack_consumables_by_unit = { 0, 1 },
    can_stash_horses = { 0, 1 },
    disable_inventory_speed_penalty = { 0, 2 },

    inv_carry_formula_mode = { 0, 1 },
    inv_carry_per_troop = { 0, 10000 },
    inv_carry_pack_horse = { 0, 10000 },
    inv_carry_mount_horse = { 0, 10000 },
    inv_carry_skl_a_flat = { 0, 10000 },
    inv_carry_skl_a_pct_x10 = { 0, 10000 },
    inv_carry_skl_b_lead_flat = { 0, 10000 },
    inv_carry_skl_b_lead_pct_x10 = { 0, 10000 },
    inv_carry_skl_b_dep_flat = { 0, 10000 },
    inv_carry_skl_b_dep_pct_x10 = { 0, 10000 },
    inv_carry_skl_pct_cap = { 0, 1000 },
    inv_horse_footman_bonus_pct = { 0, 100 },
    inv_horse_footman_cap_pct = { 0, 100 },
    inv_herd_ratio = { 0, 100 },
    inv_herd_penalty_pct = { 0, 50 },
    inv_overweight_penalty_max_pct = { 0, 90 },

    inv_shop_use_current_faction = { 0, 1 },
    inv_shop_prosperity_max = { 1, 100000 },
    inv_shop_weapon_target = { 1, 1000 },
    inv_shop_armor_target = { 1, 1000 },
    inv_shop_food_min_units = { 0, 100000 },
    inv_shop_food_max_units = { 0, 100000 },
    inv_shop_bulk_prod_min = { 0, 10000 },
    inv_shop_bulk_prod_max = { 0, 10000 },
    inv_shop_bulk_buy_step = { 0, 10000 },
    inv_shop_bulk_sell_step = { 0, 10000 },
    inv_shop_luxury_price_threshold = { 0, 1000000 },
    inv_shop_luxury_prod_min = { 0, 10000 },
    inv_shop_luxury_prod_max = { 0, 10000 },
    inv_shop_luxury_nonprod_max = { 0, 10000 },
    inv_shop_luxury_buy_step = { 0, 10000 },
    inv_shop_luxury_sell_step = { 0, 10000 },
    inv_shop_luxury_extra_base = { 0, 1000000 },
    inv_shop_luxury_extra_div = { 1, 10000 },
    inv_shop_horse_pack_min = { 0, 1000 },
    inv_shop_horse_pack_max = { 0, 1000 },
    inv_shop_horse_light_min = { 0, 1000 },
    inv_shop_horse_light_max = { 0, 1000 },
    inv_shop_horse_war_min = { 0, 1000 },
    inv_shop_horse_war_max = { 0, 1000 },
    inv_shop_min_gold_enabled = { 0, 1 },
    inv_shop_min_gold_base = { 0, 10000000 },
    inv_shop_min_gold_max = { 0, 10000000 },
    inv_shop_staple_buy_step_town = { 0, 10000 },
    inv_shop_staple_buy_step_village = { 0, 10000 },
}

local ALIASES = {
    prosperity_max = "inv_shop_prosperity_max",
}

local _mod_defaults = {}

config.DEFAULTS = DEFAULTS
config.RANGES = RANGES

function config.list_keys()
    local keys = {}
    for k in pairs(DEFAULTS) do
        keys[#keys + 1] = k
    end
    table.sort(keys)
    return keys
end

function config.configure(mod_defaults)
    _mod_defaults = {}
    if type(mod_defaults) ~= "table" then return end
    for k, v in pairs(mod_defaults) do
        local canonical = ALIASES[k] or k
        if type(v) == "number" then
            _mod_defaults[canonical] = math.floor(v)
        end
    end
end

function config.get_default(key)
    local canonical = ALIASES[key] or key
    if _mod_defaults[canonical] ~= nil then
        return _mod_defaults[canonical]
    end
    return DEFAULTS[canonical] or 0
end

function config.get(key)
    local canonical = ALIASES[key] or key
    local def = config.get_default(canonical)
    local inv = env.inv()
    local val = def
    if inv and type(inv.getConfig) == "function" then
        local raw = inv.getConfig(canonical, def)
        if type(raw) == "number" then
            val = math.floor(raw)
        end
    end
    local rng = RANGES[canonical]
    if rng then
        val = env.clamp(val, rng[1], rng[2])
    end
    return val
end

function config.is_dynamic()
    return config.get("use_dynamic_inventory") == 1
end

function config.is_list()
    return config.get("use_list_inventory") == 1 or config.is_dynamic()
end

function config.is_unit_stacked()
    return config.is_dynamic() and config.get("stack_consumables_by_unit") == 1
end

function config.speed_penalty_mode()
    return config.get("disable_inventory_speed_penalty")
end

return config
