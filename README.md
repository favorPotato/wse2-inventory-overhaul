# WSE2 Inventory Overhaul

`XINPUT1_3.dll` proxy plugin for **Mount & Blade: Warband — Warband Script Enhancer 2 (WSE2)**.

Adds a Bannerlord-style 3-column list inventory UI, single-card equipment comparison tooltips, per-save item locking, full session rollback, and optional dynamic stacked inventory storage with VM opcodes `4000..4013`.

## Compatibility

- **Supported**: `mb_warband_wse2_x64.exe` (WSE2 x64 **`v1.1.5.9`**).
- **Unsupported**: 32-bit WSE2, vanilla Warband executables, and other WSE2 versions.
- **Safe fallback**: On startup, the plugin verifies the host executable identity; on any mismatch, it skips all engine hooks and acts strictly as a transparent `XINPUT1_3.dll` pass-through.
- **Defaults & coexistence**: All feature switches and `enable_log` default to `0` (creating no log file unless enabled). System `XINPUT1_3.dll` exports—including controller and Steam Input extensions—are forwarded in full, and the plugin coexists with `dinput8.dll` and `d3d9.dll` plugins.

## Key Features

- **3-column list inventory UI**: Full-screen Bannerlord-style layout with embedded icon and parchment/walnut textures that adapts to live resolution and aspect-ratio changes.
- **Filtering, search & sorting**: 5 category tabs (`All`, `Weapons`, `Armor`, `Mounts`, `Misc`) with item counts, real-time multilingual search (`Ctrl+V` paste and clear button), and 5-column ascending/descending sorting (`Type`, `Item`, `Qty`, `Price`, `Weight`).
- **Grouping, quality borders & item locking**: 7-tier modifier border colors, visual stacking of identical items, a bottom docking area for items transferred during the current session, and per-save item locking that pins locked items to the top and excludes them from bulk transfers.
- **Equipment comparison & character panel**: Single-card comparison tooltip against equipped armor, mount, or matching weapon subclass (click an equipped weapon slot to pin a comparison target), 9-slot paperdoll, 4-direction rotatable 3D character preview, and a 10-stat summary panel.
- **Companion switching & transactional rollback**: Switch party companions outside battle (`Q` / `E`, header arrows, or dropdown; battle access disables companion switching and locks the mount slot). `Cancel` and `Reset` restore inventory, equipment, and merchant prices completely; `Done` locks out unaffordable trades and prompts confirmation before discarding items or selling when a merchant lacks gold.
- **Optional engine extensions**: Dynamic stacked inventory storage, per-unit consumable stacking, horse stashing in chests, tri-state party inventory speed-penalty control, and VM opcodes `4000..4013` (`4009` and `4013` always active).
- **11 languages**: Built-in localization for all 11 official WSE2 languages (`cns`, `cnt`, `cz`, `de`, `en`, `es`, `fr`, `hu`, `pl`, `ru`, `tr`).

## Save Files

- **`use_dynamic_inventory = 0` (default; list UI and independent switches only)**: Does not modify `.sav` files. Savegames remain fully interchangeable with vanilla Warband before installation and after uninstallation. Item locks are stored separately in plain-text `<save>.sav.locks` files next to each save, synced on save, load, and in-game deletion, and removed automatically when empty.
- **`use_dynamic_inventory = 1` (dynamic inventory, with or without `stack_consumables_by_unit = 1`)**: **Breaks vanilla `.sav` compatibility.** Existing vanilla saves migrate automatically on load, and toggling `stack_consumables_by_unit` between `0` and `1` converts consumable stacks losslessly in both directions. Once saved, however, those `.sav` files require `use_dynamic_inventory = 1` to load and cannot be opened in vanilla Warband or with `use_dynamic_inventory = 0`. Back up your saves before enabling this mode.

## Manual Installation, Updating & Uninstallation

### Install

1. If `<game_dir>/XINPUT1_3.dll` already exists from another third-party proxy, back it up. Only one `XINPUT1_3.dll` can reside in `<game_dir>/`.
2. Copy `XINPUT1_3.dll`, `languages/<lang>/inv_overhaul.csv` (all 11 language folders), and optionally `wse2_inv.ini` into `<game_dir>/` (the directory containing `mb_warband_wse2_x64.exe`).
3. To enable the list inventory UI globally on unmodified modules, set `use_list_inventory = 1` in `<game_dir>/wse2_inv.ini`. Modules integrating dynamic inventory opt in via their own `<Module>/wse2_inv.ini`. All switches default to `0`.

### Update

Overwrite `<game_dir>/XINPUT1_3.dll` and `<game_dir>/languages/<lang>/inv_overhaul.csv`, preserving your existing `<game_dir>/wse2_inv.ini`, any `<Module>/wse2_inv.ini`, and save-folder `.sav.locks` files.

### Uninstall

