# Modding API & Configuration Reference

This document specifies the runtime configuration model, dynamic inventory storage invariants, VM opcode contracts, optional engine-to-mod callbacks, and savegame formats implemented by `wse2_inv` for Mount & Blade: Warband Script Enhancer 2 (WSE2).

For repository overview and installation see [README.md](../README.md). For internal subsystem architecture see [architecture.md](./architecture.md). For verified engine offsets and ABI layouts see [docs/abi/](./abi/).

---

## 1. Configuration Switches, Precedence & Coupling

All built-in feature switches default to `0`. Boolean keys accept `0`/`1` or `false`/`true`; `disable_inventory_speed_penalty` is a tri-state integer (`0`/`1`/`2`). Additional custom integer keys may be defined in `<Module>/wse2_inv.ini` and queried through opcode `4009`.

### 1.1 Keys

- `use_list_inventory` (default `0`): Replaces the native 96-slot icon grid with the searchable, sortable, filterable list inventory UI, companion switcher, comparison tooltips, item locking (`.sav.locks`), opcodes `4008`, `4010`, and `4011`, and the `wse_inventory_window_closed` callback.
- `use_dynamic_inventory` (default `0`): Replaces the native fixed `m_items[96]` troop inventory array with dynamic stack-compressed storage (`TroopDynInv`), installs dynamic VM opcode hooks (`24` vanilla overrides + `4000..4007`, `4012`), and switches `.sav` troop serialization to the V1 variable-length format.
- `stack_consumables_by_unit` (default `0`): Splits and stores `itp_consumable` (`0x02000000`) items as single consumable units (`1` unit per quantity) instead of whole bags/packs. Requires `use_dynamic_inventory = 1`.
- `can_stash_horses` (default `0`): Allows storing `itp_type_horse` (`0x01`) items in `iwm_chest` (`m_mode == 3`) containers via transfer or unequip.
- `disable_inventory_speed_penalty` (default `0`, tri-state `0` / `1` / `2`): Controls the campaign map goods-weight and spare-horse speed penalty in `mbParty::calculateSpeed`:
  - `0`: Keep penalty for all parties (vanilla or dynamic scan depending on `use_dynamic_inventory`).
  - `1`: Bypass penalty for all parties.
  - `2`: Bypass penalty for the player's main party only (`party->m_no == game->mainPartyNo()`); AI parties keep their penalty.
- `enable_log` (default `0`): Diagnostic logging switch. Writes `wse2_inv.log` next to `XINPUT1_3.dll` only when set to `1`.
- **Custom integer keys**: Any other key in `<Module>/wse2_inv.ini` whose value parses as a base-10 integer (or `true` = `1` / `false` = `0`) is retained in an ASCII case-insensitive integer map for queries via opcode `4009` (`wse_inv_get_config`). Non-integer lines (floats, strings, trailing garbage) are silently skipped. Custom keys placed in `<game_dir>/wse2_inv.ini` are ignored.

### 1.2 Two-File Configuration Model & Precedence

Configuration is resolved from two plain `key = value` files (no `[section]` header needed), from lowest to highest precedence; `<Module>/wse2_inv.ini` overrides only the keys it explicitly declares:

1. **`<game_dir>/wse2_inv.ini`** (optional; lowest priority, `1 MiB` limit) — Intended for save-safe global user defaults that work on any unmodified module. Strictly whitelisted to `enable_log`, `use_list_inventory`, and `can_stash_horses`; all module-integration switches (`use_dynamic_inventory`, `stack_consumables_by_unit`, `disable_inventory_speed_penalty`) and custom integer keys placed here are silently ignored so unmodified modules and vanilla saves cannot be broken by a global setting.
2. **`<Module>/wse2_inv.ini`** (module-owned; highest priority, `1 MiB` limit) — Loaded from `<g_modulePath>/wse2_inv.ini` inside `mbCoreGame::initialize`. Accepts all `6` built-in switches and arbitrary custom integer keys. Modules opt into dynamic inventory, consumable stacking, or speed-penalty hooks strictly by shipping this file.

Example `<game_dir>/wse2_inv.ini` (optional global defaults):

```ini
enable_log = 0
use_list_inventory = 1
can_stash_horses = 0
```

Example `<Module>/wse2_inv.ini` (module opt-in):

```ini
use_list_inventory = 1
use_dynamic_inventory = 1
stack_consumables_by_unit = 1
can_stash_horses = 1
disable_inventory_speed_penalty = 2
```

### 1.3 INI Syntax Rules

- Leading UTF-8 BOM (`0xEF 0xBB 0xBF`) is stripped.
- `;` and `#` start full-line or inline comments.
- Plain top-level `key = value` lines are active by default. An optional `[global]` header is tolerated for compatibility; any other `[section]` header is skipped so stale per-module sections never leak into the active scope.
- Keys are matched ASCII case-insensitively. Unknown keys with valid integer values (or `true` / `false`) in `<Module>/wse2_inv.ini` are stored as custom integer keys readable via opcode `4009`; all other unknown or non-whitelisted lines are ignored.
- Boolean values accept `true` / `false` (case-insensitive) or a base-10 integer (`0` = `false`, any non-zero integer = `true`). Tri-state `disable_inventory_speed_penalty` accepts `0`, `1`, `2` (`false` -> `0`, `true` -> `1`); out-of-range integers (`< 0` or `> 2`) and values with trailing garbage are rejected during INI parsing (`NormalizeConfig` resets out-of-range struct values to `0`).

### 1.4 Forced Coupling & Hook Isolation

`NormalizeConfig` and `InstallConfiguredFeatureHooks` (in [src/core/config.cpp](../src/core/config.cpp)) enforce strict coupling and minimize the active hook surface:

