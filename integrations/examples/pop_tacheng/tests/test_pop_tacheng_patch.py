"""End-to-end cross-layer tests for the Prophesy of Pendor + TaCheng thin adapter.

Real-module tests run against a temporary copy of `POP_TACHENG_MOD_DIR` (never mutating
the source directory). When `POP_TACHENG_MOD_DIR` is unset, real-module tests skip
cleanly while offline synthetic tests continue to run.
"""

from __future__ import annotations

import os
import re
import shutil
import sys
import tempfile
import unittest
from typing import Dict, List, Set, Tuple

TEST_DIR = os.path.dirname(os.path.abspath(__file__))
ADAPTER_DIR = os.path.abspath(os.path.join(TEST_DIR, ".."))
INTEGRATIONS_DIR = os.path.abspath(os.path.join(ADAPTER_DIR, "..", ".."))
REPO_ROOT = os.path.abspath(os.path.join(INTEGRATIONS_DIR, ".."))

for _p in (TEST_DIR, ADAPTER_DIR, INTEGRATIONS_DIR):
    if _p not in sys.path:
        sys.path.insert(0, _p)

from adapter import PopTachengAdapter, extract_generated_config  # noqa: E402
from _adapter.locators import locate_triggers  # noqa: E402
from bytecode_checks import (  # noqa: E402
    assert_no_try_begin_for_range_antipattern,
    collect_all_4013_and_slot_checks,
    collect_lua_env_ops,
    find_ungated_feature_ops,
    normalize_handler_name,
    parse_header_operation_names,
    sha256_file,
    snapshot_tree,
)
from lua_harness import LuaRuntime, load_installed_lua  # noqa: E402
from patcher_core import (  # noqa: E402
    ASSIGN,
    ELSE_TRY,
    OP_MASK,
    OP_WSE_INV_LUA_CALL,
    PatchContext,
    STR_STORE_STRING,
    TAG_QSTR,
    TROOP_INVENTORY_SLOT_GET_QUANTITY,
    decode_tag,
    find_unique_dialog,
    inject,
    itm,
    qstr,
    reg,
    restore,
    sreg,
    trp,
    validate_cns_spacing,
    verify,
)

POP_MOD_ENV = "POP_TACHENG_MOD_DIR"


