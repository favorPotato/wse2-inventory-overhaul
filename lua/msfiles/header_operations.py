# Mod-agnostic Warband / WSE2 header_operations.py
# Compatible with WSELuaManager::loadOperations (msfiles/header_operations.py).

# Control flow & script dispatch
call_script = 1
try_end = 3
try_begin = 4
else_try = 5
try_for_range = 6
try_for_range_backwards = 7
try_for_parties = 11
try_for_agents = 12
store_script_param_1 = 21
store_script_param_2 = 22
store_script_param = 23

# Comparisons & input conditions
ge = 30
eq = 31
gt = 32
is_between = 33
set_result_string = 60
key_is_down = 70
key_clicked = 71

# Party & troop conditions
party_is_active = 132
player_has_item = 150
troop_has_item_equipped = 151
troop_is_mounted = 152

# Slots
troop_set_slot = 500
party_set_slot = 501
faction_set_slot = 502
item_set_slot = 507
troop_get_slot = 520
party_get_slot = 521
faction_get_slot = 522
item_get_slot = 527
troop_slot_eq = 540
party_slot_eq = 541
item_slot_eq = 547
troop_slot_ge = 560
party_slot_ge = 561
item_slot_ge = 567

# Presentations & messages
start_presentation = 900
presentation_set_duration = 902
display_message = 1106

# Merchandise probabilities
reset_item_probabilities = 1492
set_item_probability_in_merchandise = 1493

# Troops, inventories & items
troop_is_hero = 1507
troop_is_wounded = 1508
troop_ensure_inventory_space = 1510
troop_sort_inventory = 1511
troop_add_merchandise = 1512
troop_add_merchandise_with_faction = 1513
troop_add_gold = 1528
troop_remove_gold = 1529
troop_add_item = 1530
troop_remove_item = 1531
troop_clear_inventory = 1532
troop_equip_items = 1533
troop_inventory_slot_set_item_amount = 1534
troop_add_items = 1535
troop_remove_items = 1536
troop_inventory_slot_get_item_amount = 1537
troop_inventory_slot_get_item_max_amount = 1538
troop_loot_troop = 1539
troop_get_inventory_capacity = 1540
troop_get_inventory_slot = 1541
troop_get_inventory_slot_modifier = 1542
troop_set_inventory_slot = 1543
troop_set_inventory_slot_modifier = 1544
item_get_type = 1570

# Parties
party_get_num_companions = 1601
party_get_num_prisoners = 1602
party_get_num_companion_stacks = 1650
party_stack_get_troop_id = 1652
party_stack_get_size = 1653
party_stack_get_num_wounded = 1654
party_get_skill_level = 1685

# Screens, menus & triggers
change_screen_loot = 2041
change_screen_trade = 2042
change_screen_equip_other = 2043
jump_to_menu = 2060
set_trigger_result = 2075

# Arithmetic, stores & globals
val_add = 2105
val_sub = 2106
val_mul = 2107
val_div = 2108
val_mod = 2109
val_min = 2110
val_max = 2111
val_clamp = 2112
store_mod = 2119
store_add = 2120
store_sub = 2121
store_mul = 2122
store_div = 2123
set_fixed_point_multiplier = 2124
assign = 2133
store_random_in_range = 2136
store_troop_gold = 2149
store_item_kind_count = 2165
store_free_inventory_capacity = 2167
store_skill_level = 2170
store_character_level = 2171
store_faction_of_party = 2204
store_item_value = 2230
store_current_hours = 2270

# Strings
str_clear = 2319
str_store_string = 2320
str_store_troop_name = 2322
str_store_item_name = 2325
str_store_party_name = 2330