Remove `<game_dir>/XINPUT1_3.dll` (restore any backed-up DLL), `<game_dir>/wse2_inv.ini` (if present), `<game_dir>/languages/<lang>/inv_overhaul.csv`, and `<game_dir>/wse2_inv.log` (if `enable_log = 1` was enabled). Sibling `.sav.locks` files in save folders are harmless and may be kept or deleted. See [Save Files](#save-files) regarding saves written under `use_dynamic_inventory = 1`.

## Configuration

### Precedence (lowest to highest)

1. `<game_dir>/wse2_inv.ini` — optional save-safe global defaults (`enable_log`, `use_list_inventory`, `can_stash_horses` only; module-integration switches and custom keys are ignored here)
2. `<Module>/wse2_inv.ini` — module-owned configuration (all `6` built-in switches and custom integer keys; overrides `<game_dir>/wse2_inv.ini`)

### Coupling Rules

- `use_dynamic_inventory = 1` forces `use_list_inventory = 1`.
- `use_dynamic_inventory = 0` forces `stack_consumables_by_unit = 0`.

### Switches

For exact mod contracts, VM opcodes, and callbacks, see [docs/modding-api.md](docs/modding-api.md).

| Key | Scope | Default | Effect |
| --- | --- | --- | --- |
| `enable_log` | Root or Module | `0` | Writes `<game_dir>/wse2_inv.log` when `1`; creates no log file when `0`. |
| `use_list_inventory` | Root or Module | `0` | Enables the 3-column list inventory UI, opcodes `4008` / `4010` / `4011`, and `wse_inventory_window_closed`. |
| `can_stash_horses` | Root or Module | `0` | Allows stashing and retrieving horses in chest containers. |
| `use_dynamic_inventory` | Module only | `0` | Enables dynamic stacked inventory storage, variable-length `.sav` format, and VM opcodes `4000..4007` and `4012`. |
| `stack_consumables_by_unit` | Module only | `0` | Stacks consumable items by individual unit (requires `use_dynamic_inventory = 1`). |
| `disable_inventory_speed_penalty` | Module only | `0` | Inventory speed penalty mode: `0` = all parties, `1` = bypass all, `2` = bypass player main party only. |

### Example Configuration

`<game_dir>/wse2_inv.ini` (optional global defaults for unmodified modules):

```ini
enable_log = 0
use_list_inventory = 1
can_stash_horses = 0
```

`<Module>/wse2_inv.ini` (shipped by a module opting into dynamic inventory):

```ini
use_list_inventory = 1
use_dynamic_inventory = 1
stack_consumables_by_unit = 1
can_stash_horses = 1
disable_inventory_speed_penalty = 2
```

## Controls & Shortcuts

- **Click stack row (`qty > 1`)**: Toggle the inline batch drawer (`-`, slider, `+`, numeric input, confirm). Hovering the drawer adjusts quantity via Mouse Wheel (`±1`) or `Shift + Wheel` (`±10`); press `Enter` to confirm when no search box is focused.
- **Row `<` / `>` button**: Transfer `1` item (or modified amount when holding `Alt` / `Shift` / `Ctrl`).
- **`Alt` / `Shift` / `Ctrl` + Left-Click** (on row, `<` / `>` arrow, or cross-pane drop): Transfer `1` / `10` / entire stack. Dragging a stack across panes without modifiers opens the batch drawer; dragging a single item transfers `1` immediately.
- **Right-Click or Drag-and-Drop**: Right-click an inventory row to equip, or right-click an equipment slot to unequip to the right pane. Drag items onto the center paperdoll to equip, drag equipped items to either pane to unequip, or drag directly between equipped weapon slots to swap order.
- **Cancel active drag**: Press Right-Click or `Esc` mid-drag.
- **Weapon comparison target**: Left-click an equipped weapon slot to pin or unpin it as the tooltip comparison target.
- **Lock item**: Click the right-pane row lock circle to toggle locking. Bulk `>>` / `<<` transfers skip locked items.
- **Companion switch**: Press `Q` / `E` (outside battle when no text box is focused), click the `<` / `>` header arrows, or open the center character dropdown.
- **`Esc` unwind order**: Unfocus active text/numeric input -> cancel active drag -> close batch drawer -> close companion dropdown -> trigger `Cancel` (roll back all uncommitted changes and exit).
- **`?` button (top-right)**: Hover for in-game shortcuts and battle rules.

## Mod Integration

Module integration follows a three-layer architecture that keeps engine code free of module-specific logic:

1. **Engine Layer (`src/`)** — Mod-agnostic `XINPUT1_3.dll` plugin providing dynamic storage, the list inventory UI, `.sav.locks` persistence, VM opcodes `4000..4013`, the `_G.wse2_inv` Lua bridge, and optional engine-to-mod callbacks. See [docs/modding-api.md](docs/modding-api.md).
2. **Shared Integration Layer ([`lua/wse2_inv/`](lua/wse2_inv/) & `integrations/`)** — Reusable Lua runtime modules and independent core locale CSVs under [`lua/wse2_inv/`](lua/wse2_inv/), paired with the open-source Module System checklist and closed-source `.txt` patching toolkit described in [integrations/README.md](integrations/README.md).
3. **Module Adapter Layer** — Per-module configuration, IDs, callbacks, and private locale CSVs kept separate from the engine and shared Lua core (for either open-source Module System sources or compiled `.txt` modules).

## Building & Verification

Requires `Python >= 3.10` and [`uv`](https://docs.astral.sh/uv/) (inline script dependencies install automatically; a system `zig` on `PATH` is used when available).

```bash
# Build build/XINPUT1_3.dll (regenerates atlas headers as needed)
uv run scripts/build.py

# Run host C++20 unit tests and 11-language CSV parity checks
uv run tests/run.py

# Also verify PE identity and binary prologues against a matching local WSE2 executable
uv run tests/run.py --exe <path/to/mb_warband_wse2_x64.exe>
```

## Documentation

- [`CHANGELOG.md`](CHANGELOG.md) — Release history.
- [`docs/modding-api.md`](docs/modding-api.md) — Feature switches, custom integer keys, dynamic slot invariants, VM opcodes `4000..4013`, callbacks, and `.sav` V1 / `.sav.locks` specifications.
- [`docs/architecture.md`](docs/architecture.md) — Internal module boundaries, dual-track storage adapter, hook surface, DX9 atlas pipeline, porting workflow, and upstream WSE2 integration map.
- [`docs/abi/`](docs/abi/) — Empirically verified WSE2 binary ABI references by version.

## License

This project is licensed under the [MIT License](LICENSE).