- **Opcode `4009` (`wse_inv_get_config`) and opcode `4013` (`wse_inv_lua_call`) are always available.** `InstallWseOpcodeDispatchHook()` is installed unconditionally and passes all non-plugin opcodes straight through to the original `mbStatement::executeWSE`.
- **The `wse2_inv` Lua bridge hooks (`WSELuaManager::doMainScript`, `WSELuaManager::~WSELuaManager`) are installed unconditionally** whenever `lua5164.dll` is loaded by WSE2. Unconditional helpers are always bound; list-only and dynamic helpers are registered only when their respective switches are enabled.
- **`use_dynamic_inventory = 1` forces `use_list_inventory = 1`**. The native fixed-grid UI cannot display arbitrary-length inventories or stacked quantities.
- **`use_dynamic_inventory = 0` forces `stack_consumables_by_unit = 0`** and installs **zero** dynamic storage, `.sav` V1, or opcode `4000..4007` / `4012` hooks. Troop storage and `.sav` serialization remain 100% vanilla `m_items[96]`.
- When **`use_list_inventory = 1` and `use_dynamic_inventory = 0`**, only the list UI hooks, `.sav.locks` sidecar hooks, `wse_inventory_window_closed`, and opcodes `4008` / `4010` / `4011` are active (alongside unconditional `4009` / `4013`).

### 1.5 Independent Switch Semantics

- **`can_stash_horses = 1`**: Patches `mbInventoryWindow::chestHorseCheck` (`JNE -> JMP`) and unblocks `itp_type_horse` (`0x01`) transfers and unequips into `iwm_chest` (`m_mode == 3`).
- **`disable_inventory_speed_penalty`**:
  - `0`: When `use_dynamic_inventory = 0`, no speed hook is installed (100% vanilla). When `use_dynamic_inventory = 1`, `mbParty::calculateSpeed` sums dynamic `kItemTypeGoods` weights (applying `1 / M` unit scaling when `stack_consumables_by_unit = 1`) and `kItemTypeHorse` quantities for all parties.
  - `1`: Unconditionally jumps past the `tf_hero` inventory goods-weight and spare-horse scan inside `mbParty::calculateSpeed` for all parties (takes precedence over the dynamic speed loop when `use_dynamic_inventory = 1`).
  - `2`: Hooks `mbParty::calculateSpeed` with a party-aware helper that skips the goods-weight and spare-horse scan when `party->m_no == game->mainPartyNo()`. For all other (AI) parties, it runs the vanilla `m_items[96]` loop when `use_dynamic_inventory = 0` or the dynamic loop when `use_dynamic_inventory = 1`.

---

## 2. Dynamic Slot Model & Core Invariants (`use_dynamic_inventory = 1`)

### 2.1 Slot Index Mapping & `InvEntry` Layout

- Script equipment slots `0..9` (`num_equipment_kinds = 10`) map directly to native `MbTroop::equipment()`.
- Script inventory slots `10+` map to 0-based `TroopDynInv::entries[slot_no - 10]`.
- Each inventory entry is a 12-byte `InvEntry` struct (defined in [src/core/inv_core_logic.hpp](../src/core/inv_core_logic.hpp)):

```cpp
struct InvEntry {
    int32_t  item_id;    // -1 when empty
    uint32_t item_flags; // bits 24..31: modifier (< 43); low 24 bits: HP or ammo consumed
    int32_t  quantity;   // <= 0 when empty
};
```

- `isEmpty()` evaluates true iff `item_id < 0 || quantity <= 0`.
- Item modifier (`imod`) occupies bits `24..31` and is clamped to `< 43`. Low 24 bits hold ammo consumed or remaining hit points.
- The hard upper bound on slot index and serialized save entry count is `1,048,576`.
- `TroopDynInv` is the single source of truth for inventory contents. Native `MbTroop::inventory()` (`m_items[0..95]`) is kept cleared to `{-1, 0}` at all times.

### 2.2 Three Critical Invariants for Module System Loops

1. **Capacity is a dynamic iteration upper bound, not an occupied item count.**
   `troop_get_inventory_capacity` (`1540`) returns `10 + max(vanillaCap, entries.size() + 16)`, where `vanillaCap` is `90` for non-heroes or `30 + 6 * min(inventory_management_skill, max_skill)` (capped at `96`) for heroes. `store_free_inventory_capacity` (`2167`) returns `invCap - usedSlots`, guaranteed `>= 16`. Scripts must never assume capacity is fixed at `106` or equals the number of items present.
2. **In-place holes persist until explicit compaction boundaries.**
   Clearing or depleting a slot via `troop_remove_item(s)`, `troop_set_inventory_slot` (`-1`), opcode `4001` / `4002` (`<= 0`), or opcode `4003` (move) zeroes the entry **in-place** to `{-1, 0, 0}` without shifting subsequent indices mid-loop. Holes are compacted and mergeable stacks are combined (`compactAndMerge`) only at six defined boundaries:
   - `mbTroopInventory::compactSort`
   - End of `mbGame::addMerchandiseToTroop`
   - `mbInventoryWindow::open`
   - `troop_sort_inventory` (`1511`)
   - `.sav` serialization (`mbGame::saveTroops`)
   - `troop_copy_inventory` (`4004`) modes `0` and `2`

   Loops iterating `10 .. capacity - 1` must skip slots with `item_id < 0` and read slot stack counts via opcode `4000` (`troop_inventory_slot_get_quantity`) instead of assuming `1` item per non-empty slot.
3. **`troop_set_inventory_slot` (`1543`) always resets quantity to `1`.**
   Writing `item_id >= 0` to `slot_no >= 10` grows `entries` if needed (within `invCap`) and sets `quantity = 1`, even for unit-stacked consumables. `troop_set_inventory_slot_modifier` (`1544`) updates modifier bits while preserving `quantity`. Use `troop_add_item(s)` or opcodes `4001` / `4002` / `4003` to create or adjust multi-unit stacks.

### 2.3 Storage Merge Rules & `stack_consumables_by_unit`