# Warband 1.161+ item stats & properties (2700..2726)
item_get_weight = 2700
item_get_value = 2701
item_get_difficulty = 2702
item_get_head_armor = 2703
item_get_body_armor = 2704
item_get_leg_armor = 2705
item_get_hit_points = 2706
item_get_weapon_length = 2707
item_get_speed_rating = 2708
item_get_missile_speed = 2709
item_get_max_ammo = 2710
item_get_accuracy = 2711
item_get_shield_height = 2712
item_get_horse_scale = 2713
item_get_horse_speed = 2714
item_get_horse_maneuver = 2715
item_get_food_quality = 2716
item_get_abundance = 2717
item_get_thrust_damage = 2718
item_get_thrust_damage_type = 2719
item_get_swing_damage = 2720
item_get_swing_damage_type = 2721
item_get_horse_charge_damage = 2722
item_has_property = 2723
item_has_capability = 2724
item_has_modifier = 2725
item_has_faction = 2726

# wse2-inventory-overhaul plugin opcodes (4000..4013)
troop_inventory_slot_get_quantity = 4000
troop_inventory_slot_set_quantity = 4001
troop_inventory_slot_add_quantity = 4002
troop_move_slot_item = 4003
troop_copy_inventory = 4004
troop_find_item_slot = 4005
change_screen_inventory_chest = 4006
set_inventory_status_bar_text = 4007
set_inventory_left_title = 4008
wse_inv_get_config = 4009
wse_inv_is_item_locked = 4010
wse_inv_set_left_ordered_slots = 4011
wse_inv_set_status_bar_tooltip = 4012
wse_inv_lua_call = 4013

lhs_operations = [
    store_script_param_1,
    store_script_param_2,
    store_script_param,
    troop_get_slot,
    party_get_slot,
    faction_get_slot,
    item_get_slot,
    troop_inventory_slot_get_item_amount,
    troop_inventory_slot_get_item_max_amount,
    troop_get_inventory_capacity,
    troop_get_inventory_slot,
    troop_get_inventory_slot_modifier,
    item_get_type,
    party_get_num_companions,
    party_get_num_prisoners,
    party_get_num_companion_stacks,
    party_stack_get_troop_id,
    party_stack_get_size,
    party_stack_get_num_wounded,
    party_get_skill_level,
    val_add,
    val_sub,
    val_mul,
    val_div,
    val_mod,
    val_min,
    val_max,
    val_clamp,
    store_mod,
    store_add,
    store_sub,
    store_mul,
    store_div,
    assign,
    store_random_in_range,
    store_troop_gold,
    store_item_kind_count,
    store_free_inventory_capacity,
    store_skill_level,
    store_character_level,
    store_faction_of_party,
    store_item_value,
    store_current_hours,
    item_get_weight,
    item_get_value,
    item_get_difficulty,
    item_get_head_armor,
    item_get_body_armor,
    item_get_leg_armor,
    item_get_hit_points,
    item_get_weapon_length,
    item_get_speed_rating,
    item_get_missile_speed,
    item_get_max_ammo,
    item_get_accuracy,
    item_get_shield_height,
    item_get_horse_scale,
    item_get_horse_speed,
    item_get_horse_maneuver,
    item_get_food_quality,
    item_get_abundance,
    item_get_thrust_damage,
    item_get_thrust_damage_type,
    item_get_swing_damage,
    item_get_swing_damage_type,
    item_get_horse_charge_damage,
    troop_inventory_slot_get_quantity,
    troop_find_item_slot,
    wse_inv_get_config,
    wse_inv_is_item_locked,
]

global_lhs_operations = [
    val_add,
    val_sub,
    val_mul,
    val_div,
    val_max,
    val_min,
    val_mod,
]

can_fail_operations = [
    ge,
    eq,
    gt,
    is_between,
    key_is_down,
    key_clicked,
    party_is_active,
    player_has_item,
    troop_has_item_equipped,
    troop_is_mounted,
    troop_slot_eq,
    party_slot_eq,
    item_slot_eq,
    troop_slot_ge,
    party_slot_ge,
    item_slot_ge,
    troop_is_hero,
    troop_is_wounded,
    item_has_property,
    item_has_capability,
    item_has_modifier,
    item_has_faction,
    wse_inv_lua_call,
]
