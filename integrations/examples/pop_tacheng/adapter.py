"""Ultra-thin closed-source .txt adapter for Prophesy of Pendor + TaCheng (12.29 verified).

Design goals (3-layer architecture):
- Zero new scripts in `scripts.txt` (all dynamic logic lives in Lua).
- Zero new strings in `strings.txt` (all opcode 4013 handler names use `quick_strings.txt`).
- Zero config lines written to `module.ini` (defaults live in Lua).
- Zero writes to `troop_slot 3800..3899` (only persistent slot `5400` in Lua config).
- Every trigger, simple trigger, menu option, dialog, and local variable is located via
  strict `find_unique_*` / `extract_unique_local` fingerprints (never hardcoded indices).
"""

from __future__ import annotations

import os
from typing import Dict, Sequence, Tuple, Union

from patcher_core import (
    PatchAdapter,
    PatchContext,
    PatchError,
    decode_tag,
    find_unique_menu_option,
)
from patcher_core.runner import collect_dir_files

from _adapter.locators import (
    extract_generated_config,
    extract_generated_data,
    extract_take_food_locals,
    locate_simple_triggers,
    locate_triggers,
    render_lua_config,
)
from _adapter.patch_dialogs import patch_dialogs
from _adapter.patch_menus_skills import patch_menus, patch_skills
from _adapter.patch_presentations import patch_presentations
from _adapter.patch_scripts import ensure_handlers, patch_scripts
from _adapter.patch_triggers import patch_simple_triggers, patch_triggers
from _adapter.symbols import HEADER_OPS_PATH, MAIN_SNIPPET_PATH, MOD_LUA_DIR

__all__ = ["MOD_WSE2_INV_INI", "PopTachengAdapter", "extract_generated_config"]

MOD_WSE2_INV_INI = (
    "; Prophesy of Pendor + TaCheng WSE2 Inventory Overhaul configuration\r\n"
    "use_list_inventory = 1\r\n"
    "use_dynamic_inventory = 1\r\n"
    "stack_consumables_by_unit = 1\r\n"
    "can_stash_horses = 1\r\n"
    "disable_inventory_speed_penalty = 2\r\n"
)


class PopTachengAdapter(PatchAdapter):
    """Thin Warband `.txt` adapter for Prophesy of Pendor + TaCheng."""

    def __init__(self, source_version: str = "12.29") -> None:
        self.source_version = source_version
        super().__init__(
            name="pop_tacheng",
            patch_txt=self._patch_txt,
            lua_files=self._lua_files,
            generated_files=self._generated_files,
            verify_txt=self._verify_txt,
            module_ini_config=None,  # Zero module.ini writes; defaults live in Lua.
            main_lua_block=self._main_lua_block,
            include_core_lua=True,
        )

    def _patch_txt(self, ctx: PatchContext) -> None:
        q = ensure_handlers(ctx)
        patch_scripts(ctx, q)
        patch_triggers(ctx, q)
        patch_simple_triggers(ctx, q)
        patch_menus(ctx, q)
        patch_dialogs(ctx, q)
        patch_presentations(ctx, q)
        patch_skills(ctx)

    def _lua_files(self, _ctx: PatchContext) -> Sequence[Tuple[str, str]]:
        # Skip static config_generated.lua because `_generated_files` emits a freshly extracted copy.
        files = [
            (src, dst)
            for src, dst in collect_dir_files(MOD_LUA_DIR, "lua/wse2_inv_pop")
            if os.path.basename(src) != "config_generated.lua"
        ]
        if not os.path.isfile(HEADER_OPS_PATH):
            raise PatchError(f"Missing required header_operations.py: {HEADER_OPS_PATH}")
        files.append((HEADER_OPS_PATH, "lua/msfiles/header_operations.py"))
        return files

    def _generated_files(self, ctx: PatchContext) -> Dict[str, Union[str, bytes]]:
        # Run extractor against the baseline dir (ctx.mod_dir), never mutating source files.
        baseline_ctx = PatchContext(ctx.mod_dir, dry_run=True)
        cfg_src = render_lua_config(extract_generated_data(baseline_ctx, source_version=self.source_version))
        return {
            "lua/wse2_inv_pop/config_generated.lua": cfg_src,
            "wse2_inv.ini": MOD_WSE2_INV_INI,
        }

    def _main_lua_block(self, _ctx: PatchContext) -> str:
        with open(MAIN_SNIPPET_PATH, encoding="utf-8") as fh:
            return fh.read().strip()

    def _verify_txt(self, ctx: PatchContext) -> Dict[str, str]:
        if ctx.menus is None:
            raise PatchError("menus.txt missing")
        trgs = locate_triggers(ctx)
        sts = locate_simple_triggers(ctx)
        gen = extract_generated_data(ctx, source_version=self.source_version)
        take_m = ctx.menus.get("menu_village_take_food")
        _, take_opt = find_unique_menu_option(take_m, lambda o: o.name == "mno_take_supplies", "take_supplies")
        elder_var, slot_var = extract_take_food_locals(take_opt.cons, label_prefix="verify:village_take_food")
        return {
            "triggers": ", ".join(f"{k}=trg[{v[0]}]" for k, v in sorted(trgs.items())),
            "simple_triggers": ", ".join(f"{k}=st[{v[0]}]" for k, v in sorted(sts.items())),
            "village_take_food_locals": f"elder=l({decode_tag(elder_var)[1]}), slot=l({decode_tag(slot_var)[1]})",
            "chest_exceptions": str(gen["chest_exceptions"]),
            "food_exempt_count": str(len(gen["food_exempt_troops"])),
        }
