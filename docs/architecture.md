# Architecture & Upstream Integration Guide

This document describes the module boundaries, binary hook surface, rendering pipeline, porting workflow, and upstream integration map of `wse2_inv` targeting Mount & Blade: Warband Script Enhancer 2 (WSE2).

For user-facing switches, VM opcodes, and savegame formats see [modding-api.md](./modding-api.md). For verified PE64 offsets, struct layouts, and vtable indices see [docs/abi/](./abi/).

---

## 1. Directory Boundaries & Host-Testable Layering

The codebase contains `34` `.cpp` translation units: `15` under `src/core/` and `19` under `src/ui/`. Modules split cleanly along the OS/engine dependency boundary:

- **Host-portable pure C++20 modules** (zero `<windows.h>`, Direct3D 9, or live WSE2 process dependencies):
  - `src/core/`: `game_types.hpp`, `rva.hpp`, `x64_decode.hpp`, `inv_core_logic.hpp`, `inv_core_logic.cpp`, `inv_vm_logic.cpp`, `config.{hpp,cpp}` (parser/resolver core), `csv_table.{hpp,cpp}`
  - `src/ui/`: `text_format.{hpp,cpp}`, `trade_ledger.{hpp,cpp}`, `compare_logic.{hpp,cpp}`, `session_model.{hpp,cpp}`
- **Win32 / RGL / Direct3D 9 runtime modules**:
  - `src/core/`: `xinput_proxy.cpp`, `hook.{hpp,cpp}`, `common.{hpp,cpp}`, `storage_{adapter.hpp,vanilla.cpp,dynamic.cpp}`, `dyn_hooks.{hpp,cpp}`, `dyn_hooks_internal.hpp`, `dyn_mid_stubs.cpp`, `dyn_{troop,game}_hooks.cpp`, `lua_bridge.{hpp,cpp}`, `vm_opcodes.{hpp,cpp}`
  - `src/ui/`: `rgl_utils.{hpp,cpp}`, `atlas_dx9.{hpp,cpp}`, `tooltip_internal.hpp`, `tooltip_{cmp.hpp,cmp.cpp,style.cpp}`, `list_{theme.hpp,internal.hpp,build.cpp,build_center.cpp,widgets.cpp,text_mesh.cpp,render_pane.cpp,render.cpp,actions.cpp,session.cpp,input.cpp,input_center.cpp,window.{hpp,cpp}}`

Dependencies point inward from runtime glue toward pure logic modules. Because pure modules carry no Win32 or DX9 headers, [tests/run.py](../tests/run.py) compiles `test_inv_core` and `test_ui_session` natively on both Linux and Windows (with optional `--sanitize` enabling ASan + UBSan), validates 11-language CSV parity under `languages/*/inv_overhaul.csv`, and optionally invokes [tests/verify_prologues.py](../tests/verify_prologues.py) against a WSE2 executable.

---

## 2. `IInventoryStorageAdapter` Dual-Track Storage Decoupling

No translation unit under `src/ui/` references `MbTroop::inventory()` (`m_items[96]`) or `g_troopInventories` directly. All reads, writes, moves, and snapshots go through `IInventoryStorageAdapter` ([src/core/storage_adapter.hpp](../src/core/storage_adapter.hpp)):

- **`Vanilla96StorageAdapter`** ([src/core/storage_vanilla.cpp](../src/core/storage_vanilla.cpp)): Active when `use_dynamic_inventory = 0`. Reads and writes fixed `m_items[96]` slots verbatim.
- **`DynamicStorageAdapter`** ([src/core/storage_dynamic.cpp](../src/core/storage_dynamic.cpp)): Active when `use_dynamic_inventory = 1`. Backed by `g_troopInventories` and `g_missionStartingInventory`, exposing capacity `max(vanillaCap, entries.size() + 16)`.