- **`IsCanonicalFull`**: Returns true when `low24 == maxHitPoints` (modifier-adjusted) for `Horse` (`0x01`), `Shield` (`0x07`), and `Animal` (`0x13`); returns true when `low24 == 0` for all other item types.
- **`CanMergeInStorage`**:
  - For `itp_consumable` (`0x02000000`), returns `stack_consumables_by_unit`. When `0`, consumables never merge in storage and stay as `qty = 1` bags so legacy per-slot food and spoilage scripts continue seeing distinct bags with `low24` consumed counters. When `1`, consumables always merge by `(item_id, imod)` with `low24` normalized to `0`.
  - For non-consumables, returns `IsCanonicalFull`. Damaged shields/horses and partially depleted ammo quivers remain separate `qty = 1` entries.
- **Unit scaling when `stack_consumables_by_unit = 1`**:
  Define `M = maxAmmo > 0 ? maxAmmo : 1`. Scaling applies **exclusively** to `itp_consumable` items and does not affect `Arrows`, `Bolts`, `Crossbow`, `Thrown`, `Pistol`, `Musket`, or `Bullets` ammo types.
  - **Unit weight**: `weight / M`.
  - **Fresh display unit price**: `packPrice <= 0 ? 0 : max(1, (packPrice + M / 2) / M)`.
  - **Cumulative trade rounding (`CalcCumulativePackShareDelta`)**: Defines `total(cum) = max(1, (|cum| * packPrice + M / 2) / M)` (`0` when `cum == 0` or `packPrice <= 0`). Each trade charges `total(cumAfter) - total(cumBefore)` so buying or selling `M` single units sums to exactly `packPrice` with zero drift (a single unit floors at `1` denar whenever `packPrice > 0`). `game_event_buy_item` and `game_event_sell_item` fire once per full `M` units crossed.
  - **Pack expansion sites** (multiplying pack counts by `M` with saturation): `troop_add_item` (`1530`), `troop_add_items` (`1535`), `mbGame::addItemToPlayer`, `mbGame::addMerchandiseToTroop`, `mbTroop::readStream`, and equipped-slot loot draws inside `troop_loot_troop` (`1539`).
  - `troop_remove_items` (`1536`) writes `reg0 = sum(meta.value * removedUnits)` without dividing `meta.value` by `M`.

---

## 3. Intercepted Vanilla VM Opcodes (`use_dynamic_inventory = 1`)

When `use_dynamic_inventory = 1`, [src/core/vm_opcodes.cpp](../src/core/vm_opcodes.cpp) intercepts `24` vanilla opcodes inside `mbStatement::execute` (preserving `this_or_next` and `neg` flags via `g_skipStatement` and `g_scriptError`).

| Opcode | Name | Parameters | Dynamic-Mode Semantics |
| --- | --- | --- | --- |
| `150` | `player_has_item` | `(item_id)` | Conditional. True if `item_id` exists in player dynamic inventory or equipment `0..9`. |
| `151` | `troop_has_item_equipped` | `(troop_id, item_id)` | Conditional. True if `item_id` is in `troop_id` equipment `0..9`. |
| `152` | `troop_is_mounted` | `(troop_id)` | Conditional. True if equipment slot `8` (horse) is valid. |
| `1510` | `troop_ensure_inventory_space` | `(troop_id, value)` | Safe no-op (dynamic storage expands automatically). |
| `1511` | `troop_sort_inventory` | `(troop_id)` | Runs `compactAndMerge` and sorts `TroopDynInv` by value descending. |
| `1512` | `troop_add_merchandise` | `(troop_id, item_type, value)` | Delegates to `mbGame::addMerchandiseToTroop` (with dynamic pack expansion and end-of-call compaction). |
| `1513` | `troop_add_merchandise_with_faction` | `(troop_id, faction_id, item_type, value)` | Same as `1512`, forwarding `faction_id`. |
| `1530` | `troop_add_item` | `(troop_id, item_id, [modifier])` | Initializes flags, applies `modifier` (`1..42`), adds `M` units if unit-stacked consumable else `1`. |
| `1531` | `troop_remove_item` | `(troop_id, item_id)` | Removes `1` unit (inventory first, then equipment). Does **not** modify `reg0`. |
| `1532` | `troop_clear_inventory` | `(troop_id)` | Clears `TroopDynInv` completely (leaves equipment `0..9` intact). |
| `1533` | `troop_equip_items` | `(troop_id)` | Runs dynamic `mbTroop::equipItems(t, 0, false, false)`. |
| `1534` | `troop_inventory_slot_set_item_amount` | `(troop_id, slot_no, value)` | On unit-stacked consumables: safe no-op that clears `low24 = 0` without changing `quantity`. Otherwise calls native `setAmmo`. |
| `1535` | `troop_add_items` | `(troop_id, item_id, number)` | Delegates to `mbGame::addItemsToTroop` (adds `number * M` saturating for unit-stacked consumables). |
| `1536` | `troop_remove_items` | `(troop_id, item_id, number)` | Removes up to `number` units (inventory first, then equipment) and writes unscaled `totalValue` to `reg0`. |
| `1537` | `troop_inventory_slot_get_item_amount` | `(dst, troop_id, slot_no)` | On unit-stacked consumables: writes literal `1`. Otherwise returns native remaining ammo. |
| `1538` | `troop_inventory_slot_get_item_max_amount` | `(dst, troop_id, slot_no)` | Returns native max ammo (`0` if slot empty or invalid). |
| `1539` | `troop_loot_troop` | `(target_troop, source_troop, probability)` | Snapshots source first (safe when `target == source`); see loot rules below. |
| `1540` | `troop_get_inventory_capacity` | `(dst, troop_id)` | Returns `10 + max(vanillaCap, entries.size() + 16)`. |
| `1541` | `troop_get_inventory_slot` | `(dst, troop_id, slot_no)` | Returns `item_id` or `-1` if empty/OOB/invalid. |
| `1542` | `troop_get_inventory_slot_modifier` | `(dst, troop_id, slot_no)` | Returns raw modifier (`0` if empty/OOB/invalid). |
| `1543` | `troop_set_inventory_slot` | `(troop_id, slot_no, item_id)` | `< 0` clears slot in-place; `>= 0` sets `item_id` and resets `quantity = 1` (bounded by `invCap`). |
| `1544` | `troop_set_inventory_slot_modifier` | `(troop_id, slot_no, imod)` | Updates modifier (`0..42`), normalizes flags, preserves `quantity`. |
| `2165` | `store_item_kind_count` | `(dst, item_id, [troop_id])` | Counts matching units in dynamic inventory and equipment (`troop_id` defaults to player). |
| `2167` | `store_free_inventory_capacity` | `(dst, [troop_id])` | Returns `invCap - usedSlots`, guaranteed `>= 16` (`troop_id` defaults to player). |

