"""Unit tests for integrations.patcher_core (100% mod-agnostic)."""

from __future__ import annotations

import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr

_REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
if _REPO_ROOT not in sys.path:
    sys.path.insert(0, _REPO_ROOT)

from integrations.patcher_core import (  # noqa: E402
    ASSIGN,
    BACKUP_DIRNAME,
    BytecodeValidationError,
    ELSE_TRY,
    EQ,
    FingerprintError,
    MODULE_INI_BEGIN,
    MODULE_INI_END,
    MenusFile,
    ModuleIniFile,
    NEG,
    OP_WSE_INV_LUA_CALL,
    PatchAdapter,
    PatchContext,
    PatchError,
    QuickStringsFile,
    SkillsFile,
    TAG_QSTR,
    TRY_BEGIN,
    TRY_END,
    decode_tag,
    emit_lua_call,
    emit_lua_call_neg,
    encode_ops,
    extract_scene_chest_exceptions,
    extract_unique_local,
    find_closing_try,
    find_unique,
    find_unique_dialog,
    find_unique_menu_option,
    find_unique_op_index,
    find_unique_simple_trigger,
    find_unique_trigger,
    g,
    inject,
    l,
    qstr,
    reg,
    restore,
    run_cli,
    sreg,
    status,
    str_,
    validate_cns_spacing,
    validate_ops,
    verify,
)


def _read_bytes(path: str) -> bytes:
    with open(path, "rb") as fh:
        return fh.read()


def _sha256_tree(root: str) -> dict[str, str]:
    out: dict[str, str] = {}
    for cur, dirs, files in os.walk(root):
        dirs.sort()
        for f in sorted(files):
            abs_p = os.path.join(cur, f)
            rel_p = os.path.relpath(abs_p, root).replace("\\", "/")
            out[rel_p] = hashlib.sha256(_read_bytes(abs_p)).hexdigest()
    return out