`GetActiveStorageAdapter()` selects the active backend from the normalized configuration. `StorageSnapshot` captures equipment plus backing inventory for the player, the active left-pane target, `originalOtherTroopNo`, and all party companions **after** `g_origInvWindowOpen` finishes (preventing capture of an uninitialized `tempTroopNo`). This snapshot enables atomic rollback on `Cancel` or `Reset`.

---

## 3. Hook Interception Surface

The `prolog::` namespace in [src/core/rva.hpp](../src/core/rva.hpp) verifies every hook/patch site plus the load-error exit jump target (`mbGame_loadTroops_errorCall`). Sites activate by feature gate:

1. **Bootstrap, Config, Lua Bridge & Opcodes `4009`/`4013` (`5` trampolines, always active on a verified WSE2 PE64)**:
   - `WinMain`, `mbCoreGame::initialize` (loads `<game_dir>/wse2_inv.ini` save-safe globals and `<Module>/wse2_inv.ini` module overrides via `g_modulePath`), `mbStatement::executeWSE` (unconditional dispatch for `4009` `wse_inv_get_config` and `4013` `wse_inv_lua_call`, passing all non-plugin opcodes through unchanged), `WSELuaManager::doMainScript` (binds `_G.wse2_inv` before main script execution via dynamic `lua5164.dll` resolution), and `WSELuaManager::~WSELuaManager` (clears bound `lua_State*` and plugin CSV table).
2. **Independent Rule Patches (`0..2` sites)**:
   - `mbInventoryWindow::chestHorseCheck` (inline byte patch, `can_stash_horses = 1`).
   - `mbParty::calculateSpeed_invLoop` (mid-function jump bypass when `disable_inventory_speed_penalty = 1`; party-aware mid-stub `MidCalcSpeedAccum` when `disable_inventory_speed_penalty = 2` for either storage mode, or when `disable_inventory_speed_penalty = 0` and `use_dynamic_inventory = 1`).
3. **List UI, Lock Sidecar, Opcodes `4008`/`4010`/`4011` & Close Callback (`22` additional trampolines when `use_list_inventory = 1`)**:
   - `2` shared top-level hooks: `mbInventoryWindow::open`, `mbGame::unload` (sets `ScopedUnloadingFlag` so `IsGameUnloading()` suppresses `wse_inventory_window_closed` during unload).
   - `20` `InstallListUiHooks()` sites: `2` D3D device hooks, `2` tooltip hooks, `10` `mbInventoryWindow` lifecycle/grid/stat hooks, `mbSlots::set`, `CD3DApplication::MsgProc`, `rglWindowManager::clear`, `WSELuaManager::onSave`, `WSELuaManager::onLoadSave`, and `mbLoadSaveWindow::frameMove`.
4. **Dynamic Storage, `.sav` V1 & VM Opcodes (`34` permanent + `1` conditional = `35` sites when `use_dynamic_inventory = 1`; `0` when `0`)**:
   Shares `mbInventoryWindow::open`, `mbGame::unload`, and `mbStatement::executeWSE` with List UI:
   - Save/Load & Troop Init (`5`): `readTroops`, `unload`, `mbTroop::readStream` trampolines; `saveTroops_invLoop` and `loadTroops_invLoop` mid-stubs.
   - `mbTroopInventory` & `mbTroop` (`12` trampolines): `clear`, `getFirstFreeSlot`, `compactSort`, `getNumInventorySlots`, `getFirstFreeInventorySlot`, `setItem`, `unequipItem`, `unequipItems`, `equipItems`, `equipItemSlot`, `findSuitableItem`, `sortInventoryByValue`.
   - `mbGame` Item Ops (`6` trampolines): `addItemToPlayer`, `addItemsToTroop`, `removeItemsFromTroop`, `ensureTroopInventorySpace`, `addMerchandiseToTroop`, `countItemsOfTroop`.
   - Mission Sync, Window Open, Hourly Heal, Ammo Refill & Speed (`9` permanent + `1` conditional): `storeInventory`, `synchInventory`, `replaceInventoryItem`, `mbMetaMission::prepareEvent`, `mbInventoryWindow::open`, `refillTroops`, `refillItems`, `dischargeItems`, `updateHour_lameLoop` mid-stub, plus conditional `calculateSpeed_invLoop` mid-stub (when `disable_inventory_speed_penalty` is `0` or `2`).
   - Script VM Dispatch (`2` trampolines): `mbStatement::execute` (24 vanilla opcodes) and `mbStatement::executeWSE` (`4000..4013`: `4009`/`4013` unconditional, `4008`/`4010`/`4011` under `use_list_inventory = 1`, `4000..4007` and `4012` under `use_dynamic_inventory = 1`).

