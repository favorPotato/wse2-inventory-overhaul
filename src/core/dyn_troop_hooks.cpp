#include "core/dyn_hooks_internal.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/inv_core_logic.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"

namespace wse2inv {

namespace {

using TroopReadStreamFn    = void(*)(MbTroop*, RglStream*, int32_t);
using InvClearFn           = void(*)(MbTroopInventory*);
using InvGetFirstFreeFn    = int32_t(*)(const MbTroopInventory*, int32_t);
using InvCompactSortFn     = void(*)(MbTroopInventory*, int32_t);
using TroopGetNumSlotsFn   = int32_t(*)(const MbTroop*);
using TroopGetFirstFreeFn  = int32_t(*)(const MbTroop*);
using TroopSetItemFn       = void(*)(MbTroop*, int32_t, int32_t, int32_t);
using TroopUnequipItemFn   = void(*)(MbTroop*, int32_t);
using TroopUnequipItemsFn  = void(*)(MbTroop*);
using TroopEquipItemsFn    = void(*)(MbTroop*, int32_t, bool, bool);
using TroopEquipItemSlotFn = bool(*)(MbTroop*, int32_t, int32_t, uint32_t, uint32_t, int32_t, int32_t, int32_t, bool);
using TroopFindSuitableFn  = int32_t(*)(MbTroop*, int32_t, int32_t, uint32_t, uint32_t, int32_t, int32_t, int32_t, bool);
using TroopSortByValueFn   = void(*)(MbTroop*);

TroopReadStreamFn    g_origTroopReadStream    = nullptr;
InvClearFn           g_origInvClear           = nullptr;
InvGetFirstFreeFn    g_origInvGetFirstFree    = nullptr;
InvCompactSortFn     g_origInvCompactSort     = nullptr;
TroopGetFirstFreeFn  g_origTroopGetFirstFree  = nullptr;
TroopSetItemFn       g_origTroopSetItem       = nullptr;
TroopUnequipItemFn   g_origTroopUnequipItem   = nullptr;
TroopUnequipItemsFn  g_origTroopUnequipItems  = nullptr;
TroopEquipItemsFn    g_origTroopEquipItems    = nullptr;
TroopEquipItemSlotFn g_origTroopEquipItemSlot = nullptr;
TroopFindSuitableFn  g_origTroopFindSuitable  = nullptr;
TroopSortByValueFn   g_origTroopSortByValue   = nullptr;

void HookTroopReadStream(MbTroop* troop, RglStream* stream, int32_t version) {
    if (g_origTroopReadStream) {
        g_origTroopReadStream(troop, stream, version);
    }
    if (!troop) return;

    int32_t troopNo = -1;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop, &troopNo);
    if (!dyn) return;