def _make_minimal_mod(root: str, *, with_main_lua: bool = False, crlf: bool = True, bom_csv: bool = False) -> None:
    nl = "\r\n" if crlf else "\n"

    def write(rel: str, text: str, *, encoding: str = "latin-1", bom: bool = False) -> None:
        abs_p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(abs_p), exist_ok=True)
        raw = (b"\xef\xbb\xbf" if bom else b"") + text.replace("\n", nl).encode(encoding)
        with open(abs_p, "wb") as fh:
            fh.write(raw)

    # scripts.txt: 2 scripts
    s0_ops = encode_ops([(ASSIGN, l(0), 42), (ASSIGN, reg(0), l(0))])
    s1_ops = encode_ops([(EQ, reg(0), 1)])
    write(
        "scripts.txt",
        f"scriptsfile version 1\n2\nsample_script -1\n {s0_ops} \ncf_sample -1\n {s1_ops} \n",
    )

    # strings.txt
    write("strings.txt", "stringsfile version 1\n2\nstr_a Hello_world\nstr_b Goodbye\n")

    # quick_strings.txt (1-line header!)
    write("quick_strings.txt", "2\nqstr_First First_text\nqstr_Second Second_text\n")

    # triggers.txt
    t0_cond = encode_ops([(EQ, g(0), 1)])
    t0_cons = encode_ops([(ASSIGN, reg(0), 10)])
    t1_cond = encode_ops([(EQ, g(0), 2)])
    t1_cons = encode_ops([(ASSIGN, reg(0), 20)])
    write(
        "triggers.txt",
        f"triggersfile version 1\n2\n0.000000 0.000000 0.000000  {t0_cond}  {t0_cons} \n1.000000 0.000000 0.000000  {t1_cond}  {t1_cons} \n",
    )

    # simple_triggers.txt
    st0 = encode_ops([(ASSIGN, reg(1), 5)])
    st1 = encode_ops([(ASSIGN, reg(2), 9)])
    write(
        "simple_triggers.txt",
        f"simple_triggers_file version 1\n2\n24.000000  {st0} \n12.000000  {st1} \n",
    )

    # menus.txt
    m_init = encode_ops([])
    o1_cond = encode_ops([(EQ, g(0), 1)])
    o1_cons = encode_ops([(ASSIGN, reg(0), 1)])
    o2_cond = encode_ops([])
    o2_cons = encode_ops([(ASSIGN, reg(0), 2)])
    write(
        "menus.txt",
        f"menusfile version 1\n1\nmenu_town 0 Town_menu none {m_init} 2\n"
        f" mno_opt_a  {o1_cond}  Enter_A  {o1_cons}  .  mno_opt_b  {o2_cond}  Leave  {o2_cons}  . \n",
    )

    # presentations.txt
    p0 = encode_ops([(ASSIGN, reg(0), 0)])
    write(
        "presentations.txt",
        f"presentationsfile version 1\n1\nprsnt_demo 0 0 1\n-60.000000  {p0} \n",
    )

    # conversation.txt
    d0_c = encode_ops([(EQ, g(0), 1)])
    d0_r = encode_ops([(ASSIGN, reg(0), 7)])
    d1_c = encode_ops([])
    d1_r = encode_ops([])
    write(
        "conversation.txt",
        f"dialogsfile version 2\n2\n"
        f"dlga_start:opt1 0 0  {d0_c} Hello_there  end  {d0_r} NO_VOICEOVER \n"
        f"dlga_start:opt2 0 0  {d1_c} Bye_now  close_window  {d1_r} NO_VOICEOVER \n",
    )

    # skills.txt
    write("skills.txt", "1\nskl_inventory_management Inventory_Management 0 10 Increases_inventory_capacity.\n")

    # minimal symbol files
    write("variables.txt", "g_flag\n")
    write(
        "troops.txt",
        "troopsfile version 2\n4\ntrp_player Player Players 0 0 0 0 0 0 0\n"
        "trp_town_1_chest Chest Chest 0 0 0 0 0 0 0\n"
        "trp_town_2_chest Chest Chest 0 0 0 0 0 0 0\n"
        "trp_town_3_chest Chest Chest 0 0 0 0 0 0 0\n",
    )
    write(
        "item_kinds1.txt",
        "itemsfile version 3\n1\n itm_sword Sword Sword 1 x 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n",
    )
    write(
        "parties.txt",
        "partiesfile version 1\n3 3\n"
        " 1 0 0 p_town_1 Town_1 0 0 0 0 0 0 0 0 0 0.0 0.0 0.0 0.0 0.0 0.0 0 0\n"
        " 1 1 1 p_town_2 Town_2 0 0 0 0 0 0 0 0 0 0.0 0.0 0.0 0.0 0.0 0.0 0 0\n"
        " 1 2 2 p_town_3 Town_3 0 0 0 0 0 0 0 0 0 0.0 0.0 0.0 0.0 0.0 0.0 0 0\n",
    )
    write("factions.txt", "factionsfile version 1\n1\nfac_no_faction No_Faction 0 11184810\n")
    write(
        "scenes.txt",
        "scenesfile version 1\n3\n"
        "scn_town_1_castle town_1_castle 0 none none 0 0 0 0 0 none\n0\n1 1\n0\n"
        "scn_town_2_castle town_2_castle 0 none none 0 0 0 0 0 none\n0\n1 3\n0\n"
        "scn_town_3_castle town_3_castle 0 none none 0 0 0 0 0 none\n0\n1 3\n0\n",
    )
    write("module.ini", "module_name = DemoMod\ncompatible_with_warband = 1\n")
    write(
        "languages/cns/game_strings.csv",
        "str_a|你 好\n",
        encoding="utf-8",
        bom=bom_csv,
    )
    if with_main_lua:
        write("lua/main.lua", "-- existing user header\nlocal user_flag = true\n", encoding="utf-8")


class TestQuickStrings(unittest.TestCase):
    def test_roundtrip_and_append_preserves_crlf_and_does_not_touch_strings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp, crlf=True)
            orig_strings = _read_bytes(os.path.join(tmp, "strings.txt"))
            qs_path = os.path.join(tmp, "quick_strings.txt")
            orig_qs = _read_bytes(qs_path)

            qs = QuickStringsFile(qs_path)
            self.assertEqual(qs.count(), 2)
            qs.verify_roundtrip()
            self.assertEqual(qs.render_bytes(), orig_qs)

            idx, appended = qs.ensure("qstr_lua_demo", "demo handler")
            self.assertTrue(appended)
            self.assertEqual(idx, 2)
            self.assertEqual(qs.count(), 3)
            qs.save()

            raw_after = _read_bytes(qs_path)
            self.assertIn(b"\r\n", raw_after)
            self.assertNotIn(b"\n", raw_after.replace(b"\r\n", b""))
            self.assertEqual(_read_bytes(os.path.join(tmp, "strings.txt")), orig_strings)

            qs2 = QuickStringsFile(qs_path)
            qs2.verify_roundtrip()
            self.assertEqual(qs2.count(), 3)
            self.assertEqual(qs2.get("qstr_lua_demo"), (2, "demo_handler"))

            # Idempotent re-ensure
            idx2, appended2 = qs2.ensure("qstr_lua_demo", "demo handler")
            self.assertFalse(appended2)
            self.assertEqual(idx2, 2)
            self.assertFalse(qs2.dirty)