### Trampoline vs Mid-Function Stub Mechanics

- **Standard trampolines** ([src/core/hook.cpp](../src/core/hook.cpp) + [src/core/x64_decode.hpp](../src/core/x64_decode.hpp)): Decode prologue instruction boundaries, relocate RIP-relative displacements, allocate near-slab relays within `+-128 MB` for 5-byte `E9` jumps (falling back to indirect `FF 25` when out of range), and chain existing `E9` / `FF 25` hooks.
- **Mid-function stubs** ([src/core/dyn_mid_stubs.cpp](../src/core/dyn_mid_stubs.cpp)): Emit custom machine-code trampolines preserving exact live volatile/non-volatile registers and stack-frame offsets across interior loop replacements (`saveTroops_invLoop`, `loadTroops_invLoop`, `updateHour_lameLoop`, `calculateSpeed_invLoop`). `calculateSpeed_invLoop` passes `mbParty* self` to `MidCalcSpeedAccum` and always resumes past the vanilla inventory loop so volatile register reloads remain safe.

---

## 4. Viewport Widget Pool, `SessionModel` & LIFO Trade Rollback

### 4.1 O(1) Viewport Pool

The list window reuses a fixed pool of native RGL widgets regardless of troop inventory size:

- `kViewportRows = 8` composite `RowWidgetSlot` rows per pane (`16` total).
- `kDropdownMaxVisible = 15` companion switcher dropdown rows.
- `1` inline `BatchDrawerWidgets` per pane.

Each row tracks diff-cache keys (`boundKey64`, `boundLocked`, `boundSelected`, `boundIncoming`, `boundTier`) so unchanged rows skip 3D `getInventoryMetaMesh` rebinding. Item previews populate up to `6` submeshes inside widget slots `{1, 2, 3, 4, 7, 9}`, tearing down intermediate `RglMetaMesh` shells to avoid leaks.

### 4.2 `SessionModel` & Mode Normalization

- Visual rows group by 64-bit `(itemId << 32) | itemFlags` key in [src/ui/session_model.cpp](../src/ui/session_model.cpp). When opcode `4011` (`LeftOrderedSlotsOverride`) is active on the left pane, `BuildVisualRows` and `FilterAndSortRows` bypass merging, `SessionIncomingTracker` splitting, and sorting to preserve strict ascending `slotIdx` order with 1-based `orderedRank`; storage-layer reorder/non-merge insert/single-slot removal run through `IInventoryStorageAdapter` (`ReorderOrderedDynInv`, `InsertOrderedDynInv`, `ReorderOrderedVanillaInv`, `InsertOrderedVanillaInv`) and are fully reversible by `StorageSnapshot`.
- Symmetric `SessionIncomingTracker` separates newly transferred items into arrival-ordered bottom-docked rows while locked items pin to the top of the main list.
- Active companion state lives in `ListWindowState::centerTroopNo`.
- `iwm_equip_other` (`m_mode == 4`) normalizes to `iwm_view` (`0`) preselecting `originalOtherTroopNo` with `tempTroopNo` on the left pane, restoring original mode on close. One-shot opcode `4006` promotes `iwm_loot` (`1`) to `iwm_chest` (`3`).
- Engine-to-mod callbacks dispatch Lua-first via `lua_bridge.{hpp,cpp}` (`_G.wse2_inv.callbacks.*`, guarded by `LuaStackGuard` + `lua_pcall`) and fall back to Module System scripts via N-param `CallModScriptPreservingState` (`0..32` parameters through `mbStatementBlock::execute`) when unregistered, errored, or explicitly returning `false`/`nil`: `statusBarRefresh` / `wse_inventory_status_bar_refresh` receives `(center_troop_no, original_window_mode, is_battle_mode)`, `windowClosed` / `wse_inventory_window_closed` (active when `use_list_inventory = 1`) receives `(center_troop_no, original_window_mode, committed, left_troop_no)` once after state/title cleanup and before returning to the caller screen/conversation (suppressed during game unload), and `itemExtraTooltip` / `wse_inventory_item_extra_tooltip` (cached per hovered row and pane generation when `use_list_inventory = 1`) receives `(is_left_pane, troop_id, slot_no, item_id, imod, ordered_rank)`.

