# Integrations

This directory hosts the mod-agnostic integration layer for `wse2-inventory-overhaul`, allowing both open-source Module System projects and closed-source compiled `.txt` modules to adopt the plugin cleanly without putting module-specific logic inside the C++ engine or shared Lua core.

---

## Three-Layer Decoupled Architecture

1. **Public Engine Layer (`src/`)**
   - Strictly mod-agnostic WSE2 C++ plugin providing dynamic inventory storage, searchable/sortable list UI, `.sav.locks` sidecar persistence, opcodes `4000..4013`, the Lua bridge (`_G.wse2_inv`), and optional engine-to-mod callbacks.
   - See [../docs/modding-api.md](../docs/modding-api.md).

2. **Public Integration Layer (`lua/wse2_inv/`, `integrations/module_system/`, `integrations/patcher_core/`)**
   - `lua/wse2_inv/`: Shared Lua runtime (`init`, `config_schema`, `text`, `compat`, `queues`, `mobility`, `food`, `economy`, `bazaar`, `consumables`) plus shared core localization under `lua/wse2_inv/lang/{en,cns}/core.csv`.
   - `integrations/module_system/INTEGRATION_CHECKLIST.md`: Public checklist for open-source Module System authors.
   - `integrations/patcher_core/`: Reusable, lossless compiled `.txt` / `.csv` / `module.ini` patching engine with strong fingerprint matching and SHA-256-verified reversible backup/restore.

3. **Module Adapter / Reference Layer (`integrations/examples/<mod>/`)**
   - Concrete module adapters supply only module-specific IDs, fingerprints, `config.lua`, and private CSV translations.
   - For a concrete closed-source `.txt` adapter example, see `integrations/examples/pop_tacheng/` (when present).

---

## Localization Architecture (Independent CSVs)

To avoid polluting vanilla `languages/*/ui.csv` or `game_strings.csv` and to stay safe against Windows `MAX_PATH` limits:

- Shared plugin strings live in `lua/wse2_inv/lang/<lang>/core.csv`.
- Module-specific strings live in `lua/<your_mod>/lang/<lang>/<file>.csv` (configured via `mod_config.locale_csv` in `config.lua`).
- Both are loaded through `wse2_inv.loadLocaleCsv(dirRelPath, filename)`, loading `en` first and overlaying the active game language.

---

## Quick Start by Route

### Route A: Open-Source Module System

Follow [module_system/INTEGRATION_CHECKLIST.md](module_system/INTEGRATION_CHECKLIST.md):

1. Copy `lua/wse2_inv/` into `<YourMod>/lua/wse2_inv/` and `lua/msfiles/header_operations.py` (declaring opcodes `2700..2726` and `4000..4013` required by WSE2 for `game.op.*`) into `<YourMod>/lua/msfiles/header_operations.py`.
2. Add your `config.lua`, private locale CSVs, and `<YourMod>/wse2_inv.ini` declaring the engine switches your module opts into (`use_dynamic_inventory`, `stack_consumables_by_unit`, `can_stash_horses`, `disable_inventory_speed_penalty`, and any custom integer overrides).
3. Prepend `package.path = "./?.lua;./?/init.lua;" .. package.path` (WSE2 runs Lua with `<ModDir>\lua\` as the module base path) and call `require("wse2_inv.init").setup(require("<your_mod>.config"))` in `<YourMod>/lua/main.lua`.
4. Declare opcodes `4000..4013` in your Module System `header_operations.py`.
5. Wrap only the thin entry points listed in the checklist with `(wse_inv_lua_call, "@handler", ...)`.

### Route B: Closed-Source Compiled `.txt` Module

Build a thin adapter script on top of `integrations/patcher_core/`:

1. Construct a `PatchAdapter(name=..., patch_txt=..., lua_files=..., generated_files=..., verify_txt=..., main_lua_block=...)`.
2. Locate every patch target strictly with `find_unique*` and extract shifted local variable indices with `extract_unique_local` (never hardcode fragile indices or fall back silently).
3. Emit `quick_strings.txt` entries via `ctx.ensure_quick_string(...)` and call `emit_lua_call(qstr(idx), ...)` / `emit_lua_call_neg(qstr(idx), ...)` so `strings.txt` and `game_strings.csv` remain untouched.
4. Delegate CLI handling to `run_cli(adapter)` for standardized `inject [--dry-run]`, `restore`, `status`, and `verify` commands.

### Running `patcher_core` Unit Tests

```bash
python3 integrations/patcher_core/test_patcher_core.py
```