class TestOpcodesAndValidation(unittest.TestCase):
    def test_emit_lua_call_and_neg_bytecode(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp)
            ctx = PatchContext(tmp)
            q_idx = ctx.ensure_quick_string("qstr_h", "my_handler")
            self.assertEqual(TAG_QSTR, 22)
            self.assertEqual(decode_tag(qstr(q_idx)), (22, q_idx))

            call = emit_lua_call(qstr(q_idx), reg(0), 5)
            self.assertEqual(call[0], OP_WSE_INV_LUA_CALL)
            self.assertEqual(call[0], 4013)
            self.assertEqual(call[1], qstr(q_idx))

            call_neg = emit_lua_call_neg(qstr(q_idx), reg(1))
            self.assertEqual(call_neg[0], NEG | 4013)

            # Wrapped in try_begin is valid in non-cf scripts
            block = [(TRY_BEGIN,), call, (ELSE_TRY,), (ASSIGN, reg(0), 0), (TRY_END,)]
            validate_ops(block, is_cf=False, label="wrapped", syms=ctx.syms)

            # Valid bare inside cf script
            validate_ops([call_neg], is_cf=True, label="cf_bare", syms=ctx.syms)

            # Bare 4013 at depth 0 in non-cf script MUST fail validation
            with self.assertRaises(BytecodeValidationError):
                validate_ops([call], is_cf=False, label="bare_non_cf", syms=ctx.syms)

            # Invalid tag on handler operand MUST fail validation
            with self.assertRaises(BytecodeValidationError):
                validate_ops([(TRY_BEGIN,), (4013, reg(0)), (TRY_END,)], is_cf=False, label="bad_arg0")

            # Out-of-bounds qstr MUST fail validation
            with self.assertRaises(BytecodeValidationError):
                validate_ops([(TRY_BEGIN,), emit_lua_call(qstr(999)), (TRY_END,)], is_cf=False, syms=ctx.syms)

            # sreg tag != 0 MUST fail validation on STR_STORE_STRING
            with self.assertRaises(BytecodeValidationError):
                validate_ops([(2320, reg(0), str_(0))], is_cf=False, label="bad_sreg")

            # Valid plain sreg(0) passes
            validate_ops([(2320, sreg(0), str_(0))], is_cf=False, syms=ctx.syms)