### 4.3 LIFO `TradeSessionLedger` & Depth-Gated `SlotUndoRecorder`

- `TradeSessionLedger` ([src/ui/trade_ledger.cpp](../src/ui/trade_ledger.cpp)) maintains per-key LIFO price stacks so returning borrowed/newly traded items offsets prior charges before pricing fresh transfers.
- Unit-stacked consumables combine `CalcCumulativePackShareDelta` with `TradePriceEventCounter` to prevent rounding drift and fire mod buy/sell scripts once per full pack `M` crossed.
- A cross-modifier trade-goods anti-arbitrage guard prevents modifier-mismatch profit loops.
- `ScopedTradeSlotUndoGate` increments `g_recordTradeSlotUndoDepth` solely while executing `FireTradePriceScript`. Inside `HookMbSlotsSet`, each `(slotsObj, slotNo)` is snapshotted once on its first mutation during trade pricing (zero steady-state overhead outside active pricing) and restored verbatim via `g_origMbSlotsSet` on `Cancel` or `Reset`.

### 4.4 Contextual Help Popover, `?` Indicator & Left-Footer Scene Cues

- **Context-scoped `?` help popover** (`list_build_center.cpp`): The `Shortcuts` section is always present; `Queue Sorting` is built only when `st.leftOrderedSlots` (opcode `4011`) is active, and `Battle Rules` is built only when `st.isBattleMode` is active. Popover height shrinks to fit only the active sections.
- **In-place left-footer scene cue (`list_render_pane.cpp`, `list_input.cpp`)**: Players who inspect `?` once on the world map assume its contents are static and rarely re-hover `?` in specialized screens. Because the left pane's left footer slot (`leftPane.footerCapText`) is unused in dynamic mode (and in non-dynamic mode for non-hero `tempTroopNo` containers such as queues and battle baggage), it surfaces a concise single-line scene cue directly beneath the relevant list—`ui_inv_footer_queue_hint` for ordered queues and `ui_inv_footer_battle_hint` for battle baggage—while finite-capacity containers retain priority for `Capacity: X / Y`. Hovering that footer cue displays the exact corresponding section (`Queue Sorting` or `Battle Rules`) immediately via `ShowMultiLineStyledTooltip`, reusing the same localization keys as the `?` popover.
- **`?` button contextual badge (`list_build.cpp`, `list_render.cpp`)**: Whenever extra scene rules are active (`st.leftOrderedSlots || st.isBattleMode`), the idle `?` button switches from warm parchment to burnished gold with a crimson-seal corner pip (`st.helpBadge`, hidden while the popover is open) to signal that context-specific rules are available.

---

## 5. DX9 Atlas Pipeline, RGL Render Buckets & Recovery

### 5.1 Build-Time Atlas Pipeline