    dyn->clear();
    // Migrate the 64 template items just read into troop->inventory().m_items[0..63]
    for (int i = 0; i < 64; ++i) {
        MbItem it = troop->inventory().m_items[i];
        if (!it.isValid() || GetItemKindSafe(it.m_itemKindNo) == nullptr) continue;

        const uint8_t imod = it.getModifierRaw();
        if (it.getLow24() == 0) {
            CallItemInitializeFlags(&it);
            if (imod != 0) CallItemSetModifier(&it, imod);
        }

        const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
        int32_t qty = 1;
        uint32_t flags = it.m_itemFlags;
        if (meta.isConsumable() && g_config.stack_consumables_by_unit) {
            qty = (meta.maxAmmo > 0) ? meta.maxAmmo : 1;
            flags &= 0xFF000000U;
        }
        dyn->addItems(it.m_itemKindNo, flags, qty, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }
    dyn_internal::ClearVanilla96Slots(troop->inventory());
}

void HookInvClear(MbTroopInventory* inv) {
    if (TroopDynInv* dyn = ResolveDynInvFromInventoryPtr(inv)) {
        dyn->clear();
        if (inv) dyn_internal::ClearVanilla96Slots(*inv);
        return;
    }
    if (g_origInvClear) g_origInvClear(inv);
}

int32_t HookInvGetFirstFree(const MbTroopInventory* inv, int32_t maxSlots) {
    if (TroopDynInv* dyn = ResolveDynInvFromInventoryPtr(inv)) {
        return dyn->getFirstFreeSlot();
    }
    return g_origInvGetFirstFree ? g_origInvGetFirstFree(inv, maxSlots) : maxSlots;
}

void HookInvCompactSort(MbTroopInventory* inv, int32_t maxSlots) {
    int32_t troopNo = -1;
    if (TroopDynInv* dyn = ResolveDynInvFromInventoryPtr(inv, &troopNo)) {
        if (GetInventoryLeftOrderedSlotsOverride().active &&
            (IsPreOpenOrderedNoMergeTroop(troopNo) || IsListOrderedLeftTroop(troopNo))) {
            return;
        }
        dyn->compactAndMerge(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        return;
    }
    if (g_origInvCompactSort) g_origInvCompactSort(inv, maxSlots);
}

int32_t HookTroopGetNumSlots(const MbTroop* troop) {
    const int32_t vanillaCap = ComputeVanillaTroopCapacity(troop);
    if (const TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop)) {
        return dyn->getCapacity(vanillaCap);
    }
    return vanillaCap;
}

int32_t HookTroopGetFirstFreeInvSlot(const MbTroop* troop) {
    if (const TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop)) {
        return dyn->getFirstFreeSlot();
    }
    return g_origTroopGetFirstFree ? g_origTroopGetFirstFree(troop) : -1;
}

void HookTroopSetItem(MbTroop* troop, int32_t invIdx, int32_t itemId, int32_t imod) {
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) {
        if (g_origTroopSetItem) g_origTroopSetItem(troop, invIdx, itemId, imod);
        return;
    }
    if (itemId < 0) {
        dyn->clearSlotInPlace(invIdx);
        return;
    }
    if (invIdx < 0 || GetItemKindSafe(itemId) == nullptr) return;
    const int32_t cap = dyn->getCapacity(ComputeVanillaTroopCapacity(troop));
    if (invIdx >= cap) return;

    MbItem it{itemId, 0};
    CallItemInitializeFlags(&it);
    if (imod >= 0 && imod < kImodMaxCount) {
        CallItemSetModifier(&it, imod);
    }
    const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
    const uint32_t flags = NormalizeFlagsForStorage(it.m_itemKindNo, it.m_itemFlags, meta, g_config.stack_consumables_by_unit);
    dyn->setSlot(invIdx, it.m_itemKindNo, flags);
}

void HookTroopUnequipItem(MbTroop* troop, int32_t equipSlot) {
    if (!troop || equipSlot < 0 || equipSlot >= kNumEquipSlots) return;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) {
        if (g_origTroopUnequipItem) g_origTroopUnequipItem(troop, equipSlot);
        return;
    }
    MbItem& eq = troop->equipment().m_items[equipSlot];
    if (!eq.isValid()) return;
    dyn->addItems(eq.m_itemKindNo, eq.m_itemFlags, 1,
                  QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    eq = MbItem{-1, 0};
}

void HookTroopUnequipItems(MbTroop* troop) {
    if (!troop) return;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) {
        if (g_origTroopUnequipItems) g_origTroopUnequipItems(troop);
        return;
    }
    for (int32_t s = 0; s < kNumEquipSlots; ++s) {
        HookTroopUnequipItem(troop, s);
    }
}

int32_t HookTroopFindSuitableItem(MbTroop* troop,
                                  int32_t seed,
                                  int32_t equipSlot,
                                  uint32_t reqProps,
                                  uint32_t forbidProps,
                                  int32_t type1,
                                  int32_t type2,
                                  int32_t type3,
                                  bool guaranteed) {
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) {
        return g_origTroopFindSuitable
            ? g_origTroopFindSuitable(troop, seed, equipSlot, reqProps, forbidProps, type1, type2, type3, guaranteed)
            : -1;
    }

    const bool canEquipExtraFlag = (*GamePtr<uint8_t*>(rva::g_canEquipExtraFlag) != 0);
    uint32_t* equipRandSeedPtr = GamePtr<uint32_t*>(rva::g_equipRandSeed);

    auto matchAndValue = [&](const InvEntry& e, int32_t& outBaseValue) -> bool {
        if (e.isEmpty()) return false;
        const MbItemKind* kind = GetItemKindSafe(e.item_id);
        if (!kind) return false;
        MbItem item = e.toMbItem();
        if (!CallTroopCanEquipItemInSlot(troop, &item, equipSlot)) return false;
        const uint64_t props = kind->properties();
        if ((props & static_cast<uint64_t>(reqProps)) != static_cast<uint64_t>(reqProps)) return false;
        if ((props & static_cast<uint64_t>(forbidProps)) != 0ULL) return false;
        if (type1 != -1) {
            const int32_t t = static_cast<int32_t>(kind->itemType());
            if (t != type1 && t != type2 && t != type3) return false;
        }
        outBaseValue = kind->value();
        return true;
    };

    return SelectSuitableItemSlot(*dyn,
                                  troop->isHero(),
                                  canEquipExtraFlag,
                                  seed,
                                  guaranteed,
                                  matchAndValue,
                                  equipRandSeedPtr);
}