class TestFingerprintMatchers(unittest.TestCase):
    def test_find_unique_strict_counts(self) -> None:
        self.assertEqual(find_unique([1, 2, 3], lambda x: x == 2, "two"), 2)
        with self.assertRaises(FingerprintError) as ctx0:
            find_unique([1, 2, 3], lambda x: x == 9, "missing")
        self.assertIn("got 0", str(ctx0.exception))

        with self.assertRaises(FingerprintError) as ctx2:
            find_unique([1, 2, 2, 3], lambda x: x == 2, "dup")
        self.assertIn("got 2", str(ctx2.exception))

    def test_domain_specific_finders_and_local_extraction(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp)
            ctx = PatchContext(tmp)

            t_idx, timing, _, _ = find_unique_trigger(
                ctx.triggers, lambda idx, tm, cond, cons: any(op[0] == ASSIGN and op[2] == 20 for op in cons), "t20"
            )
            self.assertEqual(t_idx, 1)
            self.assertTrue(timing.startswith("1.0"))
            with self.assertRaises(FingerprintError):
                find_unique_trigger(ctx.triggers, lambda idx, tm, cond, cons: True, "all")

            st_idx, _, _ = find_unique_simple_trigger(
                ctx.simple_triggers, lambda idx, iv, ops: iv.startswith("12."), "st12"
            )
            self.assertEqual(st_idx, 1)
            with self.assertRaises(FingerprintError):
                find_unique_simple_trigger(ctx.simple_triggers, lambda idx, iv, ops: False, "none")

            menu = ctx.menus.get("menu_town")
            opt_idx, opt = find_unique_menu_option(menu, lambda o: o.name == "mno_opt_a", "opt_a")
            self.assertEqual(opt_idx, 0)
            self.assertEqual(opt.text, "Enter_A")
            with self.assertRaises(FingerprintError):
                find_unique_menu_option(menu, lambda o: o.name.startswith("mno_"), "all_opts")

            dlg = find_unique_dialog(ctx.conversation, lambda d: d.text == "Hello_there", "hello")
            self.assertEqual(dlg.dialog_id, "dlga_start:opt1")
            with self.assertRaises(FingerprintError):
                find_unique_dialog(ctx.conversation, lambda d: d.speaker == "0", "all_dlgs")

            # Shifted local extraction: local is l(5) instead of l(0)
            shifted_ops = [(ASSIGN, l(5), 42), (ASSIGN, reg(0), l(5))]
            op_i = find_unique_op_index(shifted_ops, lambda i, op: op[0] == ASSIGN and op[2] == 42, "assign42")
            self.assertEqual(op_i, 0)
            local_op = extract_unique_local(
                shifted_ops, lambda op: op[0] == ASSIGN and op[2] == 42, "val_local", arg_index=0
            )
            self.assertEqual(local_op, l(5))

            # Non-local target raises FingerprintError
            with self.assertRaises(FingerprintError):
                extract_unique_local(
                    shifted_ops, lambda op: op[0] == ASSIGN and op[1] == reg(0), "not_local", arg_index=0
                )

    def test_extract_scene_chest_exceptions(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp)
            ctx = PatchContext(tmp)
            # p_town_0=0->chest 1 (delta +1), p_town_1=1->chest 3 (delta +2), p_town_2=2->chest 3 (delta +1)
            exc = extract_scene_chest_exceptions(
                os.path.join(tmp, "scenes.txt"),
                ctx.syms.parties,
                ctx.syms.troops,
                town_prefix="p_town_",
                castle_prefix="p_castle_",
            )
            self.assertEqual(exc, {1: 3})


class TestCnsSpacing(unittest.TestCase):
    def test_valid_and_invalid_cns_lines(self) -> None:
        # Valid examples matching lua/wse2_inv/text.lua
        validate_cns_spacing("你 好 ")
        validate_cns_spacing("负 重  12 / 30")
        validate_cns_spacing("已 选  {count} 项 ")
        validate_cns_spacing("已 选  {count}项 ")
        validate_cns_spacing("状 态 : 正 常 ")
        validate_cns_spacing("第 一 行 \n第 二 行 ^第 三 行 ")
        validate_cns_spacing("(你 好 )")

        # Missing space between Han chars
        with self.assertRaises(PatchError):
            validate_cns_spacing("你好 ")

        # Missing trailing space after Han
        with self.assertRaises(PatchError):
            validate_cns_spacing("你 好")

        # Single space instead of double space between Han and non-punct ASCII
        with self.assertRaises(PatchError):
            validate_cns_spacing("负 重 12")

        # Forbidden fullwidth punctuation / arrow / em dash
        for bad in ("你 好 ，世 界 ", "A → B", "A — B", "（你 好 ）"):
            with self.assertRaises(PatchError):
                validate_cns_spacing(bad)

        # Space after opening bracket before Han
        with self.assertRaises(PatchError):
            validate_cns_spacing("( 你 好 )")

        # Two spaces after placeholder '}' before Han
        with self.assertRaises(PatchError):
            validate_cns_spacing("{x}  你 好 ")

        # Trailing space after closing punctuation
        with self.assertRaises(PatchError):
            validate_cns_spacing("你 好: ")