`scripts/build_atlas.py` (using `atlas_common.py`, `build_icons_atlas.py`, and `build_skin_atlas.py`) rasterizes assets with `4x` supersampling:

- `22` vector icons (`assets/icons/00_*.svg` .. `22_*.svg`, skipping index `08`) packed into uncompressed `A8R8G8B8` DDS (`256x128`, `ui_icons_defs.hpp`). Icons use white RGB with an alpha silhouette so runtime widgets tint them to arbitrary ARGB colors.
- `6` procedural medieval skin regions packed into uncompressed `A8R8G8B8` DDS (`512x256`, `ui_skin_defs.hpp`).
- DDS payload headers are included solely in [src/ui/atlas_dx9.cpp](../src/ui/atlas_dx9.cpp).

### 5.2 Render-Order Buckets & Geometry Safeguards

`rglMesh::updateRenderOrder` assigns strict draw layers paired with explicit Z-offsets (`4..75`):

- **Bucket `4`** (`ro=12`, opaque, no depth write): Skin backdrop.
- **Bucket `5`** (`ro=13`, opaque, no depth write): Slot wells (strictly before bucket `8` 3D item meshes).
- **Bucket `8`**: Native 3D item preview meshes.
- **Bucket `9`** (`ro=1`, opaque, depth write): Help popup occlusion plane.
- **Bucket `13`** (`ro=1`, alpha-blended): Frames and buttons.
- **Bucket `14`** (`ro=2`, alpha-blended): Overlays and scrollbars.
- **Bucket `18`** (`ro=6`, alpha-blended): Foreground icons and `ui_font` text.

Geometry and glyph safeguards:

- `ClipTexturedQuadMeshToRect` clips overhanging 3D character preview quads with linear UV adjustment.
- `SetWidgetTextSafe` applies `kTextFlagSideMargin` (`0x10000`), invokes `updateTextMesh()`, and translates by `-pad` to eliminate RGL leading-glyph clipping without triggering `setText` outline material swaps.

### 5.3 Device Reset & Aspect-Ratio Recovery

- `DeleteDeviceObjects` / `RestoreDeviceObjects` release and re-upload textures (`D3DPOOL_DEFAULT` on D3D9Ex, `D3DPOOL_MANAGED` on D3D9) and rebind all `7` dynamic materials across `Alt+Tab` or device loss.
- `HookFrameMove` detects screen resolution or `GetAspectComp()` aspect-ratio changes, snapshots search query, drawer, dropdown, and help state, clears focus, rebuilds the widget tree, and restores session state.

---

## 6. Porting Checklist for New WSE2 `.exe` Releases

Execute these steps in order when targeting a new WSE2 PE64 binary:

1. **Update PE identity and RVAs** in [src/core/rva.hpp](../src/core/rva.hpp): `kExpectedTimeDateStamp`, `kExpectedSizeOfImage`, `kOrigImageBase`, all RVAs, IAT pointers, and all `prolog::` byte sequences.
2. **Verify all prologues**: Run `uv run tests/verify_prologues.py --exe <new_exe>` until every site matches.
3. **Audit mid-function stub contracts** in [src/core/dyn_mid_stubs.cpp](../src/core/dyn_mid_stubs.cpp) (`saveTroops_invLoop`, `loadTroops_invLoop` including its `rglLoadError` error-exit stack restoration, `updateHour_lameLoop`, and `calculateSpeed_invLoop`) and the `chestHorseCheck` inline patch displacement against the target binary's disassembly.
4. **Audit ABI layouts**: Compare class sizes, field offsets, and vtable indices in [src/core/game_types.hpp](../src/core/game_types.hpp) plus inline engine offsets (`config.cpp`, `atlas_dx9.cpp`, `list_text_mesh.cpp`, `list_window.cpp`, `list_actions.cpp`, `tooltip_cmp.cpp`) against the previous version baseline under [docs/abi/](./abi/), and add `docs/abi/wse2-<ver>.md` for the new binary.
5. **Build and run host tests**: Execute `uv run scripts/build.py` and `uv run tests/run.py --sanitize --exe <new_exe>`.
6. **Run the live in-game regression matrix**: Verify `use_dynamic_inventory = 0/1`, `stack_consumables_by_unit = 0/1` bidirectional save migration, LIFO trade with `Cancel` / `Reset` slot undo, `Alt+Tab` D3D device reset, live aspect-ratio change, all `11` locales, `can_stash_horses`, tri-state `disable_inventory_speed_penalty = 0/1/2`, opcodes `4000..4013`, `wse_inventory_status_bar_refresh` `param3 = is_battle_mode`, and `wse_inventory_window_closed`.