### Notable Opcode Subtleties

- **`1531` vs `1536`**: `troop_remove_item` (`1531`) removes `1` unit and leaves `reg0` untouched. `troop_remove_items` (`1536`) removes up to `number` units and writes the accumulated unscaled `meta.value * removedUnits` into `reg0`.
- **`1534` and `1537` under `stack_consumables_by_unit = 1`**: Because consumable stack quantities represent individual remaining units, `1534` acts as a safe no-op that clears `low24` to `0` without altering `quantity`, and `1537` returns literal `1`.
- **`1539` (`troop_loot_troop`) execution**:
  1. Snapshots `source_troop` equipment and `TroopDynInv` before mutating `target_troop` (safe when `target_troop == source_troop`). Returns immediately if `probability <= 0`.
  2. **Loop 1 (`itp_always_loot = 0x2000`)**: Copies every `itp_always_loot` item unconditionally, expanding `srcEquip` consumables to `M` units when `stack_consumables_by_unit = 1` and preserving `srcInv` quantities verbatim.
  3. **Loop 2 (10 random draws)**: Computes `totalWeight` across all valid items in the pool, including `itp_unique` and `itp_always_loot` (`srcEquip` weight `1`, `srcInv` weight `quantity`), sets `denom = max(50, totalWeight)`, and draws using 15-bit RNG when `denom <= 32768` or 30-bit RNG otherwise. Skips any drawn candidate carrying `itp_unique` or `itp_always_loot`, then evaluates the vanilla value probability curve and `setModifierQuality(0.1f)`. Each hit transfers `1` unit for `srcInv` items, or `M` units for unit-stacked `srcEquip` consumables.

---

## 4. New WSE2 Opcodes (`4000..4013`) & `header_operations.py`

### 4.1 Activation Gates & Execution Traits

- Opcodes **`4000..4007`** and **`4012`** require `use_dynamic_inventory = 1`.
- Opcodes **`4008`**, **`4010`**, and **`4011`** require `use_list_inventory = 1` (therefore active when either `use_list_inventory = 1` or `use_dynamic_inventory = 1`).
- Opcodes **`4009`** and **`4013`** are **unconditional** (active even when both `use_list_inventory = 0` and `use_dynamic_inventory = 0`).
- Only **`4013`** is a `can_fail_operations` opcode (silently returns `false` when Lua is unavailable or the handler is unregistered so `try_begin / else_try` can fall back cleanly).
- Only **`4000`**, **`4005`**, **`4009`**, and **`4010`** are `lhs_operations` (writing operand 0).
- Opcodes **`4002`** and **`4003`** write their return values to **`reg0`**; **`4013`** optionally writes `reg0` and `s0` from Lua return values.

### 4.2 Per-Opcode Specification

1. **`4000` — `troop_inventory_slot_get_quantity` `(dst, troop_id, slot_no)` [LHS]**
   For `slot_no` in `0..9`, returns `1` if the equipment slot holds a valid item else `0`. For `slot_no >= 10`, returns `entry.quantity` (`0` if empty, out of bounds, or invalid troop).

2. **`4001` — `troop_inventory_slot_set_quantity` `(troop_id, slot_no, quantity)`**
   No-op on empty slot, out-of-bounds index, or invalid troop. For `0..9`, `quantity <= 0` clears the equipment slot and `quantity >= 1` clamps to `1`. For `>= 10`, `quantity <= 0` clears the slot in-place and `quantity > 0` sets `entry.quantity`.

3. **`4002` — `troop_inventory_slot_add_quantity` `(troop_id, slot_no, delta_quantity)` -> `reg0`**
   Sets `reg0 = 0` on empty slot, out-of-bounds index, or invalid troop. For `0..9`, `1 + delta_quantity <= 0` clears the slot and sets `reg0 = 0`; otherwise keeps the item and sets `reg0 = 1`. For `>= 10`, computes saturating `quantity + delta_quantity`: if `<= 0`, clears in-place and sets `reg0 = 0`; otherwise updates the slot and writes the new quantity to `reg0`.

4. **`4003` — `troop_move_slot_item` `(src_troop_id, src_slot_no, dst_troop_id, dst_slot_no, move_qty)` -> `reg0`**
   Writes the landed destination script slot index to `reg0`, or `-1` on failure.
   - An empty, negative, or out-of-bounds (`>= 10 + 1,048,576`) `src_slot_no` always returns `-1`, including when `src_troop_id == dst_troop_id && src_slot_no == dst_slot_no`.
   - `move_qty <= 0 || move_qty >= srcQty` performs a full-stack move.
   - Moving a valid non-empty slot to the exact same `(troop_id, slot_no)` returns `dst_slot_no`.
   - `dst_slot_no == -1` auto-places via `addItems` and returns `invIdx + 10`.
   - `dst_slot_no` in `0..9` equips `1` unit and returns any displaced equipment into `srcInv` via `addItems`.
   - `dst_slot_no >= 10` (bounded by `dstInvIdx < 1,048,576`):
     - Empty target: places items (returns `-1` if the item is non-mergeable and `actualMove > 1`).
     - Occupied target with matching mergeable key: saturating merge.
     - Occupied target with different or non-mergeable item: swaps on full-stack move (when source is an equipment slot, requires `dst.quantity == 1`). Partial split onto an occupied non-matching slot returns `-1`.

5. **`4004` — `troop_copy_inventory` `(dst_troop_id, src_troop_id, mode)`**
   - `mode == 0`: Replaces `dstInv` with `srcInv` and runs `compactAndMerge`.
   - `mode == 1`: Appends `srcInv` into `dstInv` via `addItems` (snapshots source first, safe when `dst == src`).
   - `mode == 2`: Replaces both `dstInv` and `dstEquip[0..9]`, compacting `dstInv`.
   - Any other `mode`: no-op.