class TestRunnerLifecycle(unittest.TestCase):
    def _build_adapter(self, core_dir: str) -> PatchAdapter:
        def patch_txt(ctx: PatchContext) -> None:
            q_idx = ctx.ensure_quick_string("qstr_demo_hook", "demo_hook")

            def _patch_s(ops):
                return [(TRY_BEGIN,), emit_lua_call(qstr(q_idx), l(0)), (ELSE_TRY,), *ops, (TRY_END,)]

            ctx.patch_script("sample_script", _patch_s)
            ctx.ensure_string("str_demo", "Demo label", "示 例 ")

        def generated(_ctx: PatchContext) -> dict[str, str]:
            return {
                "lua/demo_mod/config_generated.lua": "return { demo = true }\n",
                "lua/demo_mod/lang/en/mod.csv": "demo_k|Demo\n",
                "lua/demo_mod/lang/cns/mod.csv": "demo_k|示 例 \n",
            }

        def verify_txt(ctx: PatchContext) -> dict[str, str]:
            idx = find_unique_op_index(
                ctx.scripts.get_ops("sample_script")[2],
                lambda i, op: op[0] == ASSIGN and op[2] == 42,
                "anchor",
            )
            return {"sample_script_anchor": f"ok@{idx}"}

        return PatchAdapter(
            name="demo_mod",
            patch_txt=patch_txt,
            generated_files=generated,
            verify_txt=verify_txt,
            module_ini_config=lambda _ctx: {"use_list_inventory": 1, "demo_key": 7},
            main_lua_block='require("wse2_inv.init").setup(require("demo_mod.config_generated"))\n',
            core_lua_dir=core_dir,
            include_core_lua=True,
        )

    def test_inject_idempotent_and_restore_byte_identical_with_new_main_lua(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp, with_main_lua=False, crlf=True, bom_csv=True)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")
            baseline_hashes = _sha256_tree(tmp)

            adapter = self._build_adapter(fake_core)

            # dry-run MUST not alter workspace
            dry_res = inject(adapter, tmp, dry_run=True)
            self.assertTrue(dry_res["dry_run"])
            self.assertEqual(_sha256_tree(tmp), baseline_hashes)

            # 1st inject
            res1 = inject(adapter, tmp)
            self.assertFalse(res1["replayed_from_backup"])
            self.assertTrue(os.path.exists(os.path.join(tmp, "lua", "main.lua")))
            self.assertTrue(os.path.exists(os.path.join(tmp, "lua", "wse2_inv", "init.lua")))
            self.assertTrue(os.path.exists(os.path.join(tmp, "lua", "demo_mod", "config_generated.lua")))
            st = status(tmp)
            self.assertTrue(st["backup_present"])
            self.assertTrue(st["module_ini_block"])
            self.assertTrue(st["main_lua_block"])
            hashes_after_1 = {k: v for k, v in _sha256_tree(tmp).items() if not k.startswith(".wse2_inv_patch_backup/")}

            # verify (read-only)
            ver = verify(adapter, tmp)
            self.assertEqual(ver["adapter_checks"]["sample_script_anchor"], "ok@3")

            # 2nd inject MUST be idempotent
            res2 = inject(adapter, tmp)
            self.assertTrue(res2["replayed_from_backup"])
            hashes_after_2 = {k: v for k, v in _sha256_tree(tmp).items() if not k.startswith(".wse2_inv_patch_backup/")}
            self.assertEqual(hashes_after_1, hashes_after_2)

            # restore MUST match baseline SHA-256 100% and remove created dirs/files
            restore(tmp)
            self.assertEqual(_sha256_tree(tmp), baseline_hashes)
            self.assertFalse(os.path.exists(os.path.join(tmp, "lua")))
            self.assertFalse(os.path.exists(os.path.join(tmp, ".wse2_inv_patch_backup")))

    def test_preserves_existing_main_lua_and_restores_byte_for_byte(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp, with_main_lua=True, crlf=True)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")
            baseline_hashes = _sha256_tree(tmp)
            orig_main = _read_bytes(os.path.join(tmp, "lua", "main.lua"))

            adapter = self._build_adapter(fake_core)
            inject(adapter, tmp)

            patched_main = _read_bytes(os.path.join(tmp, "lua", "main.lua")).decode("utf-8")
            self.assertIn("-- existing user header", patched_main)
            self.assertIn("local user_flag = true", patched_main)
            self.assertIn("wse2_inv_patch begin:demo_mod", patched_main)
            self.assertIn("wse2_inv_patch end:demo_mod", patched_main)

            # Idempotent re-inject keeps exactly one managed block
            inject(adapter, tmp)
            patched_main2 = _read_bytes(os.path.join(tmp, "lua", "main.lua")).decode("utf-8")
            self.assertEqual(patched_main2.count("wse2_inv_patch begin:demo_mod"), 1)
            self.assertEqual(patched_main2, patched_main)

            restore(tmp)
            self.assertEqual(_read_bytes(os.path.join(tmp, "lua", "main.lua")), orig_main)
            self.assertEqual(_sha256_tree(tmp), baseline_hashes)
            self.assertTrue(os.path.isdir(os.path.join(tmp, "lua")))
            self.assertFalse(os.path.exists(os.path.join(tmp, "lua", "demo_mod")))
            self.assertFalse(os.path.exists(os.path.join(tmp, "lua", "wse2_inv")))

    def test_skips_bulky_asset_dirs_during_staging(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp)
            os.makedirs(os.path.join(tmp, "Textures"), exist_ok=True)
            with open(os.path.join(tmp, "Textures", "big.dds"), "wb") as fh:
                fh.write(b"\x00" * 64)
            with open(os.path.join(tmp, "cache.fxo"), "wb") as fh:
                fh.write(b"\x01" * 64)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")

            seen_entries: list[str] = []
            base_adapter = self._build_adapter(fake_core)

            def _patch_and_inspect(ctx: PatchContext) -> None:
                seen_entries.extend(os.listdir(ctx.mod_dir))
                base_adapter.patch_txt(ctx)

            adapter = PatchAdapter(
                name=base_adapter.name,
                patch_txt=_patch_and_inspect,
                core_lua_dir=base_adapter.core_lua_dir,
                include_core_lua=base_adapter.include_core_lua,
                generated_files=base_adapter.generated_files,
                main_lua_block=base_adapter.main_lua_block,
                module_ini_config=base_adapter.module_ini_config,
                verify_txt=base_adapter.verify_txt,
            )
            inject(adapter, tmp, dry_run=True)
            self.assertNotIn("Textures", seen_entries)
            self.assertNotIn("cache.fxo", seen_entries)
            self.assertIn("scripts.txt", seen_entries)
            self.assertIn("languages", seen_entries)


