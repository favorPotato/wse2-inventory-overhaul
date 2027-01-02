"""Mod-agnostic Warband bytecode assembler, validators, fingerprint matchers, and lossless .txt/csv parsers."""

from __future__ import annotations

import os
from typing import Callable, Dict, List, Optional, Sequence, Tuple

from ._bytecode import (
    BLOCK_OPEN_OPS,
    emit_get_config,
    emit_is_locked,
    emit_lua_call,
    emit_lua_call_neg,
    emit_sentinel,
    emit_set_left_ordered_slots,
    emit_set_status_bar_text,
    emit_set_status_bar_tooltip,
    encode_ops,
    find_closing_try,
    parse_ops,
    validate_ops,
)
from ._cns import validate_cns_spacing
from ._files import (
    ConversationFile,
    CsvFile,
    DialogEntry,
    FactionsFile,
    ItemsFile,
    MenuEntry,
    MenuOption,
    MenusFile,
    ModuleIniFile,
    PartiesFile,
    PresentationEntry,
    PresentationsFile,
    QuickStringsFile,
    ScenesFile,
    ScriptsFile,
    SimpleTriggersFile,
    SkillsFile,
    StringsFile,
    SymbolTable,
    TextFileBase,
    TriggersFile,
    TroopsFile,
    VariablesFile,
    detect_newline,
    extract_scene_chest_exceptions,
    norm_rel_path,
    parse_scene_chest_troops,
)
from ._matchers import (
    extract_unique_local,
    find_unique,
    find_unique_dialog,
    find_unique_menu_option,
    find_unique_op_index,
    find_unique_simple_trigger,
    find_unique_trigger,
)
from ._opcodes import (
    ASSIGN,
    BytecodeValidationError,
    CALL_SCRIPT,
    CHANGE_SCREEN_EQUIP_OTHER,
    CHANGE_SCREEN_INVENTORY_CHEST,
    CHANGE_SCREEN_LOOT,
    CHANGE_SCREEN_TRADE,
    DISPLAY_MESSAGE,
    ELSE_TRY,
    EQ,
    FACTION_GET_SLOT,
    FACTION_SET_SLOT,
    FAILABLE_OPS,
    FingerprintError,
    GE,
    GT,
    IS_BETWEEN,
    ITEM_GET_ABUNDANCE,
    ITEM_GET_ACCURACY,
    ITEM_GET_BODY_ARMOR,
    ITEM_GET_DIFFICULTY,
    ITEM_GET_FOOD_QUALITY,
    ITEM_GET_HEAD_ARMOR,
    ITEM_GET_HIT_POINTS,
    ITEM_GET_HORSE_CHARGE_DAMAGE,
    ITEM_GET_HORSE_MANEUVER,
    ITEM_GET_HORSE_SCALE,
    ITEM_GET_HORSE_SPEED,
    ITEM_GET_LEG_ARMOR,
    ITEM_GET_MAX_AMMO,
    ITEM_GET_MISSILE_SPEED,
    ITEM_GET_SHIELD_HEIGHT,
    ITEM_GET_SLOT,
    ITEM_GET_SPEED_RATING,
    ITEM_GET_SWING_DAMAGE,
    ITEM_GET_SWING_DAMAGE_TYPE,
    ITEM_GET_THRUST_DAMAGE,
    ITEM_GET_THRUST_DAMAGE_TYPE,
    ITEM_GET_TYPE,
    ITEM_GET_VALUE,
    ITEM_GET_WEAPON_LENGTH,
    ITEM_GET_WEIGHT,
    ITEM_HAS_CAPABILITY,
    ITEM_HAS_FACTION,
    ITEM_HAS_MODIFIER,
    ITEM_HAS_PROPERTY,
    ITEM_SET_SLOT,
    ITEM_SLOT_EQ,
    ITEM_SLOT_GE,
    ITP_CONSUMABLE,
    ITP_FOOD,
    ITP_MERCHANDISE,
    JUMP_TO_MENU,
    KEY_CLICKED,
    KEY_IS_DOWN,
    LHS_OPS,
    MENU_FLAG_NONE,
    MODULE_INI_BEGIN,
    MODULE_INI_END,
    NEG,
    OP_ARITY,
    OP_MASK,
    OP_WSE_INV_LUA_CALL,
    Op,
    PARTY_GET_NUM_COMPANIONS,
    PARTY_GET_NUM_COMPANION_STACKS,
    PARTY_GET_NUM_PRISONERS,
    PARTY_GET_SLOT,
    PARTY_IS_ACTIVE,
    PARTY_SET_SLOT,
    PARTY_SLOT_EQ,
    PARTY_SLOT_GE,
    PARTY_STACK_GET_NUM_WOUNDED,
    PARTY_STACK_GET_SIZE,
    PARTY_STACK_GET_TROOP_ID,
    PLAYER_HAS_ITEM,
    PRESENTATION_SET_DURATION,
    PatchError,
    QUEST_GET_SLOT,
    RESET_ITEM_PROBABILITIES,
    SENTINEL,
    SET_FIXED_POINT_MULTIPLIER,
    SET_INVENTORY_LEFT_TITLE,
    SET_INVENTORY_STATUS_BAR_TEXT,
    SET_ITEM_PROBABILITY_IN_MERCHANDISE,
    SET_RESULT_STRING,
    SET_TRIGGER_RESULT,
    START_PRESENTATION,
    STORE_ADD,
    STORE_CHARACTER_LEVEL,
    STORE_DIV,
    STORE_FACTION_OF_PARTY,
    STORE_FREE_INVENTORY_CAPACITY,
    STORE_ITEM_KIND_COUNT,
    STORE_ITEM_VALUE,
    STORE_MOD,
    STORE_MUL,
    STORE_RANDOM_IN_RANGE,
    STORE_SCRIPT_PARAM,
    STORE_SCRIPT_PARAM_1,
    STORE_SCRIPT_PARAM_2,
    STORE_SKILL_LEVEL,
    STORE_SUB,
    STORE_TROOP_GOLD,
    STR_CLEAR,
    STR_STORE_ITEM_NAME,
    STR_STORE_PARTY_NAME,
    STR_STORE_STRING,
    STR_STORE_TROOP_NAME,
    TAG_FACTION,
    TAG_GLOBAL,
    TAG_ITEM,
    TAG_LOCAL,
    TAG_MENU,
    TAG_MESH,
    TAG_MISSION_TEMPLATE,
    TAG_PARTICLE_SYS,
    TAG_PARTY,
    TAG_PARTY_TEMPLATE,
    TAG_POS,
    TAG_PRESENTATION,
    TAG_QSTR,
    TAG_QUEST,
    TAG_QUICK_STRING,
    TAG_REG,
    TAG_SCENE,
    TAG_SCENE_PROP,
    TAG_SCRIPT,
    TAG_SHIFT,
    TAG_SKILL,
    TAG_SOUND,
    TAG_SREG,
    TAG_STRING,
    TAG_TROOP,
    THIS_OR_NEXT,
    TROOP_ADD_GOLD,
    TROOP_ADD_ITEM,
    TROOP_ADD_ITEMS,
    TROOP_ADD_MERCHANDISE,
    TROOP_ADD_MERCHANDISE_WITH_FACTION,
    TROOP_CLEAR_INVENTORY,
    TROOP_COPY_INVENTORY,
    TROOP_ENSURE_INVENTORY_SPACE,
    TROOP_EQUIP_ITEMS,
    TROOP_FIND_ITEM_SLOT,
    TROOP_GET_INVENTORY_CAPACITY,
    TROOP_GET_INVENTORY_SLOT,
    TROOP_GET_INVENTORY_SLOT_MODIFIER,
    TROOP_GET_SLOT,
    TROOP_HAS_ITEM_EQUIPPED,
    TROOP_INVENTORY_SLOT_ADD_QUANTITY,
    TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT,
    TROOP_INVENTORY_SLOT_GET_ITEM_MAX_AMOUNT,
    TROOP_INVENTORY_SLOT_GET_QUANTITY,
    TROOP_INVENTORY_SLOT_SET_ITEM_AMOUNT,
    TROOP_INVENTORY_SLOT_SET_QUANTITY,
    TROOP_IS_HERO,
    TROOP_IS_MOUNTED,
    TROOP_IS_WOUNDED,
    TROOP_LOOT_TROOP,
    TROOP_MOVE_SLOT_ITEM,
    TROOP_REMOVE_GOLD,
    TROOP_REMOVE_ITEM,
    TROOP_REMOVE_ITEMS,
    TROOP_SET_INVENTORY_SLOT,
    TROOP_SET_INVENTORY_SLOT_MODIFIER,
    TROOP_SET_SLOT,
    TROOP_SLOT_EQ,
    TROOP_SLOT_GE,
    TROOP_SORT_INVENTORY,
    TRY_BEGIN,
    TRY_END,
    TRY_FOR_AGENTS,
    TRY_FOR_PARTIES,
    TRY_FOR_RANGE,
    TRY_FOR_RANGE_BACKWARDS,
    VAL_ADD,
    VAL_CLAMP,
    VAL_DIV,
    VAL_MASK,
    VAL_MAX,
    VAL_MIN,
    VAL_MOD,
    VAL_MUL,
    VAL_SUB,
    WSE_INV_GET_CONFIG,
    WSE_INV_IS_ITEM_LOCKED,
    WSE_INV_LUA_CALL,
    WSE_INV_SET_LEFT_ORDERED_SLOTS,
    WSE_INV_SET_STATUS_BAR_TOOLTIP,
    decode_tag,
    fac,
    g,
    itm,
    l,
    make_tag,
    mnu,
    p,
    pos,
    prsnt,
    pt,
    qstr,
    reg,
    sc,
    skl,
    sreg,
    str_,
    tag_value,
    trp,
)