bool HookTroopEquipItemSlot(MbTroop* troop,
                            int32_t seed,
                            int32_t equipSlot,
                            uint32_t reqProps,
                            uint32_t forbidProps,
                            int32_t type1,
                            int32_t type2,
                            int32_t type3,
                            bool guaranteed) {
    if (!troop || equipSlot < 0 || equipSlot >= kNumEquipSlots) return false;
    int32_t troopNo = -1;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop, &troopNo);
    if (!dyn) {
        return g_origTroopEquipItemSlot
            ? g_origTroopEquipItemSlot(troop, seed, equipSlot, reqProps, forbidProps, type1, type2, type3, guaranteed)
            : false;
    }

    const int32_t idx = HookTroopFindSuitableItem(troop, seed, equipSlot, reqProps, forbidProps,
                                                  type1, type2, type3, guaranteed);
    if (idx < 0) return false;

    MbItem chosen{};
    if (!TakeOneFromDynSlot(troopNo, idx, chosen)) return false;

    HookTroopUnequipItem(troop, equipSlot);
    troop->equipment().m_items[equipSlot] = chosen;
    return true;
}

void HookTroopEquipItems(MbTroop* troop, int32_t seed, bool civilian, bool noMount) {
    if (!troop) return;
    if (!ResolveDynInvFromTroopPtr(troop)) {
        if (g_origTroopEquipItems) g_origTroopEquipItems(troop, seed, civilian, noMount);
        return;
    }

    const uint64_t flags = troop->flags();
    if ((flags & 0x20ULL) != 0ULL) return;

    HookTroopUnequipItems(troop);

    const bool isHero = (flags & 0x10ULL) != 0ULL;
    const uint32_t reqProps    = (isHero && civilian) ? 0x20000000U : 0U;
    const uint32_t forbidProps = (isHero && noMount)  ? 0x80000000U : 0U;

    const bool gHead    = ((flags >> 22) & 1ULL) != 0;
    const bool gBody    = ((flags >> 21) & 1ULL) != 0;
    const bool gFoot    = ((flags >> 20) & 1ULL) != 0;
    const bool gHand    = ((flags >> 23) & 1ULL) != 0;
    const bool gHorse   = ((flags >> 24) & 1ULL) != 0;
    const bool gShield  = ((flags >> 25) & 1ULL) != 0;
    const bool gRanged  = ((flags >> 26) & 1ULL) != 0;
    const bool gPolearm = ((flags >> 27) & 1ULL) != 0;

    HookTroopEquipItemSlot(troop, seed, 4, reqProps, forbidProps, -1, -1, -1, gHead);
    HookTroopEquipItemSlot(troop, seed, 5, reqProps, forbidProps, -1, -1, -1, gBody);
    HookTroopEquipItemSlot(troop, seed, 6, reqProps, forbidProps, -1, -1, -1, gFoot);
    HookTroopEquipItemSlot(troop, seed, 7, reqProps, forbidProps, -1, -1, -1, gHand);
    HookTroopEquipItemSlot(troop, seed, 8, 0U,       forbidProps, -1, -1, -1, gHorse);

    bool hasBow = false, hasCrossbow = false, hasFirearm = false;
    bool hasArrows = false, hasBolts = false, hasBullets = false;
    bool hasShield = false, hasPolearm = false, hasMelee = false;
    bool allowShield = false;

    for (int32_t slot = 0; slot <= 3; ++slot) {
        bool equipped = false;

        if (slot == 0) {
            if (HookTroopEquipItemSlot(troop, seed, 0, 0U, forbidProps, kItemTypePistol, kItemTypeMusket, -1, gRanged) ||
                HookTroopEquipItemSlot(troop, seed, 0, 0U, forbidProps, kItemTypeBow, kItemTypeCrossbow, kItemTypeThrown, gRanged)) {
                equipped = true;
                const MbItem& w0 = troop->equipment().m_items[0];
                const MbItemKind* k0 = GetItemKindSafe(w0.m_itemKindNo);
                if (k0) {
                    const uint8_t t0 = k0->itemType();
                    if (t0 == kItemTypeBow) hasBow = true;
                    else if (t0 == kItemTypeCrossbow) hasCrossbow = true;
                    else if (t0 == kItemTypePistol || t0 == kItemTypeMusket) hasFirearm = true;
                    else if (t0 == kItemTypeThrown) allowShield = true;
                }
            }
        }

        if (!equipped && hasBow && !hasArrows) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeArrows, -1, -1, true)) {
                hasArrows = true;
                equipped = true;
            }
        }
        if (!equipped && hasCrossbow && !hasBolts) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeBolts, -1, -1, true)) {
                hasBolts = true;
                equipped = true;
            }
        }
        if (!equipped && hasFirearm && !hasBullets) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeBullets, -1, -1, true)) {
                hasBullets = true;
                equipped = true;
            }
        }
        if (!equipped && allowShield && !hasShield) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeShield, -1, -1, gShield)) {
                hasShield = true;
                equipped = true;
            }
        }
        if (!equipped && !hasPolearm) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypePolearm, -1, -1, gPolearm)) {
                hasPolearm = true;
                equipped = true;
                const MbItemKind* kp = GetItemKindSafe(troop->equipment().m_items[slot].m_itemKindNo);
                if (kp && (kp->properties() & kItpTwoHanded) == 0) allowShield = true;
            }
        }
        if (!equipped && !hasMelee) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeOneHanded, kItemTypeTwoHanded, -1, true)) {
                hasMelee = true;
                equipped = true;
                const MbItemKind* km = GetItemKindSafe(troop->equipment().m_items[slot].m_itemKindNo);
                if (km && (km->properties() & kItpTwoHanded) == 0) allowShield = true;
            } else if (!hasPolearm) {
                if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypePolearm, -1, -1, true)) {
                    hasPolearm = true;
                    equipped = true;
                    const MbItemKind* kp = GetItemKindSafe(troop->equipment().m_items[slot].m_itemKindNo);
                    if (kp && (kp->properties() & kItpTwoHanded) == 0) allowShield = true;
                }
            }
        }
        if (!equipped) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeThrown, -1, -1, false)) {
                allowShield = true;
                equipped = true;
            } else if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeOneHanded, kItemTypeTwoHanded, -1, false)) {
                equipped = true;
                const MbItemKind* km = GetItemKindSafe(troop->equipment().m_items[slot].m_itemKindNo);
                if (km && (km->properties() & kItpTwoHanded) == 0) allowShield = true;
            } else if (hasBow && HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeArrows, -1, -1, false)) {
                equipped = true;
            } else if (hasCrossbow && HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeBolts, -1, -1, false)) {
                equipped = true;
            } else if (hasFirearm && HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeBullets, -1, -1, false)) {
                equipped = true;
            }
        }

        if (isHero && !equipped) {
            if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeThrown, -1, -1, true)) {
                equipped = true;
            } else if (HookTroopEquipItemSlot(troop, seed, slot, 0U, forbidProps, kItemTypeOneHanded, kItemTypeTwoHanded, kItemTypePolearm, true)) {
                const MbItemKind* km = GetItemKindSafe(troop->equipment().m_items[slot].m_itemKindNo);
                if (km && (km->properties() & kItpTwoHanded) == 0) allowShield = true;
            }
        }
    }
}

