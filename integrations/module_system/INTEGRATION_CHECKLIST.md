# Module System Integration Checklist

This checklist guides open-source Warband module authors integrating `wse2-inventory-overhaul` into a Module System source tree. Every interface is mod-agnostic: module IDs, item ranges, troop slots, and custom text live strictly in your module's `config.lua` and private CSV files.

For opcode and callback contracts see [../../docs/modding-api.md](../../docs/modding-api.md).

---

## Step 1: Install the Shared Lua Layer & Bootstrap `main.lua`

1. Copy `lua/wse2_inv/` (including `lua/wse2_inv/lang/en/core.csv` and `lua/wse2_inv/lang/cns/core.csv`) into `<YourMod>/lua/wse2_inv/`.
2. Copy `lua/msfiles/header_operations.py` (containing opcodes `2700..2726` and `4000..4013`) into `<YourMod>/lua/msfiles/header_operations.py`. WSE2 resolves `game.op.<name>` from this file inside the Lua sandbox.
3. Create `<YourMod>/wse2_inv.ini` declaring the engine switches your module opts into (for example `use_dynamic_inventory = 1`, `stack_consumables_by_unit = 1`, `can_stash_horses = 1`, `disable_inventory_speed_penalty = 2`).
4. Create `<YourMod>/lua/<your_mod>/config.lua` (template in Step 2).
5. In `<YourMod>/lua/main.lua`, configure `package.path` relative to WSE2's `<ModDir>\lua\` working root and append the setup call **without overwriting existing handlers**:

```lua
-- wse2-inventory-overhaul integration
package.path = "./?.lua;./?/init.lua;" .. package.path
local wse2_inv_setup = require("wse2_inv.init")
wse2_inv_setup.setup(require("<your_mod>.config"))
```

`init.setup` automatically chains `OnGameLoad` (and optional `on_load_save` / `on_save` callbacks), loads `core.csv` plus your private CSVs, registers all `wse2_inv.callbacks` and `wse2_inv.handlers`, and installs zero-invasive `hookScript` overrides.

---

## Step 2: Author `config.lua` & Private Locale CSVs

### 2.1 Minimal Mod-Agnostic `config.lua` Template

```lua
-- <YourMod>/lua/<your_mod>/config.lua
return {
    -- Core identifiers (integer indices resolved from your compiled ID_* modules or build script).
    player_troop = 0,
    main_party = 0,
    temp_troop = -1,
    skill_inventory_management = 0,
    slot_troop_goods_clean_hour = 5400,

    -- Optional Lua default overrides (merged under <Module>/wse2_inv.ini > Lua defaults).
    defaults = {
        inv_carry_formula_mode = 1,
        inv_shop_prosperity_max = 100,
    },

    -- Private UTF-8 pipe-delimited CSVs loaded via Win32 long-path safe loader.
    -- Single table or list of { dir = "<mod_rel_dir>", file = "<filename>" }.
    locale_csv = {
        dir = "lua/<your_mod>/lang",
        file = "mod_strings.csv",
    },

    -- Companion switcher filter (return 1=allowed, -1=restricted, 0=hidden).
    companions = {
        ranges = {
            -- { companions_begin, companions_end },
        },
        level_locks = {
            -- { min_level = 10, troops = { trp_example_companion } },
        },
        story_locks = {
            -- { global = "g_example_flag", value = 1, troops = { trp_example_companion } },
        },
    },

    -- Fief & household chest mappings.
    chest = {
        towns_begin = -1,
        towns_end = -1,
        town_chest_begin = -1,
        castles_begin = -1,
        castles_end = -1,
        castle_chest_begin = -1,
        exceptions = {}, -- { [center_party_idx] = chest_troop_idx }
        household_troop = -1,
        owner_slot = 7,
        current_town_global = "current_town",
        player_court_global = "g_player_court",
        spouse_slot = 30,
        spouse_center_slot = 12,
        spouse_state_slot = 10,
    },

    -- Edible item ranges & optional baggage train item.
    food = {
        staple_begin = -1,
        staple_end = -1,
        extra_items = {},
        baggage_train_item = -1,
        slot_item_food_bonus = 1,
        food_morale_mul = 3,
        interval_hours = 12,
    },

    -- Auto-sell script customization.
    auto_sell = {
        value_script = nil,       -- optional script name returning unit value in reg0
        sell_factor_script = nil, -- optional script name returning percentage in reg0
        baggage_train_item = -1,
        skip_item_types = { 20 }, -- itp_type_book
        skip_items = {},
    },

    -- Optional custom script names for zero-invasive hookScript bindings (set false to disable).
    hooks = {
        -- copy_inventory = "copy_inventory",
        -- get_troop_item_amount = "get_troop_item_amount",
        -- sort_food = "sort_food",
        -- auto_sell = "auto_sell",
    },

    -- Economy & shop refresh configuration.
    economy = {
        trade_goods_begin = -1,
        trade_goods_end = -1,
        towns_begin = -1,
        towns_end = -1,
        villages_begin = -1,
        villages_end = -1,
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
        special_merchants = {},
    },

    -- Optional town bazaar staging troop (combined town merchant view).
    bazaar = {
        staging_troop = -1,
        current_town_global = "current_town",
    },

    -- Optional ordered-slot queue definitions (uses opcode 4011 + itemExtraTooltip).
    queues = {
        temp_troop = -1,
        defs = {
            -- [1] = { title_key = "my_queue_title", hint_key = "my_queue_hint", ... },
        },
    },

    -- Optional module-level callback extensions (run after built-in handlers).
    callbacks = {
        -- canSwitchInventoryTroop = function(troop_no, mode) return nil end,
        -- statusBarRefresh = function(center_no, mode, is_battle) end,
        -- windowClosed = function(center_no, orig_mode, committed, left_troop_no) end,
        -- itemExtraTooltip = function(is_left, troop_no, slot_no, item_id, imod, ordered_rank) return 0, nil end,
    },

    -- Optional save lifecycle hooks (chained cleanly after existing handlers).
    -- on_load_save = function(slot_no) end,
    -- on_save = function(slot_no) end,
}
```