class TestHardeningAndValidation(unittest.TestCase):
    def test_restore_preverifies_all_backups_before_writing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp, with_main_lua=False, crlf=True)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")
            adapter = TestRunnerLifecycle()._build_adapter(fake_core)
            inject(adapter, tmp)

            patched_hashes = _sha256_tree(tmp)
            manifest_path = os.path.join(tmp, BACKUP_DIRNAME, "manifest.json")
            with open(manifest_path, encoding="utf-8") as fh:
                manifest = json.load(fh)
            mod_keys = sorted(manifest["modified_files"].keys())
            self.assertGreaterEqual(len(mod_keys), 2)

            # Corrupt the LAST backup blob's hash -> first file must NOT be overwritten on restore failure.
            last_rel = mod_keys[-1]
            last_blob = os.path.join(tmp, BACKUP_DIRNAME, "files", manifest["modified_files"][last_rel]["backup_file"])
            with open(last_blob, "ab") as fh:
                fh.write(b"X")
            with self.assertRaises(PatchError):
                restore(tmp)
            self.assertEqual(_sha256_tree(tmp)[mod_keys[0]], patched_hashes[mod_keys[0]])

            # Remove the backup blob altogether -> still fails atomically before overwriting.
            os.remove(last_blob)
            with self.assertRaises(PatchError):
                restore(tmp)
            self.assertEqual(_sha256_tree(tmp)[mod_keys[0]], patched_hashes[mod_keys[0]])

    def test_corrupt_module_ini_and_main_lua_markers_raise(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp, with_main_lua=True, crlf=True)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")

            ini_path = os.path.join(tmp, "module.ini")
            with open(ini_path, "w", encoding="utf-8") as fh:
                fh.write(f"module_name = Demo\n{MODULE_INI_BEGIN}\n")
            with self.assertRaises(PatchError):
                ModuleIniFile(ini_path).set_managed_block({"a": 1})

            with open(ini_path, "w", encoding="utf-8") as fh:
                fh.write(f"module_name = Demo\n{MODULE_INI_END}\n{MODULE_INI_BEGIN}\n")
            with self.assertRaises(PatchError):
                ModuleIniFile(ini_path).set_managed_block({"a": 1})

            with open(ini_path, "w", encoding="utf-8") as fh:
                fh.write("module_name = Demo\n")
            with open(os.path.join(tmp, "lua", "main.lua"), "w", encoding="utf-8") as fh:
                fh.write("-- === wse2_inv_patch begin:demo_mod ===\nlocal x = 1\n")
            adapter = TestRunnerLifecycle()._build_adapter(fake_core)
            with self.assertRaises(PatchError):
                inject(adapter, tmp)

    def test_skills_patch_desc_preserves_trailing_space(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp, crlf=False)
            sk_path = os.path.join(tmp, "skills.txt")
            with open(sk_path, "w", encoding="latin-1") as fh:
                fh.write("1\nskl_inventory_management Inventory_Management 0 10 Old_desc. \n")
            sk = SkillsFile(sk_path)
            sk.patch_desc("skl_inventory_management", "New desc.")
            self.assertEqual(
                sk.lines[1],
                "skl_inventory_management Inventory_Management 0 10 New_desc. ",
            )

    def test_syms_not_mutated_on_validation_failure(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp)
            ctx = PatchContext(tmp)

            orig_q = list(ctx.syms.quick_string_names)
            with self.assertRaises(ValueError):
                ctx.ensure_quick_string("qstr_bad\tid", "text")
            with self.assertRaises(ValueError):
                ctx.ensure_quick_string("qstr_ok", "bad\ntext")
            self.assertEqual(ctx.syms.quick_string_names, orig_q)
            self.assertNotIn("qstr_bad\tid", ctx.syms.quick_strings)

            orig_s = list(ctx.syms.string_names)
            with self.assertRaises(PatchError):
                ctx.ensure_string("str_bad_cns", "Valid EN", "无空格")
            self.assertEqual(ctx.syms.string_names, orig_s)
            self.assertNotIn("str_bad_cns", ctx.syms.strings)

            orig_sc = list(ctx.syms.script_names)
            with self.assertRaises(BytecodeValidationError):
                ctx.ensure_script("bad_script", [(OP_WSE_INV_LUA_CALL, qstr(0))])
            self.assertEqual(ctx.syms.script_names, orig_sc)
            self.assertNotIn("bad_script", ctx.syms.scripts)

    def test_path_validation_and_menus_leftover_and_cli_errors(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            _make_minimal_mod(tmp)
            ctx = PatchContext(tmp)
            for bad in ("../outside.csv", "C:\\temp\\x.csv", "/abs/x.csv"):
                with self.assertRaises(PatchError):
                    ctx.get_csv(bad)

            # MenusFile rejects leftover tokens
            menus_path = os.path.join(tmp, "menus.txt")
            with open(menus_path, "ab") as fh:
                fh.write(b"EXTRA_TOKEN\r\n")
            with self.assertRaises(PatchError):
                MenusFile(menus_path).verify_roundtrip()

            # find_closing_try helper
            ops = [(TRY_BEGIN,), (ASSIGN, reg(0), 1), (TRY_END,)]
            self.assertEqual(find_closing_try(ops, 0), 2)

            # run_cli catches corrupt JSON manifest cleanly without traceback
            os.makedirs(os.path.join(tmp, BACKUP_DIRNAME), exist_ok=True)
            with open(os.path.join(tmp, BACKUP_DIRNAME, "manifest.json"), "w", encoding="utf-8") as fh:
                fh.write("{bad json")
            adapter = PatchAdapter(name="demo", patch_txt=lambda _c: None)
            err_buf = io.StringIO()
            with redirect_stderr(err_buf):
                rc = run_cli(adapter, ["status", tmp])
            self.assertEqual(rc, 1)
            self.assertIn("ERROR:", err_buf.getvalue())

    def test_strict_crlf_vs_lf_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as fake_core:
            _make_minimal_mod(tmp, with_main_lua=True, crlf=False)
            with open(os.path.join(fake_core, "init.lua"), "w", encoding="utf-8") as fh:
                fh.write("return {}\n")
            # LF main.lua with one stray CRLF line should still be detected as LF.
            main_lua = os.path.join(tmp, "lua", "main.lua")
            with open(main_lua, "wb") as fh:
                fh.write(b"local a = 1\nlocal b = 2\nlocal c = 3\r\nlocal d = 4\nlocal e = 5\n")
            adapter = TestRunnerLifecycle()._build_adapter(fake_core)
            inject(adapter, tmp)
            patched = _read_bytes(main_lua)
            # Appended block must use LF, not CRLF.
            tail = patched.split(b"local e = 5\n", 1)[1]
            self.assertNotIn(b"\r\n", tail)


if __name__ == "__main__":
    unittest.main(verbosity=2)