class PopTachengSyntheticTests(unittest.TestCase):
    def _adapter_py_files(self) -> List[Tuple[str, str]]:
        out: List[Tuple[str, str]] = [
            ("adapter.py", os.path.join(ADAPTER_DIR, "adapter.py")),
            ("patch.py", os.path.join(ADAPTER_DIR, "patch.py")),
        ]
        for sub_dir in ("_adapter", "tests"):
            root = os.path.join(ADAPTER_DIR, sub_dir)
            for dp, _dirs, files in os.walk(root):
                for fn in sorted(files):
                    if fn.endswith(".py"):
                        abs_p = os.path.join(dp, fn)
                        rel = os.path.relpath(abs_p, ADAPTER_DIR).replace("\\", "/")
                        out.append((rel, abs_p))
        return out

    def test_no_hardcoded_local_paths_in_adapter_package(self) -> None:
        forbidden = (
            "/home/" + "favor",
            "/mnt/" + "c",
            "8752" + "02420",
            "C:\\" + "Users",
        )
        targets = self._adapter_py_files() + [("README.md", os.path.join(ADAPTER_DIR, "README.md"))]
        for rel, path in targets:
            with open(path, encoding="utf-8") as fh:
                content = fh.read()
            for pat in forbidden:
                self.assertNotIn(pat, content, f"Forbidden local path marker found in {rel}: {pat}")

    def test_no_hardcoded_numeric_symbol_tags_in_adapter(self) -> None:
        pat = re.compile(r"\b(?:trp|g|sc|itm|p|fac|skl|str_|qstr|prsnt|mnu|pt)\(\d+\)")
        for rel, path in self._adapter_py_files():
            if rel.startswith("tests/"):
                continue
            with open(path, encoding="utf-8") as fh:
                src = fh.read()
            hits = pat.findall(src)
            self.assertEqual(hits, [], f"Hardcoded numeric symbol tags found in {rel}: {hits}")

    def test_main_snippet_package_path(self) -> None:
        with open(os.path.join(ADAPTER_DIR, "lua", "main_snippet.lua"), encoding="utf-8") as fh:
            src = fh.read()
        self.assertIn('package.path = "./?.lua;./?/init.lua;" .. package.path', src)

    def test_camp_supplies_log_returns_three_values(self) -> None:
        with open(os.path.join(ADAPTER_DIR, "lua", "wse2_inv_pop", "init.lua"), encoding="utf-8") as fh:
            src = fh.read()
        self.assertIn("return true, d_amt, msg", src)
        self.assertNotIn("return true, d_amt, a_amt, msg", src)

    def test_pop_tacheng_lang_csv_crlf_and_cns_spacing(self) -> None:
        cns_csv = os.path.join(ADAPTER_DIR, "lua", "wse2_inv_pop", "lang", "cns", "pop_tacheng.csv")
        en_csv = os.path.join(ADAPTER_DIR, "lua", "wse2_inv_pop", "lang", "en", "pop_tacheng.csv")
        for csv_path in (cns_csv, en_csv):
            with open(csv_path, "rb") as fh:
                raw = fh.read()
            self.assertFalse(raw.startswith(b"\xef\xbb\xbf"), f"Unexpected UTF-8 BOM in {csv_path}")
            stripped = raw.replace(b"\r\n", b"")
            self.assertNotIn(b"\n", stripped, f"Bare LF in {csv_path}")
            self.assertNotIn(b"\r", stripped, f"Bare CR in {csv_path}")
            self.assertGreater(raw.count(b"\r\n"), 0, f"Expected CRLF lines in {csv_path}")

        with open(cns_csv, encoding="utf-8") as fh:
            for line_no, raw_ln in enumerate(fh, start=1):
                ln = raw_ln.rstrip("\r\n")
                if not ln:
                    continue
                self.assertIn("|", ln, f"Missing '|' in {cns_csv}:{line_no}")
                key, val = ln.split("|", 1)
                validate_cns_spacing(val, key=f"pop_tacheng.csv:{key}")

    def test_wse2_inv_pop_env_ops_in_header_operations(self) -> None:
        header_ops = os.path.join(REPO_ROOT, "lua", "msfiles", "header_operations.py")
        if not os.path.isfile(header_ops):
            self.skipTest("lua/msfiles/header_operations.py not yet present in worktree")
        declared = parse_header_operation_names(header_ops)
        used = collect_lua_env_ops(os.path.join(ADAPTER_DIR, "lua", "wse2_inv_pop"))
        missing = sorted(used - declared)
        self.assertEqual(missing, [], f"env.op names missing from header_operations.py: {missing}")