### 2.2 Private Locale CSVs

Place module-specific strings under `<YourMod>/lua/<your_mod>/lang/en/mod_strings.csv` and `<YourMod>/lua/<your_mod>/lang/cns/mod_strings.csv` (UTF-8, pipe-delimited `key|value`). Do **not** modify `languages/*/ui.csv` or pollute `strings.txt` / `game_strings.csv`.

---

## Step 3: Declare Opcodes `4000..4013` in `header_operations.py`

Append the exact declarations below to `header_operations.py`:

```python
# wse2-inventory-overhaul opcodes (only 4013 belongs in can_fail_operations)
troop_inventory_slot_get_quantity = 4000  # (troop_inventory_slot_get_quantity, <dst>, <troop_id>, <slot_no>),
troop_inventory_slot_set_quantity = 4001  # (troop_inventory_slot_set_quantity, <troop_id>, <slot_no>, <quantity>),
troop_inventory_slot_add_quantity = 4002  # (troop_inventory_slot_add_quantity, <troop_id>, <slot_no>, <delta_qty>), -> reg0
troop_move_slot_item              = 4003  # (troop_move_slot_item, <src_trp>, <src_slot>, <dst_trp>, <dst_slot>, <move_qty>), -> reg0
troop_copy_inventory              = 4004  # (troop_copy_inventory, <dst_trp>, <src_trp>, <mode>),
troop_find_item_slot              = 4005  # (troop_find_item_slot, <dst>, <troop_id>, <item_id>, <imod>, [start_slot]),
change_screen_inventory_chest     = 4006  # (change_screen_inventory_chest, <chest_troop_id>),
set_inventory_status_bar_text     = 4007  # (set_inventory_status_bar_text, <left>, [left_col], [right], [right_col], [center], [center_col]),
set_inventory_left_title          = 4008  # (set_inventory_left_title, <string_id_or_sreg>),
wse_inv_get_config                = 4009  # (wse_inv_get_config, <dst>, <key_str_or_sreg>, [default_val]),
wse_inv_is_item_locked            = 4010  # (wse_inv_is_item_locked, <dst>, <item_id>, <imod>),
wse_inv_set_left_ordered_slots    = 4011  # (wse_inv_set_left_ordered_slots, [enabled], [target_troop_id]),
wse_inv_set_status_bar_tooltip    = 4012  # (wse_inv_set_status_bar_tooltip, <sec1>, [sec2], [sec3], [sec4]),
wse_inv_lua_call                  = 4013  # (wse_inv_lua_call, <handler_name_str_or_sreg>, [arg1], ..., [arg15]), [can_fail]

can_fail_operations += [
    wse_inv_lua_call,
]

lhs_operations += [
    troop_inventory_slot_get_quantity,
    troop_find_item_slot,
    wse_inv_get_config,
    wse_inv_is_item_locked,
]
```

