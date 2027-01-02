"""Mod-agnostic Warband opcode constants, operand tag helpers, and exception types."""

from __future__ import annotations

from typing import Dict, Tuple

# ---------------------------------------------------------------------------
# Managed block constants & sentinel
# ---------------------------------------------------------------------------

MODULE_INI_BEGIN = "# === wse2_inv_patch begin ==="
MODULE_INI_END = "# === wse2_inv_patch end ==="
SENTINEL = 20261227

# ---------------------------------------------------------------------------
# Opcode modifier flags & operand tags
# ---------------------------------------------------------------------------

NEG = 0x80000000
THIS_OR_NEXT = 0x40000000
OP_MASK = 0x3FFFFFFF

TAG_SHIFT = 56
VAL_MASK = 0x00FFFFFFFFFFFFFF

TAG_SREG = 0
TAG_REG = 1
TAG_GLOBAL = 2
TAG_STRING = 3
TAG_ITEM = 4
TAG_TROOP = 5
TAG_FACTION = 6
TAG_QUEST = 7
TAG_PARTY_TEMPLATE = 8
TAG_PARTY = 9
TAG_SCENE = 10
TAG_MISSION_TEMPLATE = 11
TAG_MENU = 12
TAG_SCRIPT = 13
TAG_PARTICLE_SYS = 14
TAG_SCENE_PROP = 15
TAG_SOUND = 16
TAG_LOCAL = 17
TAG_POS = 18
TAG_SKILL = 19
TAG_MESH = 20
TAG_PRESENTATION = 21
TAG_QSTR = 22
TAG_QUICK_STRING = TAG_QSTR

MENU_FLAG_NONE = 0


def make_tag(tag_id: int, index: int) -> int:
    if index < 0:
        raise ValueError(f"Negative operand index {index} for tag {tag_id}")
    return (tag_id << TAG_SHIFT) | index


def reg(n: int) -> int:
    return make_tag(TAG_REG, n)


def sreg(n: int) -> int:
    if not (0 <= n < 128):
        raise ValueError(f"String register index {n} out of range 0..127")
    return make_tag(TAG_SREG, n)


def pos(n: int) -> int:
    return make_tag(TAG_POS, n)


def g(idx: int) -> int:
    return make_tag(TAG_GLOBAL, idx)


def l(idx: int) -> int:
    return make_tag(TAG_LOCAL, idx)


def str_(idx: int) -> int:
    return make_tag(TAG_STRING, idx)


def qstr(idx: int) -> int:
    return make_tag(TAG_QSTR, idx)


def itm(idx: int) -> int:
    return make_tag(TAG_ITEM, idx)


def trp(idx: int) -> int:
    return make_tag(TAG_TROOP, idx)


def fac(idx: int) -> int:
    return make_tag(TAG_FACTION, idx)


def pt(idx: int) -> int:
    return make_tag(TAG_PARTY_TEMPLATE, idx)


def p(idx: int) -> int:
    return make_tag(TAG_PARTY, idx)


def mnu(idx: int) -> int:
    return make_tag(TAG_MENU, idx)


def sc(idx: int) -> int:
    return make_tag(TAG_SCRIPT, idx)


def skl(idx: int) -> int:
    return make_tag(TAG_SKILL, idx)


def prsnt(idx: int) -> int:
    return make_tag(TAG_PRESENTATION, idx)


def decode_tag(val: int) -> Tuple[int, int]:
    """Return (tag_id, index). Plain or negative integers return (0, val)."""
    if val < 0:
        return 0, val
    return val >> TAG_SHIFT, val & VAL_MASK


def tag_value(val: int) -> int:
    return val & VAL_MASK if val >= 0 else val


# ---------------------------------------------------------------------------
# Standard Warband & wse2-inventory-overhaul opcode constants
# ---------------------------------------------------------------------------

CALL_SCRIPT = 1
TRY_END = 3
TRY_BEGIN = 4
ELSE_TRY = 5
TRY_FOR_RANGE = 6
TRY_FOR_RANGE_BACKWARDS = 7
TRY_FOR_PARTIES = 11
TRY_FOR_AGENTS = 12
STORE_SCRIPT_PARAM_1 = 21
STORE_SCRIPT_PARAM_2 = 22
STORE_SCRIPT_PARAM = 23

GE = 30
EQ = 31
GT = 32
IS_BETWEEN = 33
SET_RESULT_STRING = 60
KEY_IS_DOWN = 70
KEY_CLICKED = 71

PARTY_IS_ACTIVE = 132
PLAYER_HAS_ITEM = 150
TROOP_HAS_ITEM_EQUIPPED = 151
TROOP_IS_MOUNTED = 152