6. **`4005` — `troop_find_item_slot` `(dst, troop_id, item_id, imod, [start_slot])` [LHS]**
   Searches inventory slots `>= 10` only (equipment `0..9` is never scanned). `imod < 0` matches any modifier; `imod >= 0` matches the exact modifier. `start_slot` defaults to `10` and is clamped to `>= 10`. Returns the first matching script slot index `>= 10`, or `-1`.

7. **`4006` — `change_screen_inventory_chest` `(chest_troop_id)`**
   Enqueues the inventory window (`type 2`) with a one-shot flag consumed inside `mbInventoryWindow::open`, switching window mode from loot (`1`) to chest (`3`, `iwm_chest`) targeting `chest_troop_id`.

8. **`4007` — `set_inventory_status_bar_text` `(left_str_or_sreg, [left_color_argb], [right_str_or_sreg], [right_color_argb], [center_str_or_sreg], [center_color_argb])`**
   Replaces the right-pane footer in dynamic mode with custom text (automatically applying CJK/ASCII boundary spacing). Accepts up to three independently colored segments: `left` (left-aligned), `right` (right-aligned), and optional `center` (centered on the footer bar and clamped between `left` and `right`, or proportionally scaled on narrow screens without overlap). Omitting a segment or passing `""` hides it; `color_argb = 0` selects the default parchment footer color; passing `""` for all texts clears the override. Persists across window closes until cleared or game unload (`mbGame::unload`).

9. **`4008` — `set_inventory_left_title` `(string_id_or_sreg)`**
   Active whenever `use_list_inventory = 1`. Overrides the left-pane header title immediately, including live mid-frame updates. Passing `""` clears the override. Automatically resets on inventory window close, `rglWindowManager::clear`, and `mbGame::unload`.

10. **`4009` — `wse_inv_get_config` `(dst, key_str, [default_val])` [LHS]**
    Unconditional (always active regardless of feature switches). Accepts either a `string_id` or `sreg` key name. Key lookup trims surrounding ASCII whitespace (`' '`, `'\t'`, `'\r'`, `'\n'`), is ASCII case-insensitive, and normalizes ASCII spaces (`' '`) to underscores (`'_'`) so `strings.txt` / `quick_strings.txt` keys (whose `_` the engine converts to spaces on load) match seamlessly. Lookup order:
    1. Built-in normalized switches: `enable_log`, `use_list_inventory`, `use_dynamic_inventory`, `stack_consumables_by_unit`, `can_stash_horses` (`0`/`1`), and `disable_inventory_speed_penalty` (`0`/`1`/`2`).
    2. Custom integer keys loaded from `<Module>/wse2_inv.ini`.
    3. `default_val` (defaults to `0` when omitted).

    > Do not translate or localize config-key string IDs in `languages/*/game_strings.csv`; localized text replaces the key name at runtime and causes lookup to fall back to `default_val`.

11. **`4010` — `wse_inv_is_item_locked` `(dst, item_id, imod)` [LHS]**
    Active whenever `use_list_inventory = 1`. Queries the active `.sav.locks` set for an exact `(item_id, imod)` match without lazily allocating UI state. Writes `1` if locked, or `0` otherwise (including when `item_id < 0`, `imod < 0`, `imod >= 43`, `use_list_inventory == 0`, or no save lock set is active).

12. **`4011` — `wse_inv_set_left_ordered_slots` `([enabled], [target_troop_id])`**
    Active whenever `use_list_inventory = 1` (works in both vanilla96 and dynamic storage modes). Controls a one-shot ordered-slot view and storage policy for the left pane only; the right (player) pane keeps standard list behavior.
    - Operand `enabled`: non-zero enables, `0` disables; omitting the operand enables.
    - Optional operand `target_troop_id`: when `enabled != 0` and `target_troop_id >= 0`, exempts that troop from pre-open dynamic merging/compaction (`1530`, `1535`, `4003` with `dst_slot == -1`, `mbTroopInventory::compactSort`) until the window closes or unloads—allowing scripts to populate duplicate items in exact queue order before opening the screen.
    - **Storage & capacity**: Skips `compactAndMerge` on the left-pane troop at window open and blocks `mbTroopInventory::compactSort` for the active ordered left troop while open. Non-dynamic mode enforces vanilla capacity (`<= 96`, slots `10..cap-1`); dynamic mode expands as needed.
    - **View**: Each non-empty slot renders as its own unmerged row in strict ascending underlying `slotIdx` order with a `#1 `, `#2 `, `#3 ` prefix (`orderedRank`). Automatic sorting and `SessionIncomingTracker` splitting are bypassed, left-pane sort header controls are disabled, and category/search filters preserve each row's true `orderedRank`.
    - **Reordering & transfers**: Dragging within the left pane reorders the underlying slots directly (with edge auto-scroll, mouse-wheel scroll during drag, and full `Cancel` / `Reset` / `Esc` snapshot rollback). Selected left-pane rows can also be reordered via keyboard (`Up` / `Down` single step, `Shift + Up` / `Shift + Down` move to top/bottom) with automatic focus follow and viewport scrolling. In dynamic mode, moving from right to left never merges and unpacks non-consumable stacks of `count <= 96` into individual `quantity = 1` queue slots (consumables or `count > 96` append/insert as an unmerged slot). In non-dynamic mode, dense slot writeback clears trailing empty slots and safely rejects transfers when full. Removing from the left pane removes only the specific source slot.
    - **Discoverability cues**: When active, the `?` help button switches to its gold contextual indicator with a corner badge and appends a `Queue Sorting` section to the help popover; whenever the left footer is not displaying finite slot capacity, the left footer also shows an inline sorting hint whose hover tooltip lists the full drag and keyboard controls.
    - **Reset**: Automatically resets to disabled (clearing `target_troop_id`) on inventory window close (`CloseInventoryWindowCleanly`), `rglWindowManager::clear`, and `mbGame::unload`. May be combined with `4008` (`set_inventory_left_title`).