void HookTroopSortInventoryByValue(MbTroop* troop) {
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) {
        if (g_origTroopSortByValue) g_origTroopSortByValue(troop);
        return;
    }
    dyn->sortByValue(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
}

} // namespace

namespace dyn_internal {

void InstallDynamicTroopHooks(HookInstallStats& stats) {
    stats.track("mbTroop::readStream",
                InstallHookT("mbTroop::readStream", rva::mbTroop_readStream,
                             prolog::mbTroop_readStream, sizeof(prolog::mbTroop_readStream),
                             &HookTroopReadStream, &g_origTroopReadStream));

    stats.track("mbTroopInventory::clear",
                InstallHookT("mbTroopInventory::clear", rva::mbTroopInventory_clear,
                             prolog::mbTroopInventory_clear, sizeof(prolog::mbTroopInventory_clear),
                             &HookInvClear, &g_origInvClear));
    stats.track("mbTroopInventory::getFirstFreeSlot",
                InstallHookT("mbTroopInventory::getFirstFreeSlot", rva::mbTroopInventory_getFirstFree,
                             prolog::mbTroopInventory_getFirstFree, sizeof(prolog::mbTroopInventory_getFirstFree),
                             &HookInvGetFirstFree, &g_origInvGetFirstFree));
    stats.track("mbTroopInventory::compactSort",
                InstallHookT("mbTroopInventory::compactSort", rva::mbTroopInventory_compactSort,
                             prolog::mbTroopInventory_compactSort, sizeof(prolog::mbTroopInventory_compactSort),
                             &HookInvCompactSort, &g_origInvCompactSort));
    stats.track("mbTroop::getNumInventorySlots",
                InstallHookT<TroopGetNumSlotsFn>("mbTroop::getNumInventorySlots", rva::mbTroop_getNumInventorySlots,
                                                 prolog::mbTroop_getNumInventorySlots, sizeof(prolog::mbTroop_getNumInventorySlots),
                                                 &HookTroopGetNumSlots));
    stats.track("mbTroop::getFirstFreeInventorySlot",
                InstallHookT("mbTroop::getFirstFreeInventorySlot", rva::mbTroop_getFirstFreeInvSlot,
                             prolog::mbTroop_getFirstFreeInvSlot, sizeof(prolog::mbTroop_getFirstFreeInvSlot),
                             &HookTroopGetFirstFreeInvSlot, &g_origTroopGetFirstFree));
    stats.track("mbTroop::setItem",
                InstallHookT("mbTroop::setItem", rva::mbTroop_setItem,
                             prolog::mbTroop_setItem, sizeof(prolog::mbTroop_setItem),
                             &HookTroopSetItem, &g_origTroopSetItem));
    stats.track("mbTroop::unequipItem",
                InstallHookT("mbTroop::unequipItem", rva::mbTroop_unequipItem,
                             prolog::mbTroop_unequipItem, sizeof(prolog::mbTroop_unequipItem),
                             &HookTroopUnequipItem, &g_origTroopUnequipItem));
    stats.track("mbTroop::unequipItems",
                InstallHookT("mbTroop::unequipItems", rva::mbTroop_unequipItems,
                             prolog::mbTroop_unequipItems, sizeof(prolog::mbTroop_unequipItems),
                             &HookTroopUnequipItems, &g_origTroopUnequipItems));
    stats.track("mbTroop::equipItems",
                InstallHookT("mbTroop::equipItems", rva::mbTroop_equipItems,
                             prolog::mbTroop_equipItems, sizeof(prolog::mbTroop_equipItems),
                             &HookTroopEquipItems, &g_origTroopEquipItems));
    stats.track("mbTroop::equipItemSlot",
                InstallHookT("mbTroop::equipItemSlot", rva::mbTroop_equipItemSlot,
                             prolog::mbTroop_equipItemSlot, sizeof(prolog::mbTroop_equipItemSlot),
                             &HookTroopEquipItemSlot, &g_origTroopEquipItemSlot));
    stats.track("mbTroop::findSuitableItem",
                InstallHookT("mbTroop::findSuitableItem", rva::mbTroop_findSuitableItem,
                             prolog::mbTroop_findSuitableItem, sizeof(prolog::mbTroop_findSuitableItem),
                             &HookTroopFindSuitableItem, &g_origTroopFindSuitable));
    stats.track("mbTroop::sortInventoryByValue",
                InstallHookT("mbTroop::sortInventoryByValue", rva::mbTroop_sortInventoryByValue,
                             prolog::mbTroop_sortInventoryByValue, sizeof(prolog::mbTroop_sortInventoryByValue),
                             &HookTroopSortInventoryByValue, &g_origTroopSortByValue));
}

} // namespace dyn_internal

} // namespace wse2inv