class PatchContext:
    """In-memory patching session over a Warband module directory."""

    def __init__(self, mod_dir: str, *, dry_run: bool = False) -> None:
        _ = dry_run
        self.mod_dir = mod_dir

        self._file_objs: Dict[str, TextFileBase] = {}
        self.scripts = self._load_opt("scripts.txt", ScriptsFile)
        self.triggers = self._load_opt("triggers.txt", TriggersFile)
        self.simple_triggers = self._load_opt("simple_triggers.txt", SimpleTriggersFile)
        self.menus = self._load_opt("menus.txt", MenusFile)
        self.presentations = self._load_opt("presentations.txt", PresentationsFile)
        self.conversation = self._load_opt("conversation.txt", ConversationFile)
        self.strings = self._load_opt("strings.txt", StringsFile)
        self.quick_strings = self._load_opt("quick_strings.txt", QuickStringsFile)
        self.skills = self._load_opt("skills.txt", SkillsFile)
        self.items = self._load_opt("item_kinds1.txt", ItemsFile)
        self.troops = self._load_opt("troops.txt", TroopsFile)
        self.parties = self._load_opt("parties.txt", PartiesFile)
        self.factions = self._load_opt("factions.txt", FactionsFile)
        self.variables = self._load_opt("variables.txt", VariablesFile)
        self.scenes = self._load_opt("scenes.txt", ScenesFile)
        self.module_ini = self._load_opt("module.ini", ModuleIniFile)

        self.syms = SymbolTable(mod_dir, _preloaded=self._file_objs)

        self.csv_files: Dict[str, CsvFile] = {}
        self.stats: Dict[str, int] = {
            "scripts_patched": 0,
            "scripts_added": 0,
            "strings_added": 0,
            "quick_strings_added": 0,
            "triggers_patched": 0,
            "simple_triggers_patched": 0,
            "menus_patched": 0,
            "presentations_patched": 0,
            "dialogs_patched": 0,
            "skills_patched": 0,
        }

    def _load_opt(self, rel: str, cls):
        path = os.path.join(self.mod_dir, rel)
        if not os.path.exists(path):
            return None
        obj = cls(path)
        self._file_objs[rel] = obj
        return obj

    def get_csv(self, rel_path: str) -> Optional[CsvFile]:
        norm = norm_rel_path(rel_path, allow_leading_slash=False)
        if norm in self.csv_files:
            return self.csv_files[norm]
        full = os.path.join(self.mod_dir, norm)
        if not os.path.exists(full):
            return None
        obj = CsvFile(full)
        self.csv_files[norm] = obj
        self._file_objs[norm] = obj
        return obj

    def _require(self, obj, name: str):
        if obj is None:
            raise PatchError(f"Required module file missing: {name}")
        return obj

    def ensure_quick_string(self, qstr_id: str, text: str) -> int:
        """Append or update a `quick_strings.txt` entry without touching `strings.txt` or CSVs."""
        qs = self._require(self.quick_strings, "quick_strings.txt")
        idx, appended = qs.ensure(qstr_id, text)
        idx_for_syms = self.syms.register_quick_string(qstr_id)
        if idx != idx_for_syms:
            raise PatchError(f"quick_string index drift for {qstr_id}: {idx} != {idx_for_syms}")
        if appended:
            self.stats["quick_strings_added"] += 1
        return idx

    def ensure_string(
        self,
        name: str,
        en_text: str,
        cns_text: Optional[str] = None,
        *,
        cns_csv_rel: str = "languages/cns/game_strings.csv",
    ) -> int:
        st = self._require(self.strings, "strings.txt")
        csv_obj = None
        if cns_text is not None:
            validate_cns_spacing(cns_text, key=name)
            csv_obj = self.get_csv(cns_csv_rel)
        idx, appended = st.ensure(name, en_text)
        idx_for_syms = self.syms.register_string(name)
        if idx != idx_for_syms:
            raise PatchError(f"string index drift for {name}: {idx} != {idx_for_syms}")
        if appended:
            self.stats["strings_added"] += 1
        if cns_text is not None and csv_obj is not None:
            csv_obj.ensure(name, cns_text)
        return idx

    def ensure_script(self, name: str, ops: Sequence[Op], *, is_cf: Optional[bool] = None) -> int:
        sf = self._require(self.scripts, "scripts.txt")
        if not name or any(c.isspace() or ord(c) < 32 or ord(c) == 127 for c in name):
            raise ValueError(f"script name must not be empty or contain whitespace/control chars: {name!r}")
        cf = name.startswith("cf_") if is_cf is None else is_cf
        validate_ops(ops, is_cf=cf, label=f"script:{name}", syms=self.syms)
        idx, appended = sf.ensure(name, ops)
        idx_for_syms = self.syms.register_script(name)
        if idx != idx_for_syms:
            raise PatchError(f"script index drift for {name}: {idx} != {idx_for_syms}")
        self.stats["scripts_added" if appended else "scripts_patched"] += 1
        return idx

    def patch_script(self, name: str, fn: Callable[[List[Op]], List[Op]]) -> int:
        sf = self._require(self.scripts, "scripts.txt")
        idx, hdr, ops = sf.get_ops(name)
        new_ops = fn(list(ops))
        validate_ops(new_ops, is_cf=name.startswith("cf_"), label=f"script:{name}", syms=self.syms)
        sf.set_ops(name, new_ops, hdr=hdr)
        self.stats["scripts_patched"] += 1
        return idx

    def patch_trigger(
        self,
        idx: int,
        fn: Callable[[str, List[Op], List[Op]], Tuple[str, List[Op], List[Op]]],
    ) -> None:
        tf = self._require(self.triggers, "triggers.txt")
        timing, cond, cons = tf.get(idx)
        new_timing, new_cond, new_cons = fn(timing, list(cond), list(cons))
        validate_ops(new_cond, is_cf=True, label=f"trigger[{idx}].cond", syms=self.syms)
        validate_ops(new_cons, is_cf=False, label=f"trigger[{idx}].cons", syms=self.syms)
        tf.set(idx, new_timing, new_cond, new_cons)
        self.stats["triggers_patched"] += 1

    def patch_simple_trigger(self, idx: int, fn: Callable[[str, List[Op]], Tuple[str, List[Op]]]) -> None:
        stf = self._require(self.simple_triggers, "simple_triggers.txt")
        iv, ops = stf.get(idx)
        new_iv, new_ops = fn(iv, list(ops))
        validate_ops(new_ops, is_cf=False, label=f"simple_trigger[{idx}]", syms=self.syms)
        stf.set(idx, new_iv, new_ops)
        self.stats["simple_triggers_patched"] += 1

    def patch_menu(self, name: str, fn: Callable[[MenuEntry], MenuEntry]) -> None:
        mf = self._require(self.menus, "menus.txt")
        entry = mf.get(name)
        new_entry = fn(entry)
        validate_ops(new_entry.init_ops, is_cf=False, label=f"menu:{name}.init", syms=self.syms)
        for opt in new_entry.options:
            validate_ops(opt.cond, is_cf=True, label=f"menu:{name}.{opt.name}.cond", syms=self.syms)
            validate_ops(opt.cons, is_cf=False, label=f"menu:{name}.{opt.name}.cons", syms=self.syms)
        mf.set(new_entry)
        self.stats["menus_patched"] += 1

    def patch_presentation(self, name: str, fn: Callable[[PresentationEntry], PresentationEntry]) -> None:
        pf = self._require(self.presentations, "presentations.txt")
        entry = pf.get(name)
        new_entry = fn(entry)
        for t_idx, (_, ops) in enumerate(new_entry.triggers):
            validate_ops(ops, is_cf=False, label=f"prsnt:{name}.trg[{t_idx}]", syms=self.syms)
        pf.set(new_entry)
        self.stats["presentations_patched"] += 1

    def patch_dialog(
        self,
        entry: DialogEntry,
        fn: Callable[[DialogEntry], DialogEntry],
    ) -> None:
        cf = self._require(self.conversation, "conversation.txt")
        new_entry = fn(entry)
        validate_ops(new_entry.cond, is_cf=True, label=f"dlg[{entry.index}]:{entry.dialog_id}.cond", syms=self.syms)
        validate_ops(new_entry.cons, is_cf=False, label=f"dlg[{entry.index}]:{entry.dialog_id}.cons", syms=self.syms)
        cf.set(new_entry)
        self.stats["dialogs_patched"] += 1

    def patch_skill_desc(
        self,
        skill_id: str,
        en_desc: str,
        cns_desc: Optional[str] = None,
        *,
        cns_csv_rel: str = "languages/cns/skills.csv",
    ) -> None:
        sk = self._require(self.skills, "skills.txt")
        csv_obj = None
        if cns_desc is not None:
            desc_key = f"{skill_id}_desc"
            validate_cns_spacing(cns_desc, key=desc_key)
            csv_obj = self.get_csv(cns_csv_rel)
        sk.patch_desc(skill_id, en_desc)
        if cns_desc is not None and csv_obj is not None:
            csv_obj.ensure(f"{skill_id}_desc", cns_desc)
        self.stats["skills_patched"] += 1

    def set_module_ini_block(self, kv_dict: Dict[str, int]) -> None:
        ini = self._require(self.module_ini, "module.ini")
        ini.set_managed_block(kv_dict)

    def dirty_files(self) -> Dict[str, bytes]:
        """Return `{rel_path: new_bytes}` for every modified file in this session."""
        return {rel: obj.render_bytes() for rel, obj in self._file_objs.items() if obj.dirty}

    def verify_all_read_only(self) -> Dict[str, str]:
        """Validate lossless parsing and byte-identical roundtrip for all loaded files."""
        results: Dict[str, str] = {}
        for rel, fobj in sorted(self._file_objs.items()):
            fobj.verify_roundtrip()
            strict_crlf = (
                fobj.newline == "\r\n"
                and b"\n" not in fobj.original_bytes.replace(b"\r\n", b"")
            )
            results[rel] = (
                f"OK ({len(fobj.original_bytes)} bytes, "
                f"CRLF={strict_crlf}, BOM={fobj.has_bom})"
            )
        return results