13. **`4012` — `wse_inv_set_status_bar_tooltip` `(section1_str_or_sreg, [section2_str_or_sreg], [section3_str_or_sreg], [section4_str_or_sreg])`**
    Requires `use_dynamic_inventory = 1`. Sets a unified multi-line hover tooltip displayed immediately (`0ms`) when hovering anywhere over the right-pane footer bar. Accepts up to `4` sections; lines inside each section split on `\n` or `^` (with automatic CJK/ASCII boundary spacing). All non-empty sections render stacked with visual spacer lines between them, and multi-line sections highlight their first line in gold. Passing `""` for all sections clears the tooltip; resets automatically on game unload (`mbGame::unload`).

14. **`4013` — `wse_inv_lua_call` `(handler_name_str_or_sreg, [arg1], ..., [arg15])` [can_fail]**
    Unconditional (always active regardless of feature switches). Resolves operand 0, normalizes it (trim ASCII whitespace, lowercase ASCII, `' ' -> '_'`), and invokes `wse2_inv.handlers[normalized_name](arg1, ..., argN)` (up to `15` extra integer operands).
    - If Lua is not ready or the handler is not registered, returns `false` silently (zero warnings/errors) for clean `try_begin / else_try` fallback.
    - If `lua_pcall` raises an error, logs a warning and returns `false`.
    - Return-value mapping (first 3 return values):
      - `ret1` boolean: `ok = ret1`; optional `ret2` number writes `reg0`; optional `ret3` string writes `s0`.
      - `ret1` number: `ok = true`, writes `reg0 = ret1`; optional `ret2` string writes `s0`.
      - `ret1` string: `ok = true`, writes `s0 = ret1`.
      - `ret1` nil: `ok = true`.

### 4.3 `header_operations.py` Snippet

```python
# wse2_inv dynamic inventory & list UI opcodes (only 4013 belongs in can_fail_operations)
troop_inventory_slot_get_quantity = 4000 # (troop_inventory_slot_get_quantity, <destination>, <troop_id>, <slot_no>),
troop_inventory_slot_set_quantity = 4001 # (troop_inventory_slot_set_quantity, <troop_id>, <slot_no>, <quantity>),
troop_inventory_slot_add_quantity = 4002 # (troop_inventory_slot_add_quantity, <troop_id>, <slot_no>, <delta_quantity>), # writes new qty to reg0
troop_move_slot_item              = 4003 # (troop_move_slot_item, <src_troop_id>, <src_slot_no>, <dst_troop_id>, <dst_slot_no>, <move_qty>), # writes landed dst_slot or -1 to reg0
troop_copy_inventory              = 4004 # (troop_copy_inventory, <dst_troop_id>, <src_troop_id>, <mode>), # 0=replace+compact, 1=append, 2=replace+equip
troop_find_item_slot              = 4005 # (troop_find_item_slot, <destination>, <troop_id>, <item_id>, <imod>, [start_slot]), # searches slots >= 10
change_screen_inventory_chest     = 4006 # (change_screen_inventory_chest, <chest_troop_id>),
set_inventory_status_bar_text     = 4007 # (set_inventory_status_bar_text, <left_str_or_sreg>, [left_color_argb], [right_str_or_sreg], [right_color_argb], [center_str_or_sreg], [center_color_argb]),
set_inventory_left_title          = 4008 # (set_inventory_left_title, <string_id_or_sreg>),
wse_inv_get_config                = 4009 # (wse_inv_get_config, <destination>, <key_string_or_sreg>, [default_value]),
wse_inv_is_item_locked            = 4010 # (wse_inv_is_item_locked, <destination>, <item_id>, <imod>),
wse_inv_set_left_ordered_slots    = 4011 # (wse_inv_set_left_ordered_slots, [enabled], [target_troop_id]), # 1=enable (default), optional pre-open no-merge troop
wse_inv_set_status_bar_tooltip    = 4012 # (wse_inv_set_status_bar_tooltip, <section1_str_or_sreg>, [section2_str_or_sreg], [section3_str_or_sreg], [section4_str_or_sreg]),
wse_inv_lua_call                  = 4013 # (wse_inv_lua_call, <handler_name_str_or_sreg>, [arg1], ..., [arg15]), # can_fail; invokes wse2_inv.handlers[name]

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

## 5. Optional Engine -> Mod Callbacks (Lua-First, MS Fallback)

For all four engine callbacks below, the engine first checks `_G.wse2_inv.callbacks.<name>`. Every Lua invocation is protected with `LuaStackGuard` and `lua_pcall`; errors log a warning and fall back 100% to the corresponding Module System script.

- `canSwitchInventoryTroop(troopNo, mode)`: returns `true` -> `Allowed`, `false` -> `Hidden`, integer `0` -> `Hidden`, `-1` -> `Restricted`, other non-zero integer -> `Allowed`, `nil`/error/unregistered -> MS fallback.
- `statusBarRefresh(centerTroopNo, mode, isBattleMode)`: takes over unless unregistered, errored, or explicitly returning `false`.
- `windowClosed(centerTroopNo, origMode, committed, leftTroopNo)`: takes over unless unregistered, errored, or explicitly returning `false` (guarded by `!IsGameUnloading()` and non-reentrant single-shot close semantics).
- `itemExtraTooltip(isLeft, troopNo, slotNo, itemId, imod, orderedRank)`: takes over unless unregistered, errored, or explicitly returning `false`. Returning a non-empty string (and optional `colorArgb > 1`) displays the extra lines; returning `""` or `nil` takes over with no extra lines.

### 5.1 Module System Execution & State Preservation

Callbacks execute synchronously through `CallModScriptPreservingState`, which supports `0..32` parameters (zero-padded in `int64_t[32]` via `mbStatementBlock::execute`) while saving and restoring:

- `reg0..reg127` (`128` 64-bit integer registers)
- `s0..s127` (`128` string registers)
- `m_triggerParams[0..15]`
- `g_triggerResult`, `g_scriptError`, and `g_skipStatement`

Position registers (`pos0..posN`), object slots, and script globals are **not** snapshotted. Script indices are resolved once per loaded game and invalidated on `mbGame::unload`.

### 5.2 `cf_wse_can_switch_inventory_troop`

- **Active when**: `use_list_inventory = 1`.
- **Call site**: Fired during `OnListWindowBeforeOpen` (`RebuildCompanionList`) once for each non-player hero stack in the main party (excluding the target troop when opened via `iwm_equip_other`, which is force-allowed).
- **Arguments**: `param1 = troop_no`, `param2 = original_window_mode` (`0` = view, `1` = loot, `2` = trade, `3` = chest, `4` = equip_other).
- **Resolution** (reads `reg0`, not `set_trigger_result`):
  - Script not defined -> `Allowed`.
  - Script fails (`cf_` failure) **or** `reg0 == 0` -> `Hidden` (omitted from companion dropdown).
  - Script succeeds with `reg0 == -1` -> `Restricted` (shown greyed/disabled in dropdown; cannot switch).
  - Script succeeds with any other `reg0` value (for example `1`) -> `Allowed`.

### 5.3 `wse_inventory_status_bar_refresh`

- **Active when**: `use_dynamic_inventory = 1`.
- **Call site**: Fired at the start of every `RefreshAllListUi` pass (window open, item transfers, equip/unequip, companion switch, and `Reset` / rollback).
- **Arguments**:
  - `param1 = active_center_troop_no`
  - `param2 = original_window_mode` (`0` = view, `1` = loot, `2` = trade, `3` = chest, `4` = equip_other)
  - `param3 = is_battle_mode` (`1` when opened in battle/synchronized mission inventory mode, `0` otherwise)
- **Return value**: Ignored. Intended to update the footer via opcode `4007` (`set_inventory_status_bar_text`).

### 5.4 `wse_inventory_window_closed`

- **Active when**: `use_list_inventory = 1`.
- **Return value**: Ignored.
- **Arguments**:
  - `param1 = center_troop_no`
  - `param2 = original_window_mode` (`0` = view, `1` = loot, `2` = trade, `3` = chest, `4` = equip_other)
  - `param3 = committed` (`1` = `Done` / confirmed insufficient-gold or discard commit; `0` = `Cancel` / `Esc` / non-unload forced window clear)
  - `param4 = left_troop_no` (merchant, chest, or loot troop ID; `tempTroopNo` for view and `equip_other` modes)
- **Exit paths**:
  - `Done` button settlement (`committed = 1`).
  - Merchant insufficient-gold confirmation accepted (`committed = 1`).
  - Discard confirmation accepted (`committed = 1`).
  - `Cancel` button or `Esc` on the main view after rollback (`committed = 0`).
  - Non-unload forced `rglWindowManager::clear` while the window was open (`committed = 0`).
- **Timing & safety**:
  - UI state (`windowOpen = false`, widgets/session buffers, and left-title override `4008`) is cleared **before** the callback runs so any re-entrant call observes a closed window.
  - On normal exits, the callback runs **after** gold settlement or rollback and **before** returning to the caller screen/conversation (`mbMeetingRedirector::return` / `mbGameScreen::changeWindow`), so returning menus and dialogs immediately see updated gold and items.
  - Fired at most once per window open. Never fires during game unload (`mbGame::unload`).

Example Module System script skeleton:

```python
("wse_inventory_window_closed",
 [
     (store_script_param, ":center_troop", 1),
     (store_script_param, ":orig_mode", 2),
     (store_script_param, ":committed", 3),
     (store_script_param, ":left_troop", 4),
     (wse_inv_get_config, ":dyn_enabled", "@use_dynamic_inventory", 0),
     (try_begin),
         (eq, ":dyn_enabled", 1),
         (eq, ":orig_mode", 2), # trade
         (eq, ":committed", 1),
         # Finalize trade state for :left_troop before returning to menu/dialog
     (try_end),
 ]),