TROOP_SET_SLOT = 500
PARTY_SET_SLOT = 501
FACTION_SET_SLOT = 502
ITEM_SET_SLOT = 507
TROOP_GET_SLOT = 520
PARTY_GET_SLOT = 521
FACTION_GET_SLOT = 522
QUEST_GET_SLOT = 526
ITEM_GET_SLOT = 527
TROOP_SLOT_EQ = 540
PARTY_SLOT_EQ = 541
ITEM_SLOT_EQ = 547
TROOP_SLOT_GE = 560
PARTY_SLOT_GE = 561
ITEM_SLOT_GE = 567

START_PRESENTATION = 900
PRESENTATION_SET_DURATION = 902
DISPLAY_MESSAGE = 1106
RESET_ITEM_PROBABILITIES = 1492
SET_ITEM_PROBABILITY_IN_MERCHANDISE = 1493

TROOP_IS_HERO = 1507
TROOP_IS_WOUNDED = 1508
TROOP_ENSURE_INVENTORY_SPACE = 1510
TROOP_SORT_INVENTORY = 1511
TROOP_ADD_MERCHANDISE = 1512
TROOP_ADD_MERCHANDISE_WITH_FACTION = 1513
TROOP_ADD_GOLD = 1528
TROOP_REMOVE_GOLD = 1529
TROOP_ADD_ITEM = 1530
TROOP_REMOVE_ITEM = 1531
TROOP_CLEAR_INVENTORY = 1532
TROOP_EQUIP_ITEMS = 1533
TROOP_INVENTORY_SLOT_SET_ITEM_AMOUNT = 1534
TROOP_ADD_ITEMS = 1535
TROOP_REMOVE_ITEMS = 1536
TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT = 1537
TROOP_INVENTORY_SLOT_GET_ITEM_MAX_AMOUNT = 1538
TROOP_LOOT_TROOP = 1539
TROOP_GET_INVENTORY_CAPACITY = 1540
TROOP_GET_INVENTORY_SLOT = 1541
TROOP_GET_INVENTORY_SLOT_MODIFIER = 1542
TROOP_SET_INVENTORY_SLOT = 1543
TROOP_SET_INVENTORY_SLOT_MODIFIER = 1544
ITEM_GET_TYPE = 1570

PARTY_GET_NUM_COMPANIONS = 1601
PARTY_GET_NUM_PRISONERS = 1602
PARTY_GET_NUM_COMPANION_STACKS = 1650
PARTY_STACK_GET_TROOP_ID = 1652
PARTY_STACK_GET_SIZE = 1653
PARTY_STACK_GET_NUM_WOUNDED = 1654

CHANGE_SCREEN_LOOT = 2041
CHANGE_SCREEN_TRADE = 2042
CHANGE_SCREEN_EQUIP_OTHER = 2043
JUMP_TO_MENU = 2060
SET_TRIGGER_RESULT = 2075

VAL_ADD = 2105
VAL_SUB = 2106
VAL_MUL = 2107
VAL_DIV = 2108
VAL_MOD = 2109
VAL_MIN = 2110
VAL_MAX = 2111
VAL_CLAMP = 2112
STORE_MOD = 2119
STORE_ADD = 2120
STORE_SUB = 2121
STORE_MUL = 2122
STORE_DIV = 2123
SET_FIXED_POINT_MULTIPLIER = 2124
ASSIGN = 2133
STORE_RANDOM_IN_RANGE = 2136
STORE_TROOP_GOLD = 2149
STORE_ITEM_KIND_COUNT = 2165
STORE_FREE_INVENTORY_CAPACITY = 2167
STORE_SKILL_LEVEL = 2170
STORE_CHARACTER_LEVEL = 2171
STORE_FACTION_OF_PARTY = 2204
STORE_ITEM_VALUE = 2230

STR_CLEAR = 2319
STR_STORE_STRING = 2320
STR_STORE_TROOP_NAME = 2322
STR_STORE_ITEM_NAME = 2325
STR_STORE_PARTY_NAME = 2330