@unittest.skipUnless(
    os.environ.get(POP_MOD_ENV) and os.path.isdir(os.environ[POP_MOD_ENV]),
    f"Set {POP_MOD_ENV} to a Pop+TaCheng module directory to run real-module tests.",
)
class PopTachengRealModTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.src_mod_dir = os.path.abspath(os.environ[POP_MOD_ENV])
        cls.adapter = PopTachengAdapter()

    def _copy_mod(self, tmp_dir: str) -> str:
        dst = os.path.join(tmp_dir, "mod")
        shutil.copytree(self.src_mod_dir, dst)
        return dst

    def test_verify_and_full_lifecycle_cross_layer(self) -> None:
        with tempfile.TemporaryDirectory(prefix="pop_tacheng_e2e_") as tmp_dir:
            mod_dir = self._copy_mod(tmp_dir)
            had_lua_dir = os.path.exists(os.path.join(mod_dir, "lua"))
            orig_snapshot = snapshot_tree(mod_dir)
            orig_ctx = PatchContext(mod_dir, dry_run=True)
            orig_scripts = orig_ctx.scripts.count()
            orig_strings = orig_ctx.strings.count()
            orig_qstrs = orig_ctx.quick_strings.count()
            orig_ini = sha256_file(os.path.join(mod_dir, "module.ini"))
            _, orig_bad_slots, _ = collect_all_4013_and_slot_checks(mod_dir)

            # 1. Read-only verify passes with zero FingerprintError.
            v_res = verify(self.adapter, mod_dir)
            self.assertEqual(v_res["adapter"], "pop_tacheng")
            self.assertIn("food_exempt_count", v_res["adapter_checks"])
            self.assertEqual(int(v_res["adapter_checks"]["food_exempt_count"]), 43)
            self.assertEqual(snapshot_tree(mod_dir), orig_snapshot, "verify() must not modify any file")

            # Verify offline extractor output matches expected exemptions & chest exceptions.
            cfg_lua = extract_generated_config(mod_dir)
            self.assertIn("p_castle_49", cfg_lua)
            self.assertIn("p_castle_67", cfg_lua)

            # 2. First inject.
            inj1 = inject(self.adapter, mod_dir)
            snap1 = snapshot_tree(mod_dir)
            post_ctx = PatchContext(mod_dir, dry_run=True)

            # Quantitative hard constraints.
            self.assertEqual(post_ctx.scripts.count() - orig_scripts, 0, "Must add 0 scripts to scripts.txt")
            self.assertEqual(post_ctx.strings.count() - orig_strings, 0, "Must add 0 strings to strings.txt")
            self.assertGreater(post_ctx.quick_strings.count() - orig_qstrs, 0, "Should register handler names in quick_strings.txt")
            self.assertEqual(sha256_file(os.path.join(mod_dir, "module.ini")), orig_ini, "Must not modify module.ini")

            # Verify <ModDir>/wse2_inv.ini was emitted with CRLF and all 5 module-integration switches.
            mod_wse_ini = os.path.join(mod_dir, "wse2_inv.ini")
            self.assertTrue(os.path.isfile(mod_wse_ini), "wse2_inv.ini must be generated in module directory")
            with open(mod_wse_ini, "rb") as fh:
                raw_mod_ini = fh.read()
            self.assertIn(b"\r\n", raw_mod_ini)
            text_mod_ini = raw_mod_ini.decode("utf-8")
            for expected_line in (
                "use_list_inventory = 1",
                "use_dynamic_inventory = 1",
                "stack_consumables_by_unit = 1",
                "can_stash_horses = 1",
                "disable_inventory_speed_penalty = 2",
            ):
                self.assertIn(expected_line, text_mod_ini)

            # Validate CNS spacing on all modified CSV entries we own.
            cns_menus = post_ctx.get_csv("languages/cns/game_menus.csv")
            for k in ("mno_wse_open_center_chest", "mno_wse_open_household_chest", "mno_wse_inv_town_bazaar"):
                line = cns_menus.get(k)
                self.assertIsNotNone(line, f"Missing CNS menu entry: {k}")
                validate_cns_spacing(line.split("|", 1)[1], key=k)
            cns_skills = post_ctx.get_csv("languages/cns/skills.csv")
            sk_line = cns_skills.get("skl_inventory_management_desc")
            self.assertIsNotNone(sk_line)
            validate_cns_spacing(sk_line.split("|", 1)[1], key="skl_inventory_management_desc")
            cns_dialogs = post_ctx.get_csv("languages/cns/dialogs.csv")
            for did in (
                "dlga_village_elder_active_mission_2:village_elder_deliver_grain_thank",
                "dlga_village_elder_tell_deliver_grain_mission_2:village_elder_tell_deliver_grain_mission_3",
            ):
                self.assertEqual(cns_dialogs.get(did), f"{did}|{{s30}}")

            # Verify header_operations.py was installed byte-for-byte into <ModDir>/lua/msfiles/.
            src_header_ops = os.path.join(REPO_ROOT, "lua", "msfiles", "header_operations.py")
            dst_header_ops = os.path.join(mod_dir, "lua", "msfiles", "header_operations.py")
            self.assertTrue(os.path.isfile(dst_header_ops), "lua/msfiles/header_operations.py must be installed")
            self.assertEqual(sha256_file(dst_header_ops), sha256_file(src_header_ops))

            # Scan ALL 6 modified .txt files for opcode 4013, forbidden slots, trigger nesting, and 4000..4012 gating.
            calls_4013, bad_slots, all_blocks = collect_all_4013_and_slot_checks(mod_dir)
            self.assertEqual(
                bad_slots,
                orig_bad_slots,
                f"Patch introduced writes to troop_slot 3800..3899: {set(bad_slots) - set(orig_bad_slots)}",
            )
            self.assertGreater(len(calls_4013), 40, "Expected thin 4013 hooks across .txt files")

            qs_text: Dict[int, str] = {}
            if post_ctx.quick_strings is not None:
                for qi in range(post_ctx.quick_strings.count()):
                    parts = post_ctx.quick_strings.lines[1 + qi].split(" ", 1)
                    qs_text[qi] = parts[1] if len(parts) > 1 else ""

            gating_violations: List[str] = []
            no_4000_targets = {
                "dialog:dlga_deserter_barter:deserter_barter_2.cons",
                "dialog:dlga_bandit_barter:bandit_barter_2.cond",
                "dialog:dlga_master_craftsman_auction_price:master_craftsman_auction_decide.cond",
                "prsnt:prsnt_retirement.trg[0]",
            }
            for where, ops in all_blocks:
                if where.startswith("trigger["):
                    assert_no_try_begin_for_range_antipattern(where, ops)
                if where in no_4000_targets:
                    self.assertFalse(
                        any((s[0] & OP_MASK) == TROOP_INVENTORY_SLOT_GET_QUANTITY for s in ops),
                        f"{where} must not emit opcode 4000",
                    )
                gating_violations.extend(find_ungated_feature_ops(where, ops, qs_text))
            self.assertEqual(gating_violations, [], f"Ungated feature opcodes found: {gating_violations}")

            # Verify prsnt_budget_report emits two independent budget_remove_inputs calls.
            budget_pe = post_ctx.presentations.get("prsnt_budget_report")
            budget_rem_calls = [
                s for s in budget_pe.triggers[0][1]
                if (s[0] & OP_MASK) == OP_WSE_INV_LUA_CALL
                and decode_tag(s[1])[0] == TAG_QSTR
                and qs_text.get(decode_tag(s[1])[1]) == "budget_remove_inputs"
            ]
            self.assertEqual(len(budget_rem_calls), 2, f"Expected 2 independent budget_remove_inputs calls, got {budget_rem_calls}")
            self.assertEqual((budget_rem_calls[0][5], budget_rem_calls[0][6]), (0, 0))
            self.assertEqual((budget_rem_calls[1][3], budget_rem_calls[1][4]), (0, 0))

            # Fix 8: Verify grain turn-in fallback sets reg5 from required packs before s30 <- qstr_wse_fb_grain_turnin.
            d_grain_chk = find_unique_dialog(
                post_ctx.conversation,
                lambda d: d.dialog_id == "dlga_village_elder_active_mission_2:village_elder_deliver_grain_thank",
                "grain_turnin_fallback",
            )
            turnin_calls = [
                s for s in d_grain_chk.cond
                if (s[0] & OP_MASK) == OP_WSE_INV_LUA_CALL
                and decode_tag(s[1])[0] == TAG_QSTR
                and qs_text.get(decode_tag(s[1])[1]) == "pop_grain_turnin_text"
            ]
            self.assertEqual(len(turnin_calls), 1)
            req_packs = turnin_calls[0][2]
            q_fb_turnin = qstr(post_ctx.syms.quick_strings["qstr_wse_fb_grain_turnin"])
            fb_indices = [
                i for i, s in enumerate(d_grain_chk.cond)
                if (s[0] & OP_MASK) == STR_STORE_STRING and s[1] == sreg(30) and s[2] == q_fb_turnin
            ]
            self.assertEqual(len(fb_indices), 1)
            fb_idx = fb_indices[0]
            self.assertGreaterEqual(fb_idx, 2)
            self.assertEqual(d_grain_chk.cond[fb_idx - 2], (ELSE_TRY,))
            self.assertEqual(d_grain_chk.cond[fb_idx - 1], (ASSIGN, reg(5), req_packs))

            # Fix 9: Verify trg_goods and trg_daily emit per-merchant econ_refresh_special with zero econ_daily_maintenance.
            self.assertFalse(
                any(normalize_handler_name(raw) == "econ_daily_maintenance" for _, raw in calls_4013),
                "econ_daily_maintenance must not be emitted in patched PoP triggers",
            )
            trgs = locate_triggers(post_ctx)
            trp_salt = trp(post_ctx.syms.troops["trp_salt_mine_merchant"])
            trp_qm = trp(post_ctx.syms.troops["trp_order_quartermaster"])
            trp_noldor = trp(post_ctx.syms.troops["trp_noldor_merchant"])
            trp_quigfen = trp(post_ctx.syms.troops["trp_quigfen"])
            itm_book_noldor = itm(post_ctx.syms.items["itm_book_noldor_1"])

            def _special_calls(ops_seq):
                return [
                    tuple(s[2:]) for s in ops_seq
                    if (s[0] & OP_MASK) == OP_WSE_INV_LUA_CALL
                    and decode_tag(s[1])[0] == TAG_QSTR
                    and qs_text.get(decode_tag(s[1])[1]) == "econ_refresh_special"
                ]

            self.assertEqual(
                _special_calls(trgs["goods"][3]),
                [(trp_salt, 36, -1, 1), (trp_qm, 24, -1, 0)],
            )
            self.assertEqual(
                _special_calls(trgs["daily"][3]),
                [(trp_noldor, 30, -1, 0), (trp_quigfen, 15, itm_book_noldor, 0)],
            )

            # 3. Cross-layer LuaJIT verification (real LuaJIT 2.1 via lupa).
            self.assertIsNotNone(LuaRuntime, "lupa must be installed to run cross-layer LuaJIT contract checks")
            lua = load_installed_lua(mod_dir)
            handlers = lua.globals().wse2_inv.handlers
            unique_handlers: Set[str] = set()
            missing: List[Tuple[str, str]] = []
            for where, raw_name in calls_4013:
                norm = normalize_handler_name(raw_name)
                unique_handlers.add(norm)
                fn = handlers[norm]
                if fn is None or lua.eval("type")(fn) != "function":
                    missing.append((where, norm))
            self.assertEqual(missing, [], f"Unregistered 4013 handlers in LuaJIT: {missing}")

            # Exercise key handlers directly in LuaJIT to verify return contracts.
            ok, spd = handlers["party_speed_multiplier"](0, 100)
            self.assertTrue(ok)
            self.assertIsInstance(spd, int)
            self.assertGreaterEqual(spd, 10)

            # bazaar_can_open: false without merchants, true with all 4 merchants set.
            self.assertFalse(handlers["bazaar_can_open"](22)[0])
            lua.execute("_state.slots[22] = { [21]=100, [22]=101, [23]=102, [24]=103 }")
            ok, flag = handlers["bazaar_can_open"](22)
            self.assertTrue(ok)
            self.assertEqual(flag, 1)

            # econ_buy_price: luxury vs bulk returns int.
            lua.execute("_state.items[83] = { type=11, value=700, weight=2000, max_ammo=1, props=0x00010000 }")
            ok, buy_p = handlers["econ_buy_price"](83, 0, 1000, 26, 22)
            self.assertTrue(ok)
            self.assertGreater(buy_p, 1000)

            # queue_arm_pending with integer ID 1 -> arms trp_temp_troop (3).
            self.assertTrue(handlers["queue_arm_pending"](1))
            self.assertEqual(lua.eval("_state.ordered_slots.enabled"), 1)
            self.assertEqual(lua.eval("_state.ordered_slots.troop"), 3)

            # pop_grain_accept_text with unit-stacked consumable grain (max_ammo=50).
            lua.execute("_state.items[111] = { type=11, value=40, weight=5000, max_ammo=50, props=0x02080000 }")
            ok, amt, msg = handlers["pop_grain_accept_text"](2)
            self.assertTrue(ok)
            self.assertEqual(amt, 100)
            self.assertIn("100", msg)
            self.assertEqual(lua.eval("_state.reg[5]"), 100)
            self.assertEqual(lua.eval("_state.sreg[0]"), msg)

            # pop_camp_supplies_log_text returns 3 values: ok, d_amt, msg.
            lua.execute(
                """
                _state.items[107] = { type=11, value=60, weight=2000, max_ammo=10, props=0x02080000 }
                _state.items[101] = { type=11, value=40, weight=2000, max_ammo=10, props=0x02080000 }
                _state.sreg[54] = "Camp"
                _state.sreg[2] = "Leader"
                """
            )
            camp_res = handlers["pop_camp_supplies_log_text"](5, 1)
            self.assertEqual(len(camp_res), 3)
            self.assertTrue(camp_res[0])
            self.assertEqual(camp_res[1], 50)
            self.assertIsInstance(camp_res[2], str)

            # consume_food_round_robin: depletes 1 unit from each distinct food type.
            lua.execute(
                """
                _state.items[102] = { type=11, value=50, weight=2000, max_ammo=10, props=0x02080000, food_bonus=2 }
                _state.items[107] = { type=11, value=60, weight=2000, max_ammo=10, props=0x02080000, food_bonus=3 }
                _state.inv[0] = {
                    [10] = { item=102, imod=0, qty=5 },
                    [11] = { item=107, imod=0, qty=5 },
                }
                """
            )
            ok, rem = handlers["consume_food_round_robin"](2)
            self.assertTrue(ok)
            self.assertEqual(rem, 0)
            self.assertEqual(lua.eval("_state.inv[0][10].qty"), 4)
            self.assertEqual(lua.eval("_state.inv[0][11].qty"), 4)

            # steal_goods 3 modes: take, clear(1) refund, clear(2) confiscate.
            lua.execute(
                """
                _state.gvars.g_steal_goods_merchant = 500
                _state.gvars.g_steal_goods_slot = 10
                _state.gvars.g_steal_goods_item = 83
                _state.gvars.g_steal_goods_count = 0
                _state.inv[0] = {}
                _state.inv[500] = { [10] = { item=83, imod=0, qty=3 } }
                """
            )
            sg = lua.globals()._pop.steal_goods
            sg.take()
            self.assertEqual(lua.eval("_state.gvars.g_steal_goods_count"), 1)
            self.assertEqual(lua.eval("_state.inv[500][10].qty"), 2)
            sg.clear_loot(1)  # refund back to merchant
            self.assertEqual(lua.eval("_state.inv[500][10].qty"), 3)
            self.assertIsNone(lua.eval("_state.inv[0][10]"))

            sg.take()
            sg.clear_loot(2)  # confiscate from player
            self.assertEqual(lua.eval("_state.inv[500][10].qty"), 2)
            self.assertIsNone(lua.eval("_state.inv[0][10]"))

            # Fix 9 (LuaJIT): econ_refresh_special isolates each of the 4 PoP special merchants strictly.
            salt_id = post_ctx.syms.troops["trp_salt_mine_merchant"]
            qm_id = post_ctx.syms.troops["trp_order_quartermaster"]
            noldor_id = post_ctx.syms.troops["trp_noldor_merchant"]
            quigfen_id = post_ctx.syms.troops["trp_quigfen"]
            book_id = post_ctx.syms.items["itm_book_noldor_1"]
            lua.execute(
                f"""
                _state.add_merch = {{}}
                game.op.troop_add_merchandise = function(trp_id, itype, count)
                    _state.add_merch[#_state.add_merch + 1] = {{ trp_id, itype, count }}
                end
                local function seed_slots(tid, count, tail_item)
                    _state.inv[tid] = {{}}
                    for i = 0, count - 1 do
                        local iid = (i == count - 1 and tail_item) or 83
                        _state.inv[tid][10 + i] = {{ item = iid, imod = 0, qty = 1 }}
                    end
                end
                _state.items[{book_id}] = {{ type=20, value=10, weight=1000, max_ammo=1, props=0 }}
                seed_slots({salt_id}, 38, nil)
                seed_slots({qm_id}, 26, nil)
                seed_slots({noldor_id}, 32, nil)
                seed_slots({quigfen_id}, 17, {book_id})
                function _count_inv(tid)
                    local n = 0
                    for _k, _v in pairs(_state.inv[tid] or {{}}) do n = n + 1 end
                    return n
                end
                function _has_item(tid, iid)
                    for _k, v in pairs(_state.inv[tid] or {{}}) do
                        if v.item == iid then return true end
                    end
                    return false
                end
                """
            )
            count_inv = lua.globals()._count_inv
            has_item = lua.globals()._has_item

            self.assertIs(handlers["econ_refresh_special"](salt_id, 36, -1, 1), True)
            self.assertEqual((count_inv(salt_id), count_inv(qm_id), count_inv(noldor_id), count_inv(quigfen_id)), (36, 26, 32, 17))
            self.assertEqual(lua.eval("#_state.add_merch"), 0)

            self.assertIs(handlers["econ_refresh_special"](qm_id, 24, -1, 0), True)
            self.assertEqual((count_inv(salt_id), count_inv(qm_id), count_inv(noldor_id), count_inv(quigfen_id)), (36, 24, 32, 17))
            self.assertEqual(lua.eval("#_state.add_merch"), 0)

            self.assertIs(handlers["econ_refresh_special"](quigfen_id, 15, book_id, 0), True)
            self.assertEqual((count_inv(salt_id), count_inv(qm_id), count_inv(noldor_id), count_inv(quigfen_id)), (36, 24, 32, 15))
            self.assertTrue(has_item(quigfen_id, book_id))
            self.assertEqual(lua.eval("#_state.add_merch"), 0)

            self.assertIs(handlers["econ_refresh_special"](noldor_id, 30, -1, 0), True)
            self.assertEqual((count_inv(salt_id), count_inv(qm_id), count_inv(noldor_id), count_inv(quigfen_id)), (36, 24, 30, 15))
            self.assertEqual(lua.eval("#_state.add_merch"), 0)

            # Underfilled salt_mine_merchant triggers refill_goods=1 without touching other 3 merchants
            lua.execute(f"for s = 40, 45 do _state.inv[{salt_id}][s] = nil end")
            self.assertIs(handlers["econ_refresh_special"](salt_id, 36, -1, 1), True)
            self.assertEqual(lua.eval("#_state.add_merch"), 1)
            self.assertEqual(
                (lua.eval("_state.add_merch[1][1]"), lua.eval("_state.add_merch[1][2]"), lua.eval("_state.add_merch[1][3]")),
                (salt_id, 11, 6),
            )
            self.assertEqual((count_inv(qm_id), count_inv(noldor_id), count_inv(quigfen_id)), (24, 30, 15))

            # 4. Idempotent second inject produces byte-identical snapshot.
            inj2 = inject(self.adapter, mod_dir)
            self.assertTrue(inj2["replayed_from_backup"])
            snap2 = snapshot_tree(mod_dir)
            self.assertEqual(snap1, snap2, "2nd inject must match 1st inject SHA-256 byte-for-byte")

            # 5. Restore returns every original file byte-for-byte and removes created lua/ files & dirs.
            res = restore(mod_dir)
            snap_restored = snapshot_tree(mod_dir)
            self.assertEqual(snap_restored, orig_snapshot, "restore() must match pre-inject SHA-256 byte-for-byte")
            if not had_lua_dir:
                self.assertFalse(os.path.exists(os.path.join(mod_dir, "lua")), "Created lua/ dir must be cleaned up")
            else:
                self.assertFalse(
                    os.path.exists(os.path.join(mod_dir, "lua", "wse2_inv")),
                    "Created lua/wse2_inv/ dir must be cleaned up",
                )
                self.assertFalse(
                    os.path.exists(os.path.join(mod_dir, "lua", "wse2_inv_pop")),
                    "Created lua/wse2_inv_pop/ dir must be cleaned up",
                )

            # Report metrics clearly in test output.
            print(
                f"\n[pop_tacheng e2e] stats={inj1['stats']} "
                f"scripts_added={post_ctx.scripts.count() - orig_scripts} "
                f"strings_added={post_ctx.strings.count() - orig_strings} "
                f"quick_strings_added={post_ctx.quick_strings.count() - orig_qstrs} "
                f"4013_sites={len(calls_4013)} unique_handlers={len(unique_handlers)} "
                f"matched={len(unique_handlers) - len(missing)}/{len(unique_handlers)} "
                f"restored_files={len(res['restored_files'])} removed_files={len(res['removed_files'])}"
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