```

### 5.5 `wse_inventory_item_extra_tooltip`

- **Active when**: `use_list_inventory = 1`.
- **Call site**: Invoked lazily (and cached across frames until pane contents or hovered row identity change) when hovering an item row in either the left or right inventory list.
- **Arguments**:
  - `param1 = is_left_pane` (`1` = left pane, `0` = right pane)
  - `param2 = troop_id` (pane owner troop)
  - `param3 = slot_no` (script inventory slot index `>= 10`, matching `1541` and `4000..4005`)
  - `param4 = item_id`
  - `param5 = imod` (`0..42`)
  - `param6 = ordered_rank` (`1..N` in `4011` left ordered-slot mode, `0` otherwise)
- **Return convention** (captured before register restoration):
  - Set `reg0 = 0` to append nothing.
  - Set `reg0 = 1` (default gold) or an ARGB color (`> 1`) and store text in `s0` (supports `\n` / `^` multi-line splitting and automatic CJK/ASCII spacing) to append context-specific lines to that row's hover tooltip without affecting identical items in the opposite pane.

---

## 6. Lua Bridge API (`_G.wse2_inv`)

Bound right before `WSELuaManager::doMainScript` runs by dynamically resolving Lua 5.1 / LuaJIT C API symbols from `lua5164.dll` (zero static import dependency).

### 6.1 Subtables

- `wse2_inv.callbacks`: Optional engine-to-mod callbacks (`canSwitchInventoryTroop`, `statusBarRefresh`, `windowClosed`, `itemExtraTooltip`).
- `wse2_inv.handlers`: Optional handlers invoked by opcode `4013` (`wse_inv_lua_call`). Keys are normalized (`trim`, ASCII lowercase, `' ' -> '_'`).

### 6.2 Functions

- **Unconditional**:
  - `getVersion() -> string`
  - `getLanguage() -> string`
  - `getModuleName() -> string`
  - `getModulePath() -> string`
  - `getNumItems() -> integer`
  - `getConfig(key [, defaultVal=0]) -> integer`
  - `loc(key [, fallback]) -> string` (lookup order: plugin `CsvTable` -> native `mbLanguageManager::tryGetText` -> `fallback` -> `key`)
  - `loadCsv(relPath) -> ok, count` (module-relative UTF-8 pipe-delimited CSV loaded via Win32 `CreateFileW` with automatic `\\?\` long-path handling; existing `0`-byte empty CSV files succeed and return `true, 0`)
  - `loadLocaleCsv(dirRelPath, filename) -> ok, totalCount` (loads `<dirRelPath>/en/<filename>` then overlays `<dirRelPath>/<lang>/<filename>` when `lang != "en"`; existing `0`-byte empty CSV files count as loaded with `0` added entries)
  - `clearCsv() -> nil`
  - `isWindowOpen() -> boolean`
- **List-only gated (`use_list_inventory = 1`)**:
  - `setLeftTitle(text)` (`4008`)
  - `isItemLocked(itemId, imod) -> boolean` (`4010`)
  - `setLeftOrderedSlots([enabled=true [, targetTroopNo=-1]])` (`4011`)
- **Dynamic gated (`use_dynamic_inventory = 1`)**:
  - `slotGetQuantity(troopNo, slotNo) -> integer` (`4000`)
  - `slotSetQuantity(troopNo, slotNo, qty)` (`4001`)
  - `slotAddQuantity(troopNo, slotNo, delta) -> integer` (`4002`)
  - `moveSlotItem(srcTroop, srcSlot, dstTroop, dstSlot, moveQty) -> integer` (`4003`, honors `IsPreOpenOrderedNoMergeTroop(dstTroop)`)
  - `copyInventory(dstTroop, srcTroop, mode)` (`4004`)
  - `findItemSlot(troopNo, itemId, imod [, startSlot=10]) -> integer` (`4005`)
  - `openChest(chestTroopNo)` (`4006`)
  - `setStatusBarText(left [, leftCol=0 [, right="" [, rightCol=0 [, center="" [, centerCol=0]]]]])` (`4007`)
  - `setStatusBarTooltip([s1 [, s2 [, s3 [, s4]]]])` (`4012`)

---

## 7. Savegame Binary Format (`.sav` V1) & `.sav.locks` Sidecar

### 7.1 Per-Troop `.sav` V1 Format (`use_dynamic_inventory = 1`)

All integers are little-endian. Inside `mbGame::saveTroops`, `serializeV1` runs `compactAndMerge` and writes:

1. `int32_t magic = -0x57495631` (`-1464423985` decimal, `0xA8B6A9CF` LE uint32, `-("WIV1")`). Strictly `< -1` so it never collides with legacy `m_itemKindNo >= -1`.
2. `uint32_t count = entries.size()` (bounded to `<= 1,048,576`).
3. `count` consecutive 12-byte records: `{ int32_t item_id, uint32_t wire_flags, int32_t quantity }`.

Bit 23 of `wire_flags` (`kSaveV1FlagUnitStacked = 0x00800000U`) records consumable storage representation:

- For `itp_consumable` entries saved with `stack_consumables_by_unit = 1`, `wire_flags = (item_flags & 0xFF000000U) | 0x00800000U`.
- For `itp_consumable` entries saved with `stack_consumables_by_unit = 0`, bit 23 is cleared.
- For non-consumable entries, `wire_flags` is written verbatim.

### 7.2 Auto-Detecting Loader (`deserializeAuto` in `mbGame::loadTroops`)

The loader peeks the first `int32_t first` of each troop inventory block:

1. **`first == -0x57495631` (V1 block)**: Reads `uint32_t count` (aborts on `count > 1,048,576`), reads `count` 12-byte records, strips bit 23 on consumables, clears native `m_items[0..95]`, and converts losslessly across all four `(savedUnitStacked -> currentConfig)` pairs:
   - `0 -> 0`: Kept verbatim.
   - `1 -> 1`: Kept verbatim.
   - `0 -> 1`: Converts each bag into `max(0, effMax - (flags & 0xFF)) * qty` units with `low24 = 0`.
   - `1 -> 0`: Emits `qty / effMax` full bags plus one partial bag of `qty % effMax` (when non-zero) with `consumed = min(effMax - rem, 255)`.
2. **`first >= -1` (legacy vanilla 96-slot block)**: Reads the remaining `764` bytes (`96 * 8 = 768` bytes total), migrates all valid items losslessly into `TroopDynInv` (converting partial consumable bags into remaining units when `stack_consumables_by_unit = 1`), and clears native `m_items[0..95]`.
3. **`first < -1 && first != -0x57495631` (unknown/corrupt magic)**: Aborts cleanly via native `rglLoadError` with:
   `"Load error: Unknown dynamic inventory save format magic. Update wse2_inv or check save integrity."`

**One-way compatibility boundary**: Savegames written with `use_dynamic_inventory = 1` contain V1 blocks and cannot be loaded by vanilla Warband or with `use_dynamic_inventory = 0`.

### 7.3 `.sav.locks` External Sidecar (`use_list_inventory = 1`)

- **Path**: `<save_path>.locks`, derived directly from `mbGetSavegamePath(slotNo)` (for example `sg00.sav.locks`).
- **Format**: UTF-8 / ASCII plain text (`< 1 MiB`):
  - Header comment: `# wse2_inv locked items (item_id:imod)`
  - Entries sorted ascending by `(item_id << 8) | imod`, one `<item_id>:<imod>` per line (`0 <= item_id <= INT32_MAX`, `0 <= imod < 43`).
  - Blank lines, `#` / `;` full or inline comments, and malformed entries are ignored on load.
  - Lock identity matches `(item_id, imod)` independent of `low24` hit points or ammo.
- **Lifecycle**:
  - Loaded on `WSELuaManager::onLoadSave`.
  - Written atomically on `WSELuaManager::onSave` via `<path>.tmp`, `FlushFileBuffers`, and `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`. When no items are locked, the sidecar is deleted via `DeleteFileW`.
  - Deleted automatically when the corresponding save slot is deleted in-game (`mbLoadSaveWindow::frameMove` detects when `.sav` disappears).
  - Cleared in memory on `mbGame::unload`.