ITEM_GET_WEIGHT = 2700
ITEM_GET_VALUE = 2701
ITEM_GET_DIFFICULTY = 2702
ITEM_GET_HEAD_ARMOR = 2703
ITEM_GET_BODY_ARMOR = 2704
ITEM_GET_LEG_ARMOR = 2705
ITEM_GET_HIT_POINTS = 2706
ITEM_GET_WEAPON_LENGTH = 2707
ITEM_GET_SPEED_RATING = 2708
ITEM_GET_MISSILE_SPEED = 2709
ITEM_GET_MAX_AMMO = 2710
ITEM_GET_ACCURACY = 2711
ITEM_GET_SHIELD_HEIGHT = 2712
ITEM_GET_HORSE_SCALE = 2713
ITEM_GET_HORSE_SPEED = 2714
ITEM_GET_HORSE_MANEUVER = 2715
ITEM_GET_FOOD_QUALITY = 2716
ITEM_GET_ABUNDANCE = 2717
ITEM_GET_THRUST_DAMAGE = 2718
ITEM_GET_THRUST_DAMAGE_TYPE = 2719
ITEM_GET_SWING_DAMAGE = 2720
ITEM_GET_SWING_DAMAGE_TYPE = 2721
ITEM_GET_HORSE_CHARGE_DAMAGE = 2722
ITEM_HAS_PROPERTY = 2723
ITEM_HAS_CAPABILITY = 2724
ITEM_HAS_MODIFIER = 2725
ITEM_HAS_FACTION = 2726

# wse2-inventory-overhaul opcodes (docs/modding-api.md Section 4).
TROOP_INVENTORY_SLOT_GET_QUANTITY = 4000     # (dst, troop_id, slot_no) [LHS]
TROOP_INVENTORY_SLOT_SET_QUANTITY = 4001     # (troop_id, slot_no, quantity)
TROOP_INVENTORY_SLOT_ADD_QUANTITY = 4002     # (troop_id, slot_no, delta_qty) -> reg0
TROOP_MOVE_SLOT_ITEM = 4003                  # (src_trp, src_slot, dst_trp, dst_slot, move_qty) -> reg0
TROOP_COPY_INVENTORY = 4004                  # (dst_trp, src_trp, mode) 0=repl+compact, 1=append, 2=repl+equip
TROOP_FIND_ITEM_SLOT = 4005                  # (dst, troop_id, item_id, imod, [start_slot]) [LHS]
CHANGE_SCREEN_INVENTORY_CHEST = 4006         # (chest_troop_id)
SET_INVENTORY_STATUS_BAR_TEXT = 4007         # (left, [left_col], [right], [right_col], [center], [center_col])
SET_INVENTORY_LEFT_TITLE = 4008              # (string_id_or_sreg)
WSE_INV_GET_CONFIG = 4009                    # (dst, key_str_or_sreg, [default_val]) [LHS]
WSE_INV_IS_ITEM_LOCKED = 4010                # (dst, item_id, imod) [LHS]
WSE_INV_SET_LEFT_ORDERED_SLOTS = 4011        # ([enabled], [target_troop_id])
WSE_INV_SET_STATUS_BAR_TOOLTIP = 4012        # (sec1, [sec2], [sec3], [sec4])
OP_WSE_INV_LUA_CALL = 4013                   # (handler_name_str_or_sreg, [arg1], ..., [arg15]) [can_fail]
WSE_INV_LUA_CALL = OP_WSE_INV_LUA_CALL

ITP_MERCHANDISE = 0x00010000
ITP_FOOD = 0x00080000
ITP_CONSUMABLE = 0x02000000

FAILABLE_OPS = frozenset({
    GE, EQ, GT, IS_BETWEEN, KEY_IS_DOWN, KEY_CLICKED,
    34, 35, 36, 37, 38, 39, 40, 41, 42, 43,
    132, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159,
    200, 201, 202, 203, 204, 205, 206, 207, 208,
    540, 541, 542, 543, 544, 545, 546, 547, 548, 549,
    560, 561, 562, 563, 564, 565, 566, 567, 568, 569,
    1507, 1508, 1509,
    ITEM_HAS_PROPERTY, ITEM_HAS_CAPABILITY, ITEM_HAS_MODIFIER, ITEM_HAS_FACTION,
    OP_WSE_INV_LUA_CALL,
})