---

## Step 4: What Needs Zero MS Edits vs. Thin 1-3 Line Wrappers

### 4.1 Zero-Invasive Scripts (No Module System Edits Required)

`lua/wse2_inv/compat.lua` binds these via `game.hookScript` at startup whenever present in your module:

1. `copy_inventory` — replaced with dynamic `copyInventory(dst, src, 2)`.
2. `get_troop_item_amount` — replaced with `store_item_kind_count` across dynamic inventory + equipment.
3. `sort_food` — replaced with dynamic slot ordering / `troop_sort_inventory`.
4. `auto_sell` — replaced with lock-aware, unit-scaled dynamic auto-selling.

### 4.2 Direct Engine -> Lua Callbacks (No Empty Stub Scripts Required)

`lua_bridge` calls `_G.wse2_inv.callbacks.<name>` directly before checking Module System scripts. Do **not** add empty stub scripts for:

1. `canSwitchInventoryTroop` (replaces `cf_wse_can_switch_inventory_troop`)
2. `statusBarRefresh` (replaces `wse_inventory_status_bar_refresh`)
3. `windowClosed` (replaces `wse_inventory_window_closed`)
4. `itemExtraTooltip` (replaces `wse_inventory_item_extra_tooltip`)

### 4.3 Thin `4013` Wrapper Pattern for Existing MS Entry Points

Where vanilla Module System code still executes inline (economy refresh, food consumption, chest open menus, queue staging, pricing formulas, dialogs, presentations), wrap only the narrow site with a safe `try_begin / else_try` fallback so the module runs identically even without Lua:

```python
(try_begin),
    (wse_inv_lua_call, "@handler_name", ":arg1", ":arg2"),
    # reg0 and s0 now hold optional Lua return values
(else_try),
    # <original vanilla bytecode preserved untouched>
(try_end),
```

Apply this pattern across the following Module System files as applicable to your mod:

1. **`module_scripts.py`**:
   - Shop refresh scripts (`refresh_center_goods_merchant`, `refresh_center_armor_merchant`, `refresh_center_weapon_merchant`, `refresh_center_horse_merchant`, `refresh_village_merchant`): call `econ_refresh_goods`, `econ_refresh_armor`, `econ_refresh_weapon`, `econ_refresh_horse`, `econ_refresh_village` (or `econ_refresh_armor_all`, `econ_refresh_weapon_all`, `econ_refresh_horse_all` when refreshing all towns in a batch, and `econ_refresh_special` for custom merchants).
   - Price calculation scripts: call `econ_buy_price` / `econ_sell_price`.
   - Party speed calculation: call `party_speed_multiplier`.
   - Extra item text tooltip script: call `horse_extra_text` and `should_skip_consumable_extra_tip`.
   - Consumable / feast rating / quest delivery helpers: call `feast_consume_round_robin`, `rate_feast`, `quest_required_qty`, `quest_has_enough`, `quest_remove_items`, `freelancer_needs_bread`.
   - Barter / auction / retirement / crafting budget helpers: call `get_item_unit_value`, `barter_item_value`, `auction_stock_value`, `retirement_inventory_value`, `budget_count_inputs`, `budget_remove_inputs`, `village_take_food_halve`.

2. **`module_triggers.py`**:
   - Daily merchant gold/inventory maintenance trigger: call `econ_daily_maintenance` only when a single trigger owns refreshing all configured `special_merchants` together (plus `econ_apply_gold_floor` for gold floors). When a trigger governs distinct special merchants or independent schedules, call `econ_refresh_special(merch_trp, target_slots, protected_item, refill_goods)` per merchant instead so unrelated merchants are not trimmed or refilled off-schedule.
   - Meat/perishable spoilage trigger: guard with `(neg|wse_inv_lua_call, "@should_skip_meat_spoil")` when `stack_consumables_by_unit = 1` is active.

