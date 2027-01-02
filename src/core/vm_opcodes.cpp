#include "core/vm_opcodes.hpp"
#include "core/common.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/dyn_hooks_internal.hpp"
#include "core/hook.hpp"
#include "core/inv_core_logic.hpp"
#include "core/lua_bridge.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <cmath>

namespace wse2inv {

namespace {

using ExecuteFn    = bool(*)(MbStatement*, int64_t*, int32_t, bool);
using ExecuteWseFn = bool(*)(MbStatement*, int64_t*, int64_t*, int32_t*, int32_t*, int32_t);

ExecuteFn    g_origExecute       = nullptr;
ExecuteWseFn g_origExecuteWse    = nullptr;
bool         g_executeWseHooked  = false;

int64_t ParseOp(MbStatement* stmt, int64_t* localVars, int32_t idx, int32_t& outType) {
    using Fn = int64_t(*)(MbStatement*, int64_t*, int32_t, int32_t&);
    if (idx < 0 || idx >= stmt->m_numOperands) {
        outType = 0;
        return 0;
    }
    return GamePtr<Fn>(rva::mbStatement_parseOperand)(stmt, localVars, idx, outType);
}

void ReturnOp(MbStatement* stmt, int64_t* localVars, int64_t value) {
    using Fn = void(*)(MbStatement*, int64_t*, const int64_t&);
    GamePtr<Fn>(rva::mbStatement_returnValue)(stmt, localVars, value);
}

const char* ResolveStringOperand(int32_t strId, int32_t opType) {
    using GetStrFn = const RglString*(*)(const void*, int32_t, int32_t);
    const auto* sm = GamePtr<const void*>(rva::g_stringManager);
    const RglString* s = GamePtr<GetStrFn>(rva::mbStringManager_getString)(sm, strId, opType);
    return s ? s->c_str() : "";
}

// ===========================================================================
// Pre-Dispatch for Vanilla Inventory Opcodes in mbStatement::execute (0x1cc850)
// ===========================================================================

bool IsInterceptedVanillaInvOpcode(uint32_t rawOpcode) {
    const uint32_t op = rawOpcode & 0x3FFFFFFFU;
    switch (op) {
        case 150:  // player_has_item
        case 151:  // troop_has_item_equipped
        case 152:  // troop_is_mounted
        case 1510: // troop_ensure_inventory_space
        case 1511: // troop_sort_inventory
        case 1512: // troop_add_merchandise
        case 1513: // troop_add_merchandise_with_faction
        case 1530: // troop_add_item
        case 1531: // troop_remove_item
        case 1532: // troop_clear_inventory
        case 1533: // troop_equip_items
        case 1534: // troop_inventory_slot_set_item_amount
        case 1535: // troop_add_items
        case 1536: // troop_remove_items
        case 1537: // troop_inventory_slot_get_item_amount
        case 1538: // troop_inventory_slot_get_item_max_amount
        case 1539: // troop_loot_troop
        case 1540: // troop_get_inventory_capacity
        case 1541: // troop_get_inventory_slot
        case 1542: // troop_get_inventory_slot_modifier
        case 1543: // troop_set_inventory_slot
        case 1544: // troop_set_inventory_slot_modifier
        case 2165: // store_item_kind_count
        case 2167: // store_free_inventory_capacity
            return true;
        default:
            return false;
    }
}

bool HookStatementExecute(MbStatement* stmt, int64_t* localVars, int32_t contextFlags, bool debug) {
    if (!stmt || !IsInterceptedVanillaInvOpcode(stmt->m_opcode)) {
        return g_origExecute(stmt, localVars, contextFlags, debug);
    }

    const uint32_t rawOp = stmt->m_opcode;
    const uint32_t op    = rawOp & 0x3FFFFFFFU;
    const bool isThisOrNext = (rawOp & 0x40000000U) != 0;
    const bool isNeg        = (rawOp & 0x80000000U) != 0;

    // Respect g_skipStatement (this_or_next short-circuiting) just like 0x1cc8fc
    auto* scriptErr = GamePtr<uint8_t*>(rva::g_scriptError);
    auto* skipStmt  = GamePtr<int32_t*>(rva::g_skipStatement);
    *scriptErr = 0;
    if (*skipStmt != 0) {
        if (!isThisOrNext) *skipStmt = 0;
        return true;
    }

    int32_t opTypes[6]{};
    int64_t vals[6]{};
    const int32_t nOps = std::min(stmt->m_numOperands, 6);
    for (int32_t i = 0; i < nOps; ++i) {
        vals[i] = ParseOp(stmt, localVars, i, opTypes[i]);
    }
    auto i32 = [&](int idx) -> int32_t { return static_cast<int32_t>(vals[idx]); };

    MbGame* game = GetGame();
    if (!game) return g_origExecute(stmt, localVars, contextFlags, debug);

    // Helper for conditional opcodes (150, 151, 152)
    auto finishCond = [&](bool cond) -> bool {
        if (isNeg) cond = !cond;
        if (isThisOrNext) {
            if (cond) *skipStmt = 1;
            return true;
        }
        return cond;
    };

    switch (op) {
        case 150: { // (player_has_item, <item_id>)
            const int32_t itemId = i32(0);
            bool has = false;
            if (itemId >= 0) {
                const int32_t pNo = game->playerTroopNo();
                const TroopDynInv* dyn = GetTroopDynInv(pNo);
                const MbTroop* pt = game->getTroopSafe(pNo);
                has = (dyn && dyn->countByItemId(itemId) > 0);
                if (!has && pt) {
                    for (int32_t s = 0; s < kNumEquipSlots; ++s) {
                        if (pt->equipment().m_items[s].m_itemKindNo == itemId) { has = true; break; }
                    }
                }
            }
            return finishCond(has);
        }

        case 151: { // (troop_has_item_equipped, <troop_id>, <item_id>)
            const MbTroop* t = game->getTroopSafe(i32(0));
            const int32_t itemId = i32(1);
            bool has = false;
            if (t && itemId >= 0) {
                for (int32_t s = 0; s < kNumEquipSlots; ++s) {
                    if (t->equipment().m_items[s].m_itemKindNo == itemId) { has = true; break; }
                }
            }
            return finishCond(has);
        }

        case 152: { // (troop_is_mounted, <troop_id>)
            const MbTroop* t = game->getTroopSafe(i32(0));
            const bool mounted = (t && t->equipment().m_items[8].isValid());
            return finishCond(mounted);
        }

        case 1510: { // (troop_ensure_inventory_space, <troop_id>, <value>) -> safe no-op in dynamic mode
            return true;
        }

        case 1511: { // (troop_sort_inventory, <troop_id>)
            if (TroopDynInv* dyn = GetTroopDynInv(i32(0))) {
                dyn->sortByValue(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
            }
            return true;
        }

        case 1512: { // (troop_add_merchandise, <troop_id>, <item_type>, <value>)
            using Fn = void(*)(MbGame*, int32_t, int32_t, int32_t, int32_t);
            GamePtr<Fn>(rva::mbGame_addMerchandiseToTroop)(game, i32(1), i32(2), i32(0), -1);
            return true;
        }

        case 1513: { // (troop_add_merchandise_with_faction, <troop_id>, <faction_id>, <item_type>, <value>)
            using Fn = void(*)(MbGame*, int32_t, int32_t, int32_t, int32_t);
            GamePtr<Fn>(rva::mbGame_addMerchandiseToTroop)(game, i32(2), i32(3), i32(0), i32(1));
            return true;
        }

        case 1530: { // (troop_add_item, <troop_id>, <item_id>, [modifier])
            const int32_t troopNo = i32(0);
            const int32_t itemId  = i32(1);
            const int32_t imod    = (stmt->m_numOperands >= 3) ? i32(2) : 0;
            if (troopNo == game->playerTroopNo()) {
                dyn_internal::AddItemToPlayerDynamic(game, itemId, imod);
            } else if (TroopDynInv* dyn = GetTroopDynInv(troopNo); dyn && GetItemKindSafe(itemId) != nullptr) {
                MbItem it{itemId, 0};
                CallItemInitializeFlags(&it);
                if (imod > 0 && imod < kImodMaxCount) CallItemSetModifier(&it, imod);
                const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
                const int32_t qty = (meta.isConsumable() && g_config.stack_consumables_by_unit && meta.maxAmmo > 0)
                                        ? meta.maxAmmo : 1;
                if (IsPreOpenOrderedNoMergeTroop(troopNo)) {
                    InsertOrderedDynInv(*dyn, it.m_itemKindNo, it.m_itemFlags, qty, -1,
                                        QueryEngineItemMeta, g_config.stack_consumables_by_unit);
                } else {
                    dyn->addItems(it.m_itemKindNo, it.m_itemFlags, qty, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
                }
            }
            return true;
        }

        case 1531: { // (troop_remove_item, <troop_id>, <item_id>) — does NOT write reg0
            const int32_t troopNo = i32(0);
            const int32_t itemId  = i32(1);
            int32_t dummyVal = 0;
            using Fn = int32_t(*)(MbGame*, int32_t, int32_t, int32_t, bool, int32_t&);
            const int32_t removed = GamePtr<Fn>(rva::mbGame_removeItemsFromTroop)(game, troopNo, itemId, 1, false, dummyVal);
            if (removed > 0 && troopNo == game->playerTroopNo()) {
                dyn_internal::DisplayPlayerItemMessage("ui_lost_item_value", itemId, 0, 0xFFFFFFFFU);
            }
            return true;
        }

        case 1532: { // (troop_clear_inventory, <troop_id>)
            if (TroopDynInv* dyn = GetTroopDynInv(i32(0))) {
                dyn->clear();
            }
            return true;
        }

        case 1533: { // (troop_equip_items, <troop_id>)
            if (MbTroop* t = game->getTroopSafe(i32(0))) {
                using Fn = void(*)(MbTroop*, int32_t, bool, bool);
                GamePtr<Fn>(rva::mbTroop_equipItems)(t, 0, false, false);
            }
            return true;
        }

        case 1534: { // (troop_inventory_slot_set_item_amount, <troop_id>, <slot_no>, <value>)
            const int32_t troopNo = i32(0);
            const int32_t slotNo  = i32(1);
            const int32_t amount  = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            if (!t || slotNo < 0) return true;
            if (slotNo < kNumEquipSlots) {
                MbItem& eq = t->equipment().m_items[slotNo];
                if (eq.isValid()) {
                    const MbItemKind* k = GetItemKindSafe(eq.m_itemKindNo);
                    if (k && (k->properties() & kItpConsumable) && g_config.stack_consumables_by_unit) {
                        eq.m_itemFlags &= 0xFF000000U;
                    } else {
                        CallItemSetAmmo(&eq, amount);
                    }
                }
            } else if (TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                const int32_t invIdx = slotNo - kNumEquipSlots;
                if (static_cast<size_t>(invIdx) < dyn->entries.size()) {
                    InvEntry& e = dyn->entries[static_cast<size_t>(invIdx)];
                    if (!e.isEmpty()) {
                        const MbItemKind* k = GetItemKindSafe(e.item_id);
                        if (k && (k->properties() & kItpConsumable) && g_config.stack_consumables_by_unit) {
                            // Spec 2.3: safe no-op, force byte0 = 0
                            e.item_flags &= 0xFF000000U;
                        } else {
                            MbItem tmp = e.toMbItem();
                            CallItemSetAmmo(&tmp, amount);
                            e.item_flags = tmp.m_itemFlags;
                        }
                    }
                }
            }
            return true;
        }

        case 1535: { // (troop_add_items, <troop_id>, <item_id>, <number>)
            const int32_t troopNo = i32(0);
            const int32_t itemId  = i32(1);
            const int32_t count   = i32(2);
            using Fn = int32_t(*)(MbGame*, int32_t, int32_t, int32_t);
            const int32_t added = GamePtr<Fn>(rva::mbGame_addItemsToTroop)(game, troopNo, itemId, count);
            if (added > 0 && troopNo == game->playerTroopNo()) {
                const ItemMeta meta = QueryEngineItemMeta(itemId, 0);
                const int32_t unitMult = (meta.isConsumable() && g_config.stack_consumables_by_unit && meta.maxAmmo > 0)
                                             ? meta.maxAmmo : 1;
                const int32_t displayCount = SaturatingMulI32(added, unitMult);
                dyn_internal::DisplayPlayerItemMessage("ui_got_number_value", itemId, displayCount, 0xFFFFFFFFU);
            }
            return true;
        }

        case 1536: { // (troop_remove_items, <troop_id>, <item_id>, <number>) -> writes total value to reg0
            const int32_t troopNo = i32(0);
            const int32_t itemId  = i32(1);
            const int32_t count   = i32(2);
            int32_t totalVal = 0;
            using Fn = int32_t(*)(MbGame*, int32_t, int32_t, int32_t, bool, int32_t&);
            const int32_t removed = GamePtr<Fn>(rva::mbGame_removeItemsFromTroop)(game, troopNo, itemId, count, false, totalVal);
            GamePtr<int64_t*>(rva::g_registers)[0] = totalVal;
            if (removed > 0 && troopNo == game->playerTroopNo()) {
                dyn_internal::DisplayPlayerItemMessage("ui_lost_number_value", itemId, removed, 0xFFFFFFFFU);
            }
            return true;
        }

        case 1537: { // (troop_inventory_slot_get_item_amount, <destination>, <troop_id>, <slot_no>)
            const int32_t troopNo = i32(1);
            const int32_t slotNo  = i32(2);
            MbItem it{-1, 0};
            if (MbTroop* t = game->getTroopSafe(troopNo); t && slotNo >= 0) {
                if (slotNo < kNumEquipSlots) {
                    it = t->equipment().m_items[slotNo];
                } else if (const TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                    it = dyn->getSlot(slotNo - kNumEquipSlots).toMbItem();
                }
            }
            int32_t res = 0;
            if (it.isValid()) {
                const MbItemKind* k = GetItemKindSafe(it.m_itemKindNo);
                if (k && (k->properties() & kItpConsumable) && g_config.stack_consumables_by_unit) {
                    res = 1; // Spec 2.3: positive 1 (each quantity is already 1 unit)
                } else {
                    res = CallItemGetRemainingAmmo(&it);
                }
            }
            ReturnOp(stmt, localVars, res);
            return true;
        }

        case 1538: { // (troop_inventory_slot_get_item_max_amount, <destination>, <troop_id>, <slot_no>)
            const int32_t troopNo = i32(1);
            const int32_t slotNo  = i32(2);
            MbItem it{-1, 0};
            if (MbTroop* t = game->getTroopSafe(troopNo); t && slotNo >= 0) {
                if (slotNo < kNumEquipSlots) {
                    it = t->equipment().m_items[slotNo];
                } else if (const TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                    it = dyn->getSlot(slotNo - kNumEquipSlots).toMbItem();
                }
            }
            const int32_t res = it.isValid() ? CallItemGetMaxAmmo(&it) : 0;
            ReturnOp(stmt, localVars, res);
            return true;
        }

        case 1539: { // (troop_loot_troop, <target_troop>, <source_troop>, <probability>)
            const int32_t dstTroopNo = i32(0);
            const int32_t srcTroopNo = i32(1);
            const int32_t prob       = i32(2);
            MbTroop* srcTroop = game->getTroopSafe(srcTroopNo);
            TroopDynInv* srcDyn = GetTroopDynInv(srcTroopNo);
            TroopDynInv* dstDyn = GetTroopDynInv(dstTroopNo);
            if (!srcTroop || !srcDyn || !dstDyn || prob <= 0) return true;

            ExecuteTroopLootTroop(
                srcTroop->equipment(),
                *srcDyn,
                *dstDyn,
                prob,
                QueryEngineItemMeta,
                g_config.stack_consumables_by_unit,
                [](int32_t itemId) -> int32_t {
                    const MbItemKind* k = GetItemKindSafe(itemId);
                    return k ? k->value() : 0;
                },
                &NextWseRand15,
                &NextWseRandUnit,
                [](MbItem& item) {
                    CallItemSetModifierQuality(&item, kLootModifierQuality);
                });
            return true;
        }

        case 1540: { // (troop_get_inventory_capacity, <destination>, <troop_id>)
            const MbTroop* t = game->getTroopSafe(i32(1));
            const int32_t vanillaCap = ComputeVanillaTroopCapacity(t);
            const TroopDynInv* dyn = GetTroopDynInv(i32(1));
            const int32_t invCap = dyn ? dyn->getCapacity(vanillaCap) : vanillaCap;
            ReturnOp(stmt, localVars, static_cast<int64_t>(kNumEquipSlots + invCap));
            return true;
        }

        case 1541: { // (troop_get_inventory_slot, <destination>, <troop_id>, <slot_no>)
            const int32_t troopNo = i32(1);
            const int32_t slotNo  = i32(2);
            int32_t res = -1;
            if (const MbTroop* t = game->getTroopSafe(troopNo); t && slotNo >= 0) {
                if (slotNo < kNumEquipSlots) {
                    res = t->equipment().m_items[slotNo].m_itemKindNo;
                } else if (const TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                    res = dyn->getSlot(slotNo - kNumEquipSlots).item_id;
                }
            }
            ReturnOp(stmt, localVars, res);
            return true;
        }

        case 1542: { // (troop_get_inventory_slot_modifier, <destination>, <troop_id>, <slot_no>)
            const int32_t troopNo = i32(1);
            const int32_t slotNo  = i32(2);
            int32_t res = 0;
            if (const MbTroop* t = game->getTroopSafe(troopNo); t && slotNo >= 0) {
                if (slotNo < kNumEquipSlots) {
                    res = t->equipment().m_items[slotNo].getModifierRaw();
                } else if (const TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                    const InvEntry e = dyn->getSlot(slotNo - kNumEquipSlots);
                    res = e.isEmpty() ? 0 : static_cast<int32_t>(e.getModifier());
                }
            }
            ReturnOp(stmt, localVars, res);
            return true;
        }

        case 1543: { // (troop_set_inventory_slot, <troop_id>, <slot_no>, <item_id>)
            const int32_t troopNo = i32(0);
            const int32_t slotNo  = i32(1);
            const int32_t itemId  = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            if (!t || slotNo < 0) return true;
            if (slotNo < kNumEquipSlots) {
                MbItem& eq = t->equipment().m_items[slotNo];
                if (itemId < 0) {
                    eq = MbItem{-1, 0};
                } else if (GetItemKindSafe(itemId) != nullptr) {
                    eq = MbItem{itemId, 0};
                    CallItemInitializeFlags(&eq);
                }
            } else if (TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                const int32_t invIdx = slotNo - kNumEquipSlots;
                if (itemId < 0) {
                    dyn->clearSlotInPlace(invIdx);
                } else if (GetItemKindSafe(itemId) != nullptr) {
                    const int32_t cap = dyn->getCapacity(ComputeVanillaTroopCapacity(t));
                    if (invIdx >= cap) return true;
                    MbItem it{itemId, 0};
                    CallItemInitializeFlags(&it);
                    const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
                    const uint32_t flags = NormalizeFlagsForStorage(it.m_itemKindNo, it.m_itemFlags, meta, g_config.stack_consumables_by_unit);
                    // Spec 2.3: ALWAYS resets quantity = 1!
                    dyn->setSlot(invIdx, it.m_itemKindNo, flags);
                }
            }
            return true;
        }

        case 1544: { // (troop_set_inventory_slot_modifier, <troop_id>, <slot_no>, <imod>)
            const int32_t troopNo = i32(0);
            const int32_t slotNo  = i32(1);
            const int32_t imod    = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            if (!t || slotNo < 0) return true;
            if (slotNo < kNumEquipSlots) {
                MbItem& eq = t->equipment().m_items[slotNo];
                if (eq.isValid() && imod >= 0 && imod < kImodMaxCount) {
                    CallItemSetModifier(&eq, imod);
                }
            } else if (TroopDynInv* dyn = GetTroopDynInv(troopNo)) {
                const int32_t invIdx = slotNo - kNumEquipSlots;
                if (static_cast<size_t>(invIdx) < dyn->entries.size()) {
                    InvEntry& e = dyn->entries[static_cast<size_t>(invIdx)];
                    if (!e.isEmpty() && imod >= 0 && imod < kImodMaxCount) {
                        MbItem tmp = e.toMbItem();
                        CallItemSetModifier(&tmp, imod);
                        const ItemMeta meta = QueryEngineItemMeta(tmp.m_itemKindNo, tmp.m_itemFlags);
                        e.item_flags = NormalizeFlagsForStorage(tmp.m_itemKindNo, tmp.m_itemFlags, meta, g_config.stack_consumables_by_unit);
                        // Preserves e.quantity unchanged!
                    }
                }
            }
            return true;
        }

        case 2165: { // (store_item_kind_count, <destination>, <item_id>, [troop_id])
            const int32_t itemId  = i32(1);
            const int32_t troopNo = (stmt->m_numOperands >= 3) ? i32(2) : game->playerTroopNo();
            using Fn = int32_t(*)(MbGame*, int32_t, int32_t, bool);
            const int32_t cnt = GamePtr<Fn>(rva::mbGame_countItemsOfTroop)(game, troopNo, itemId, true);
            ReturnOp(stmt, localVars, cnt);
            return true;
        }

        case 2167: { // (store_free_inventory_capacity, <destination>, [troop_id])
            const int32_t troopNo = (stmt->m_numOperands >= 2) ? i32(1) : game->playerTroopNo();
            using Fn = int32_t(*)(MbGame*, int32_t, int32_t, bool);
            const int32_t freeSlots = GamePtr<Fn>(rva::mbGame_countItemsOfTroop)(game, troopNo, -1, false);
            ReturnOp(stmt, localVars, freeSlots);
            return true;
        }

        default:
            break;
    }

    return g_origExecute(stmt, localVars, contextFlags, debug);
}

// ===========================================================================
// New WSE2 Opcodes 4000..4011 in mbStatement::executeWSE
// Signature: bool executeWSE(mbStatement* this, int64_t* localVars, int64_t* operandValues,
//                            int32_t* operandIntValues, int32_t* operandTypes, int32_t contextFlags)
// ===========================================================================

bool HookStatementExecuteWse(MbStatement* stmt,
                             int64_t* localVars,
                             int64_t* operandValues,
                             int32_t* operandIntValues,
                             int32_t* operandTypes,
                             int32_t contextFlags) {
    if (!stmt) {
        return g_origExecuteWse(stmt, localVars, operandValues, operandIntValues, operandTypes, contextFlags);
    }

    const uint32_t op = stmt->m_opcode & 0x3FFFFFFFU;
    if (op == kOpWseInvGetConfig) { // 4009: (<dst>, <key_str_or_sreg>, [default_val]) — unconditional
        const int32_t strId      = (stmt->m_numOperands >= 2 && operandIntValues) ? operandIntValues[1] : 0;
        const int32_t opType     = (stmt->m_numOperands >= 2 && operandTypes) ? operandTypes[1] : 0;
        const int32_t defaultVal = (stmt->m_numOperands >= 3 && operandIntValues) ? operandIntValues[2] : 0;
        const char* key = (stmt->m_numOperands >= 2) ? ResolveStringOperand(strId, opType) : "";
        const int32_t val = GetConfigInt(g_config, key ? key : "", defaultVal);
        ReturnOp(stmt, localVars, val);
        return true;
    }

    if (op == kOpWseInvLuaCall) { // 4013: (<handler_name_str>, [arg1], ..., [arg15]) — unconditional
        if (stmt->m_numOperands < 1) return false;
        const int32_t strId  = operandIntValues ? operandIntValues[0] : 0;
        const int32_t opType = operandTypes ? operandTypes[0] : 0;
        const char* handlerName = ResolveStringOperand(strId, opType);

        int64_t args[15]{};
        const int32_t extraCount = std::min<int32_t>(stmt->m_numOperands - 1, 15);
        for (int32_t i = 0; i < extraCount; ++i) {
            if (operandValues) {
                args[i] = operandValues[i + 1];
            } else if (operandIntValues) {
                args[i] = static_cast<int64_t>(operandIntValues[i + 1]);
            }
        }

        bool hasReg0 = false;
        int64_t reg0Val = 0;
        bool hasS0 = false;
        std::string s0Val;
        const bool ok = CallLuaHandler(handlerName, args, extraCount, hasReg0, reg0Val, hasS0, s0Val);
        if (hasReg0) {
            GamePtr<int64_t*>(rva::g_registers)[0] = reg0Val;
        }
        if (hasS0) {
            using RglStrAssignCstrFn = RglString*(*)(RglString*, const char*);
            GamePtr<RglStrAssignCstrFn>(rva::rglString_assignCstr)(
                &GamePtr<RglString*>(rva::g_stringRegisters)[0], s0Val.c_str());
        }
        return ok;
    }

    if (op == kOpSetInventoryLeftTitle) { // 4008: (<string_id_or_sreg>) — list mode
        if (!g_config.use_list_inventory) {
            return g_origExecuteWse(stmt, localVars, operandValues, operandIntValues, operandTypes, contextFlags);
        }
        const int32_t strId  = (stmt->m_numOperands >= 1 && operandIntValues) ? operandIntValues[0] : 0;
        const int32_t opType = (operandTypes && stmt->m_numOperands >= 1) ? operandTypes[0] : 0;
        const char* txt = ResolveStringOperand(strId, opType);
        SetInventoryLeftTitleOverride(txt);
        return true;
    }

    if (op == kOpWseInvIsItemLocked) { // 4010: (<dst>, <item_id>, <imod>) — list mode
        if (!g_config.use_list_inventory) {
            return g_origExecuteWse(stmt, localVars, operandValues, operandIntValues, operandTypes, contextFlags);
        }
        const int32_t itemId = (stmt->m_numOperands >= 2 && operandIntValues) ? operandIntValues[1] : -1;
        const int32_t imod   = (stmt->m_numOperands >= 3 && operandIntValues) ? operandIntValues[2] : 0;
        ReturnOp(stmt, localVars, IsListItemLocked(itemId, imod) ? 1 : 0);
        return true;
    }

    if (op == kOpSetInventoryLeftOrderedSlots) { // 4011: ([enabled], [target_troop_id]) — list mode
        if (!g_config.use_list_inventory) {
            return g_origExecuteWse(stmt, localVars, operandValues, operandIntValues, operandTypes, contextFlags);
        }
        const bool enabled = (stmt->m_numOperands == 0)
            ? true
            : (operandIntValues != nullptr && operandIntValues[0] != 0);
        const int32_t targetTroopNo = (enabled && stmt->m_numOperands >= 2 && operandIntValues != nullptr)
            ? operandIntValues[1]
            : -1;
        SetInventoryLeftOrderedSlotsOverride(enabled, targetTroopNo);
        return true;
    }

    const bool isDynOp =
        (op >= kOpTroopInvSlotGetQuantity && op <= kOpSetInventoryStatusBarText) ||
        op == kOpSetInventoryStatusBarTooltip;
    if (!g_config.use_dynamic_inventory || !isDynOp) {
        return g_origExecuteWse(stmt, localVars, operandValues, operandIntValues, operandTypes, contextFlags);
    }

    MbGame* game = GetGame();
    if (!game) return true;

    auto i32 = [&](int idx) -> int32_t {
        return (idx < stmt->m_numOperands && operandIntValues) ? operandIntValues[idx] : 0;
    };

    switch (op) {
        case kOpTroopInvSlotGetQuantity: { // 4000: (<dst>, <troop_id>, <slot_no>)
            const int32_t troopNo = i32(1);
            const int32_t slotNo  = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            TroopDynInv* dyn = GetTroopDynInv(troopNo);
            int32_t qty = 0;
            if (t && dyn) {
                qty = op4000::SlotGetQuantity(t->equipment(), *dyn, slotNo);
            }
            ReturnOp(stmt, localVars, qty);
            return true;
        }

        case kOpTroopInvSlotSetQuantity: { // 4001: (<troop_id>, <slot_no>, <quantity>)
            const int32_t troopNo = i32(0);
            const int32_t slotNo  = i32(1);
            const int32_t qty     = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            TroopDynInv* dyn = GetTroopDynInv(troopNo);
            if (t && dyn) {
                op4000::SlotSetQuantity(t->equipment(), *dyn, slotNo, qty);
            }
            return true;
        }

        case kOpTroopInvSlotAddQuantity: { // 4002: (<troop_id>, <slot_no>, <delta_quantity>) -> writes reg0
            const int32_t troopNo = i32(0);
            const int32_t slotNo  = i32(1);
            const int32_t delta   = i32(2);
            MbTroop* t = game->getTroopSafe(troopNo);
            TroopDynInv* dyn = GetTroopDynInv(troopNo);
            int32_t result = 0;
            if (t && dyn) {
                result = op4000::SlotAddQuantity(t->equipment(), *dyn, slotNo, delta);
            }
            GamePtr<int64_t*>(rva::g_registers)[0] = result;
            return true;
        }

        case kOpTroopMoveSlotItem: { // 4003: (<src_troop>, <src_slot>, <dst_troop>, <dst_slot>, <move_qty>) -> writes reg0
            const int32_t srcNo   = i32(0);
            const int32_t srcSlot = i32(1);
            const int32_t dstNo   = i32(2);
            const int32_t dstSlot = i32(3);
            const int32_t moveQty = i32(4);

            MbTroop* srcT = game->getTroopSafe(srcNo);
            MbTroop* dstT = game->getTroopSafe(dstNo);
            TroopDynInv* srcDyn = GetTroopDynInv(srcNo);
            TroopDynInv* dstDyn = GetTroopDynInv(dstNo);

            int32_t landedSlot = -1;
            if (srcT && dstT && srcDyn && dstDyn) {
                landedSlot = op4000::MoveSlotItem(
                    srcT->equipment(), *srcDyn, srcSlot,
                    dstT->equipment(), *dstDyn, dstSlot,
                    moveQty, srcNo == dstNo,
                    QueryEngineItemMeta, g_config.stack_consumables_by_unit,
                    IsPreOpenOrderedNoMergeTroop(dstNo));
            }
            GamePtr<int64_t*>(rva::g_registers)[0] = landedSlot;
            return true;
        }

        case kOpTroopCopyInventory: { // 4004: (<dst_troop>, <src_troop>, <mode>)
            const int32_t dstNo = i32(0);
            const int32_t srcNo = i32(1);
            const int32_t mode  = i32(2);
            MbTroop* dstT = game->getTroopSafe(dstNo);
            MbTroop* srcT = game->getTroopSafe(srcNo);
            TroopDynInv* dstDyn = GetTroopDynInv(dstNo);
            TroopDynInv* srcDyn = GetTroopDynInv(srcNo);
            if (dstT && srcT && dstDyn && srcDyn) {
                op4000::CopyInventory(dstT->equipment(), *dstDyn,
                                      srcT->equipment(), *srcDyn,
                                      mode, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
            }
            return true;
        }

        case kOpTroopFindItemSlot: { // 4005: (<dst>, <troop_id>, <item_id>, <imod>, <start_slot>)
            const int32_t troopNo   = i32(1);
            const int32_t itemId    = i32(2);
            const int32_t imod      = i32(3);
            const int32_t startSlot = (stmt->m_numOperands >= 5) ? i32(4) : kNumEquipSlots;
            const TroopDynInv* dyn = GetTroopDynInv(troopNo);
            const int32_t found = dyn ? op4000::FindItemSlot(*dyn, itemId, imod, startSlot) : -1;
            ReturnOp(stmt, localVars, found);
            return true;
        }

        case kOpChangeScreenInventoryChest: { // 4006: (<chest_troop_id>)
            RequestOpenInventoryChest(i32(0));
            return true;
        }

        case kOpSetInventoryStatusBarText: { // 4007: (<left_str>, [left_col], [right_str], [right_col], [center_str], [center_col])
            const int32_t leftStrId  = i32(0);
            const int32_t leftOpType = (operandTypes && stmt->m_numOperands >= 1) ? operandTypes[0] : 0;
            const uint32_t leftCol   = (stmt->m_numOperands >= 2) ? static_cast<uint32_t>(i32(1)) : 0U;
            const std::string leftTxt(stmt->m_numOperands >= 1 ? ResolveStringOperand(leftStrId, leftOpType) : "");
            std::string rightTxt;
            uint32_t rightCol = 0U;
            if (stmt->m_numOperands >= 3) {
                const int32_t rightStrId  = i32(2);
                const int32_t rightOpType = operandTypes ? operandTypes[2] : 0;
                rightTxt = ResolveStringOperand(rightStrId, rightOpType);
            }
            if (stmt->m_numOperands >= 4) {
                rightCol = static_cast<uint32_t>(i32(3));
            }
            std::string centerTxt;
            uint32_t centerCol = 0U;
            if (stmt->m_numOperands >= 5) {
                const int32_t centerStrId  = i32(4);
                const int32_t centerOpType = operandTypes ? operandTypes[4] : 0;
                centerTxt = ResolveStringOperand(centerStrId, centerOpType);
            }
            if (stmt->m_numOperands >= 6) {
                centerCol = static_cast<uint32_t>(i32(5));
            }
            SetInventoryStatusBarOverride(leftTxt.c_str(), leftCol,
                                          rightTxt.c_str(), rightCol,
                                          centerTxt.c_str(), centerCol);
            return true;
        }

        case kOpSetInventoryStatusBarTooltip: { // 4012: (<section1>, [section2], [section3], [section4])
            std::string secs[4];
            const int count = (stmt->m_numOperands < 4) ? stmt->m_numOperands : 4;
            for (int idx = 0; idx < count; ++idx) {
                const int32_t sId   = i32(idx);
                const int32_t sType = operandTypes ? operandTypes[idx] : 0;
                secs[idx] = ResolveStringOperand(sId, sType);
            }
            SetInventoryStatusBarTooltipOverride(secs[0].c_str(), secs[1].c_str(),
                                                 secs[2].c_str(), secs[3].c_str());
            return true;
        }

        default:
            break;
    }

    return true;
}

} // namespace

bool InstallDynamicVmExecuteHook() {
    return InstallHookT("mbStatement::execute",
                        rva::mbStatement_execute,
                        prolog::mbStatement_execute,
                        sizeof(prolog::mbStatement_execute),
                        &HookStatementExecute,
                        &g_origExecute);
}

bool InstallWseOpcodeDispatchHook() {
    if (g_executeWseHooked) return true;
    g_executeWseHooked = InstallHookT("mbStatement::executeWSE",
                                      rva::mbStatement_executeWSE,
                                      prolog::mbStatement_executeWSE,
                                      sizeof(prolog::mbStatement_executeWSE),
                                      &HookStatementExecuteWse,
                                      &g_origExecuteWse);
    return g_executeWseHooked;
}

} // namespace wse2inv