LHS_OPS = frozenset({
    STORE_SCRIPT_PARAM_1, STORE_SCRIPT_PARAM_2, STORE_SCRIPT_PARAM,
    TROOP_GET_SLOT, PARTY_GET_SLOT, FACTION_GET_SLOT, QUEST_GET_SLOT, ITEM_GET_SLOT,
    523, 524, 525, 528, 529,
    TROOP_INVENTORY_SLOT_GET_ITEM_AMOUNT, TROOP_INVENTORY_SLOT_GET_ITEM_MAX_AMOUNT,
    TROOP_GET_INVENTORY_CAPACITY, TROOP_GET_INVENTORY_SLOT, TROOP_GET_INVENTORY_SLOT_MODIFIER,
    ITEM_GET_TYPE,
    PARTY_GET_NUM_COMPANIONS, PARTY_GET_NUM_PRISONERS,
    PARTY_GET_NUM_COMPANION_STACKS, PARTY_STACK_GET_TROOP_ID,
    PARTY_STACK_GET_SIZE, PARTY_STACK_GET_NUM_WOUNDED,
    VAL_ADD, VAL_SUB, VAL_MUL, VAL_DIV, VAL_MOD, VAL_MIN, VAL_MAX, VAL_CLAMP,
    STORE_ADD, STORE_SUB, STORE_MUL, STORE_DIV, STORE_MOD,
    ASSIGN, STORE_RANDOM_IN_RANGE, STORE_TROOP_GOLD,
    STORE_ITEM_KIND_COUNT, STORE_FREE_INVENTORY_CAPACITY,
    STORE_SKILL_LEVEL, STORE_CHARACTER_LEVEL, STORE_FACTION_OF_PARTY, STORE_ITEM_VALUE,
    *range(2700, 2723),
    TROOP_INVENTORY_SLOT_GET_QUANTITY,
    TROOP_FIND_ITEM_SLOT,
    WSE_INV_GET_CONFIG,
    WSE_INV_IS_ITEM_LOCKED,
})

OP_ARITY: Dict[int, Tuple[int, int]] = {
    CALL_SCRIPT: (1, 16),
    TRY_END: (0, 0),
    TRY_BEGIN: (0, 0),
    ELSE_TRY: (0, 0),
    TRY_FOR_RANGE: (3, 3),
    TRY_FOR_RANGE_BACKWARDS: (3, 3),
    STORE_SCRIPT_PARAM_1: (1, 1),
    STORE_SCRIPT_PARAM_2: (1, 1),
    STORE_SCRIPT_PARAM: (2, 2),
    GE: (2, 2),
    EQ: (2, 2),
    GT: (2, 2),
    IS_BETWEEN: (3, 3),
    TROOP_SET_SLOT: (3, 3),
    PARTY_SET_SLOT: (3, 3),
    ITEM_SET_SLOT: (3, 3),
    TROOP_GET_SLOT: (3, 3),
    PARTY_GET_SLOT: (3, 3),
    QUEST_GET_SLOT: (3, 3),
    ITEM_GET_SLOT: (3, 3),
    TROOP_SLOT_EQ: (3, 3),
    PARTY_SLOT_EQ: (3, 3),
    ITEM_SLOT_EQ: (3, 3),
    TROOP_SLOT_GE: (3, 3),
    PARTY_SLOT_GE: (3, 3),
    ITEM_SLOT_GE: (3, 3),
    TROOP_INVENTORY_SLOT_GET_QUANTITY: (3, 3),
    TROOP_INVENTORY_SLOT_SET_QUANTITY: (3, 3),
    TROOP_INVENTORY_SLOT_ADD_QUANTITY: (3, 3),
    TROOP_MOVE_SLOT_ITEM: (5, 5),
    TROOP_COPY_INVENTORY: (3, 3),
    TROOP_FIND_ITEM_SLOT: (4, 5),
    CHANGE_SCREEN_INVENTORY_CHEST: (1, 1),
    SET_RESULT_STRING: (1, 1),
    SET_INVENTORY_STATUS_BAR_TEXT: (1, 6),
    SET_INVENTORY_LEFT_TITLE: (1, 1),
    WSE_INV_GET_CONFIG: (2, 3),
    WSE_INV_IS_ITEM_LOCKED: (3, 3),
    WSE_INV_SET_LEFT_ORDERED_SLOTS: (0, 2),
    WSE_INV_SET_STATUS_BAR_TOOLTIP: (1, 4),
    OP_WSE_INV_LUA_CALL: (1, 16),
    ITEM_HAS_PROPERTY: (2, 2),
    ITEM_GET_WEIGHT: (2, 2),
    ITEM_GET_VALUE: (2, 2),
    ITEM_GET_DIFFICULTY: (2, 2),
    ITEM_GET_BODY_ARMOR: (2, 2),
    ITEM_GET_MAX_AMMO: (2, 2),
    ITEM_GET_HORSE_SPEED: (2, 2),
    ITEM_GET_HORSE_MANEUVER: (2, 2),
    ITEM_GET_ABUNDANCE: (2, 2),
    ITEM_GET_HORSE_CHARGE_DAMAGE: (2, 2),
}

Op = Tuple[int, ...]


class PatchError(RuntimeError):
    """Raised when patching, verification, or restoring encounters a structural mismatch."""


class BytecodeValidationError(PatchError):
    """Raised when emitted or modified Warband bytecode violates safety rules."""


class FingerprintError(PatchError):
    """Raised when a strict fingerprint anchor fails to match exactly one candidate."""