---

## 7. Upstream WSE2 Native Integration & Module Stripping Map

### Group A — Retain & Merge Directly into WSE2 Source

- Core logic, storage adapter & config: `src/core/inv_core_logic.{hpp,cpp}`, `src/core/inv_vm_logic.cpp`, `src/core/storage_adapter.hpp`, `src/core/storage_{vanilla,dynamic}.cpp`, `src/core/config.{hpp,cpp}` (strip `#ifdef _WIN32` hook wrappers).
- UI pure logic: `src/ui/{text_format,trade_ledger,compare_logic,session_model}.{hpp,cpp}`.
- Atlas pipeline & assets: `src/ui/atlas_dx9.{hpp,cpp}`, `scripts/{atlas_common,build_atlas,build_icons_atlas,build_skin_atlas}.py`, `assets/icons/*.svg`.
- Native RGL UI: `src/ui/rgl_utils.{hpp,cpp}` (switch `GamePtr` / `EngineNew` to native `rglString` and `new` / `delete`), `src/ui/tooltip_internal.hpp`, `src/ui/tooltip_{cmp.hpp,cmp.cpp,style.cpp}`, `src/ui/list_{theme.hpp,internal.hpp,build.cpp,build_center.cpp,widgets.cpp,text_mesh.cpp,render_pane.cpp,render.cpp,actions.cpp,session.cpp,input.cpp,input_center.cpp,window.{hpp,cpp}}` (fold into `mbInventoryWindow` methods).
- Localization & host tests: `languages/*/inv_overhaul.csv` (`11` locales) and `tests/{test_inv_core,test_ui_session}.cpp`.

### Group B — Strip & Replace with Direct Engine Calls

- Proxy DLL loader: `src/core/{xinput_proxy.cpp,xinput1_3.def}` -> native `mbCoreGame::initialize` startup.
- Runtime patching & RVA tables: `src/core/{hook.hpp,hook.cpp,x64_decode.hpp,rva.hpp}` and `tests/verify_prologues.py` -> delete.
- Mirror ABI structs & logger: `src/core/{game_types.hpp,common.hpp,common.cpp}` -> upstream engine headers and logger.
- Mid-stubs & dynamic detours: `src/core/{dyn_mid_stubs.cpp,dyn_hooks.hpp,dyn_hooks.cpp,dyn_hooks_internal.hpp,dyn_troop_hooks.cpp,dyn_game_hooks.cpp}` -> inline into `mbGame::saveTroops` / `loadTroops`, `mbParty::updateHour` / `calculateSpeed`, `mbTroop*`, `mbMission*`, and `mbInventoryWindow::open`.
- VM dispatch hooks: `src/core/vm_opcodes.{hpp,cpp}` -> fold directly into native `mbStatement::execute` and `mbStatement::executeWSE` `switch` tables.
- Standalone build & external hooks: `scripts/build.py` and external detours in `list_window.cpp` (`mbSlots::set`, `WSELuaManager::onSave` / `onLoadSave`, `mbLoadSaveWindow::frameMove`, `CD3DApplication::*`, `rglWindowManager::clear`) -> native build system and direct engine lifecycle calls.