3. **`module_simple_triggers.py`**:
   - Campaign food consumption tick: call `consume_food_round_robin` and `food_days_message`.
   - Periodic special merchant refresh ticks: call `econ_refresh_special(merch_trp, target_slots, protected_item, refill_goods)` per merchant when each merchant runs on its own schedule (or `econ_daily_maintenance` only when all `special_merchants` share that single tick).

4. **`module_game_menus.py`**:
   - Fief chest / household chest menu options: condition `can_open_fief_chest` / `can_open_household_chest`, consequence `open_fief_chest` / `open_household_chest`.
   - Combined town bazaar option (if enabled): condition `bazaar_can_open`, consequence `bazaar_open`.
   - Queue staging / collection menu options: `queue_arm_pending` (before populating items!), `queue_open_pending`, `queue_open_ready`.

5. **`module_dialogs.py`**:
   - Companion or artisan dialogs opening ordered queues, crafting budgets, or chest views: same `4013` wrapper pattern (`queue_arm_pending`, `queue_open_pending`, `queue_open_ready`, `budget_count_inputs`, `budget_remove_inputs`).
   - Quest turn-in dialogs counting or removing food packs: wrap with `quest_has_enough` / `quest_remove_items`.

6. **`module_presentations.py`**:
   - Inventory copy/swap hotkeys or custom inventory utility overlays: wrap with `u_key_copy` or `queue_expand_qty`.

7. **`module_skills.py`**:
   - Optional: update the `inventory_management` skill description if your module tunes carry capacity scaling to match `config.lua`.

---

## Step 5: Pitfalls & Mandatory Safety Rules

1. **Arm opcode `4011` *before* populating ordered queue troops**: Call `queue_arm_pending` (which invokes `setLeftOrderedSlots(1, target_troop_no)`) *before* calling `1530` / `1535` / `4003` so duplicate items remain unmerged in exact insertion order.
2. **Explicitly disarm `4011(0)` for pre-built finished chests**: Before opening a standard reward/output chest immediately after an ordered queue screen, call `setLeftOrderedSlots(0)` (or `4011` with `0`) so the finished container renders normally.
3. **Context-sensitive hover lines go through `itemExtraTooltip`**: Return context lines (queue ETA, slot-specific hints, restriction reasons) from `wse2_inv.callbacks.itemExtraTooltip` instead of global item extra-text scripts so identical items in the opposite pane are never polluted.
4. **Private CSVs avoid Windows `MAX_PATH` issues**: Load all custom strings via `loadLocaleCsv` (`lua/<your_mod>/lang/<lang>/<file>.csv`), which uses Win32 `CreateFileW` with automatic `\\?\` long-path handling and leaves `game_strings.csv` untouched.
5. **Respect CNS spacing rules**: In `cns` CSV values, follow vanilla Warband typography (one ASCII `0x20` after each CJK character, two spaces between CJK and non-punctuation ASCII, zero spaces after `(` / `[`, `0` or `1` space after `}` before CJK, ASCII half-width punctuation, no arrows `U+2191..U+2193` or em dashes `U+2014`).
6. **Never call `make_default()` or clobber unrelated globals**: Define only your module table inside `config.lua` and let `wse2_inv.init.setup` merge defaults cleanly.
7. **Always chain `OnGameLoad` / `OnLoadSave` / `OnSave`**: Do not overwrite `game.events.*` directly; pass `on_load_save` / `on_save` in `config.lua` so `env.chain_event` preserves existing handlers.
8. **Choose collision-free persistent slots**: Audit your `module_constants.py` (or compiled `.txt` slot literals) before assigning custom item/troop/party slots to prevent silent state corruption.
9. **Use `quick_strings` (`@handler`) instead of `strings.txt` for `4013` handler names**: `wse_inv_lua_call` accepts `qstr`, `str`, or `sreg`. Quick strings keep `strings.txt` and `game_strings.csv` completely clean and are immune to translation breaking handler lookup.
