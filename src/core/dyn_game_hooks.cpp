#include "core/dyn_hooks_internal.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/inv_core_logic.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace wse2inv {

namespace {

using ReadTroopsFn          = void(*)(MbGame*);
using UnloadGameFn          = void(*)(MbGame*);
using GameAddItemToPlayerFn = void(*)(MbGame*, int32_t, int32_t);
using GameAddItemsToTroopFn = int32_t(*)(MbGame*, int32_t, int32_t, int32_t);
using GameRemoveItemsFn     = int32_t(*)(MbGame*, int32_t, int32_t, int32_t, bool, int32_t&);
using GameEnsureSpaceFn     = void(*)(MbGame*, int32_t, int32_t);
using GameAddMerchFn        = void(*)(MbGame*, int32_t, int32_t, int32_t, int32_t);
using GameCountItemsFn      = int32_t(*)(MbGame*, int32_t, int32_t, bool);
using MissionStoreInvFn     = void(*)(MbMission*);
using MissionSynchInvFn     = void(*)(MbMission*);
using MissionReplaceItemFn  = void(*)(MbMission*, const MbItem*, const MbItem*);
using MetaPrepareEventFn    = void(*)(void*);
using InvWindowOpenFn       = void(*)(MbInventoryWindow*);
using GameRefillTroopsFn    = void(*)(MbGame*);
using TroopRefillItemsFn    = void(*)(MbTroop*, bool);
using TroopDischargeItemsFn = void(*)(MbTroop*);

ReadTroopsFn          g_origReadTroops          = nullptr;
UnloadGameFn          g_origUnloadGame          = nullptr;
GameAddItemToPlayerFn g_origGameAddItemToPlayer = nullptr;
GameAddItemsToTroopFn g_origGameAddItemsToTroop = nullptr;
GameRemoveItemsFn     g_origGameRemoveItems     = nullptr;
GameAddMerchFn        g_origGameAddMerch        = nullptr;
GameCountItemsFn      g_origGameCountItems      = nullptr;
MissionStoreInvFn     g_origMissionStoreInv     = nullptr;
MissionSynchInvFn     g_origMissionSynchInv     = nullptr;
MetaPrepareEventFn    g_origMetaPrepareEvent    = nullptr;
InvWindowOpenFn       g_origInvWindowOpen       = nullptr;
TroopRefillItemsFn    g_origTroopRefillItems    = nullptr;
TroopDischargeItemsFn g_origTroopDischargeItems = nullptr;
bool                  g_isUnloading             = false;

struct ScopedUnloadingFlag {
    bool prev;
    ScopedUnloadingFlag() : prev(g_isUnloading) { g_isUnloading = true; }
    ~ScopedUnloadingFlag() { g_isUnloading = prev; }
    ScopedUnloadingFlag(const ScopedUnloadingFlag&) = delete;
    ScopedUnloadingFlag& operator=(const ScopedUnloadingFlag&) = delete;
};

void HookReadTroops(MbGame* game) {
    ClearAllTroopInventories();
    if (g_origReadTroops) {
        g_origReadTroops(game);
    }
    if (game) {
        EnsureTroopInventoriesSized(game->numTroops());
        LogInfo("mbGame::readTroops: dynamic side-table sized to %d troops", game->numTroops());
    }
}

void HookUnloadGame(MbGame* game) {
    ScopedUnloadingFlag unloadingGuard;
    dyn_internal::ResetTransientSessionState();
    if (g_config.use_dynamic_inventory) {
        ClearAllTroopInventories();
    }
    if (g_config.use_list_inventory) {
        OnListGameUnloaded();
    }
    if (g_origUnloadGame) {
        g_origUnloadGame(game);
    }
}

void HookGameAddItemToPlayer(MbGame* game, int32_t itemId, int32_t imod) {
    if (!game || GetItemKindSafe(itemId) == nullptr) return;
    if (!GetTroopDynInv(game->playerTroopNo())) {
        if (g_origGameAddItemToPlayer) g_origGameAddItemToPlayer(game, itemId, imod);
        return;
    }
    dyn_internal::AddItemToPlayerDynamic(game, itemId, imod);
}

int32_t HookGameAddItemsToTroop(MbGame* game, int32_t troopNo, int32_t itemId, int32_t count) {
    if (!game || count <= 0 || GetItemKindSafe(itemId) == nullptr) return 0;
    if (!GetTroopDynInv(troopNo)) {
        return g_origGameAddItemsToTroop ? g_origGameAddItemsToTroop(game, troopNo, itemId, count) : 0;
    }
    return dyn_internal::AddNewItemsToTroopDynamic(troopNo, itemId, count);
}

int32_t HookGameRemoveItemsFromTroop(MbGame* game,
                                     int32_t troopNo,
                                     int32_t itemId,
                                     int32_t count,
                                     bool includeEquip,
                                     int32_t& outTotalValue) {
    outTotalValue = 0;
    if (!game || itemId < 0 || count <= 0) return 0;
    MbTroop* troop = game->getTroopSafe(troopNo);
    TroopDynInv* dyn = GetTroopDynInv(troopNo);
    if (!troop || !dyn) {
        return g_origGameRemoveItems ? g_origGameRemoveItems(game, troopNo, itemId, count, includeEquip, outTotalValue) : 0;
    }

    return RemoveItemsFromTroopStorage(*dyn, troop->equipment(), itemId, count,
                                       QueryEngineItemMeta, outTotalValue);
}

void HookGameEnsureTroopInvSpace(MbGame* /*game*/, int32_t /*troopNo*/, int32_t /*space*/) {
}

void HookGameAddMerchandiseToTroop(MbGame* game,
                                   int32_t itemType,
                                   int32_t count,
                                   int32_t troopNo,
                                   int32_t factionNo) {
    if (!game || count <= 0) return;
    TroopDynInv* dyn = GetTroopDynInv(troopNo);
    if (!dyn) {
        if (g_origGameAddMerch) g_origGameAddMerch(game, itemType, count, troopNo, factionNo);
        return;
    }

    const int32_t numKinds = GetNumItemKinds();
    MbItemKind* kinds = GetItemKinds();
    if (!kinds || numKinds <= 0) return;

    std::vector<int32_t> candIds;
    std::vector<float>   cumWeights;
    candIds.reserve(64);
    cumWeights.reserve(64);
    float totalWeight = 0.0f;

    for (int32_t id = 0; id < numKinds; ++id) {
        const MbItemKind& k = kinds[id];
        if (static_cast<int32_t>(k.itemType()) != itemType) continue;
        const uint64_t props = k.properties();
        if ((props & kItpUnique) != 0ULL) continue;
        if ((props & kItpMerchandise) == 0ULL) continue;

        if (factionNo >= 0) {
            const int32_t nf = k.numFactions();
            if (nf > 0) {
                bool found = false;
                const int32_t* facs = k.factions();
                for (int32_t f = 0; f < nf; ++f) {
                    if (facs[f] == factionNo) { found = true; break; }
                }
                if (!found) continue;
            }
        }

        const float w = static_cast<float>(k.abundance()) * k.abundanceFactor() * 0.01f;
        if (w <= 0.0f) continue;
        candIds.push_back(id);
        cumWeights.push_back(totalWeight);
        totalWeight += w;
    }

    if (candIds.empty() || totalWeight <= 0.0f) return;

    const float quality = game->merchantQuality();
    for (int32_t i = 0; i < count; ++i) {
        const float r = NextWseRandUnit() * totalWeight;
        size_t chosen = 0;
        for (size_t j = 1; j < cumWeights.size(); ++j) {
            if (r < cumWeights[j]) break;
            chosen = j;
        }

        MbItem it{candIds[chosen], 0};
        CallItemInitializeFlags(&it);
        CallItemSetModifierQuality(&it, quality);

        const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
        const int32_t qty = (meta.isConsumable() && g_config.stack_consumables_by_unit && meta.maxAmmo > 0)
                                ? meta.maxAmmo : 1;
        dyn->addItems(it.m_itemKindNo, it.m_itemFlags, qty, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }
    dyn->compactAndMerge(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
}

int32_t HookGameCountItemsOfTroop(MbGame* game, int32_t troopNo, int32_t itemId, bool includeEquip) {
    if (!game) return 0;
    MbTroop* troop = game->getTroopSafe(troopNo);
    TroopDynInv* dyn = GetTroopDynInv(troopNo);
    if (!troop || !dyn) {
        return g_origGameCountItems ? g_origGameCountItems(game, troopNo, itemId, includeEquip) : 0;
    }

    if (itemId == -1) {
        const int32_t vanillaCap = ComputeVanillaTroopCapacity(troop);
        return dyn->getFreeSlots(vanillaCap);
    }

    int64_t total = dyn->countByItemId(itemId);
    if (includeEquip) {
        for (int32_t s = 0; s < kNumEquipSlots; ++s) {
            if (troop->equipment().m_items[s].m_itemKindNo == itemId) {
                ++total;
            }
        }
    }
    return static_cast<int32_t>(std::min<int64_t>(total, std::numeric_limits<int32_t>::max()));
}

void HookMissionStoreInventory(MbMission* mission) {
    MbGame* game = GetGame();
    if (mission && game) {
        const int32_t playerNo = game->playerTroopNo();
        if (const TroopDynInv* playerDyn = GetTroopDynInv(playerNo)) {
            g_missionStartingInventory = *playerDyn;
        } else {
            g_missionStartingInventory.clear();
        }
    }
    if (g_origMissionStoreInv) {
        g_origMissionStoreInv(mission);
    }
    if (mission) {
        dyn_internal::ClearVanilla96Slots(mission->startingInventory());
    }
}

void HookMissionSynchInventory(MbMission* mission) {
    MbGame* game = GetGame();
    if (mission && game) {
        const int32_t playerNo = game->playerTroopNo();
        if (TroopDynInv* playerDyn = GetTroopDynInv(playerNo)) {
            *playerDyn = g_missionStartingInventory;
        }
    }
    if (g_origMissionSynchInv) {
        g_origMissionSynchInv(mission);
    }
    if (game) {
        if (MbTroop* p = game->getTroopSafe(game->playerTroopNo())) {
            dyn_internal::ClearVanilla96Slots(p->inventory());
        }
    }
}

void HookMissionReplaceInventoryItem(MbMission* mission, const MbItem* oldItem, const MbItem* newItem) {
    if (!mission || !oldItem || !newItem) return;

    const MbItemKind* oldKind = GetItemKindSafe(oldItem->m_itemKindNo);
    const bool oldProvidesAmmo = (oldKind && ProvidesAmmoType(oldKind->itemType()));

    for (int32_t s = 0; s < kNumEquipSlots; ++s) {
        MbItem& slot = mission->startingEquipment().m_items[s];
        if (MatchesMissionReplaceTarget(slot.m_itemKindNo, slot.m_itemFlags, *oldItem, oldProvidesAmmo)) {
            slot.m_itemKindNo = newItem->m_itemKindNo;
            slot.m_itemFlags  = 0;
            if (newItem->isValid() && GetItemKindSafe(newItem->m_itemKindNo) != nullptr) {
                CallItemInitializeFlags(&slot);
                const uint8_t newMod = newItem->getModifierRaw();
                if (newMod < kImodMaxCount) {
                    CallItemSetModifier(&slot, newMod);
                }
                const MbItemKind* k = GetItemKindSafe(newItem->m_itemKindNo);
                if (k && ProvidesAmmoType(k->itemType())) {
                    slot.m_itemFlags = (slot.m_itemFlags & 0xFFFFFF00U) | (newItem->m_itemFlags & 0xFFU);
                }
            }
            return;
        }
    }

    for (size_t i = 0; i < g_missionStartingInventory.entries.size(); ++i) {
        InvEntry& e = g_missionStartingInventory.entries[i];
        if (e.isEmpty()) continue;
        if (MatchesMissionReplaceTarget(e.item_id, e.item_flags, *oldItem, oldProvidesAmmo)) {
            e.quantity -= 1;
            if (e.quantity <= 0) {
                g_missionStartingInventory.clearSlotInPlace(static_cast<int32_t>(i));
            }
            if (newItem->isValid() && GetItemKindSafe(newItem->m_itemKindNo) != nullptr) {
                MbItem built{newItem->m_itemKindNo, 0};
                CallItemInitializeFlags(&built);
                const uint8_t newMod = newItem->getModifierRaw();
                if (newMod < kImodMaxCount) {
                    CallItemSetModifier(&built, newMod);
                }
                const MbItemKind* k = GetItemKindSafe(newItem->m_itemKindNo);
                if (k && ProvidesAmmoType(k->itemType())) {
                    built.m_itemFlags = (built.m_itemFlags & 0xFFFFFF00U) | (newItem->m_itemFlags & 0xFFU);
                } else if (k && UsesHitPointsLow16Type(k->itemType()) && newItem->getLow24() != 0) {
                    built.m_itemFlags = (built.m_itemFlags & 0xFF000000U) | (newItem->m_itemFlags & 0x00FFFFFFU);
                }
                g_missionStartingInventory.addItems(
                    built.m_itemKindNo, built.m_itemFlags, 1,
                    QueryEngineItemMeta, g_config.stack_consumables_by_unit);
            }
            return;
        }
    }
}

void HookMetaMissionPrepareEvent(void* metaMission) {
    if (g_origMetaPrepareEvent) {
        g_origMetaPrepareEvent(metaMission);
    }
    MbGame* game = GetGame();
    if (game) {
        if (TroopDynInv* tmpDyn = GetTroopDynInv(game->tempTroopNo())) {
            tmpDyn->clear();
        }
    }
}

void HookInventoryWindowOpen(MbInventoryWindow* win) {
    MbGame* game = GetGame();
    if (win && g_nextLootIsChest) {
        win->mode() = kInvModeChest;
        if (g_nextChestTroopNo >= 0) {
            win->otherTroopNo() = g_nextChestTroopNo;
        }
        g_nextLootIsChest  = false;
        g_nextChestTroopNo = -1;
    }

    if (game && win && g_config.use_dynamic_inventory) {
        if (win->mode() == kInvModeView || win->mode() == kInvModeEquipOther) {
            if (TroopDynInv* tmpDyn = GetTroopDynInv(game->tempTroopNo())) {
                tmpDyn->clear();
            }
        }
        if (MbTroop* pTroop = game->getTroopSafe(game->playerTroopNo())) {
            dyn_internal::AssertVanilla96Empty(pTroop->inventory(), "HookInventoryWindowOpen(player)");
        }
        if (TroopDynInv* pDyn = GetTroopDynInv(game->playerTroopNo())) {
            pDyn->compactAndMerge(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        }
        const int32_t otherNo = (win->mode() == kInvModeLoot) ? game->lootTroopNo() : win->otherTroopNo();
        if (otherNo >= 0) {
            if (MbTroop* oTroop = game->getTroopSafe(otherNo)) {
                dyn_internal::AssertVanilla96Empty(oTroop->inventory(), "HookInventoryWindowOpen(other)");
            }
            if (TroopDynInv* oDyn = GetTroopDynInv(otherNo)) {
                if (!GetInventoryLeftOrderedSlotsOverride().active) {
                    oDyn->compactAndMerge(QueryEngineItemMeta, g_config.stack_consumables_by_unit);
                }
            }
        }
    }

    if (g_config.use_list_inventory) {
        OnListWindowBeforeOpen(win);
    }

    if (g_origInvWindowOpen) {
        g_origInvWindowOpen(win);
    }

    if (g_config.use_list_inventory) {
        OnListWindowAfterOpen(win);
    }
}

void HookTroopRefillItems(MbTroop* troop, bool skipFirearms) {
    if (!troop) return;
    if (g_origTroopRefillItems) {
        g_origTroopRefillItems(troop, skipFirearms);
    }
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) return;

    for (auto& e : dyn->entries) {
        if (e.isEmpty()) continue;
        const ItemMeta meta = QueryEngineItemMeta(e.item_id, e.item_flags);
        RefillItemFlagsInPlace(e.item_id, e.item_flags, meta, skipFirearms);
    }
}

void HookTroopDischargeItems(MbTroop* troop) {
    if (!troop) return;
    if (g_origTroopDischargeItems) {
        g_origTroopDischargeItems(troop);
    }
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    if (!dyn) return;

    for (auto& e : dyn->entries) {
        if (e.isEmpty()) continue;
        const MbItemKind* k = GetItemKindSafe(e.item_id);
        if (!k) continue;
        const uint8_t t = k->itemType();
        if (t == kItemTypeCrossbow || t == kItemTypePistol || t == kItemTypeMusket) {
            e.item_flags &= 0xFFFFFF00U;
        }
    }
}

void HookGameRefillTroops(MbGame* game) {
    if (!game) return;
    const int32_t n = game->numTroops();
    const int32_t playerNo = game->playerTroopNo();
    for (int32_t i = 0; i < n; ++i) {
        MbTroop* t = game->getTroopSafe(i);
        if (!t) continue;
        HookTroopRefillItems(t, i == playerNo);
        HookTroopDischargeItems(t);
    }

    MbTroop* player = game->getTroopSafe(playerNo);
    TroopDynInv* pDyn = GetTroopDynInv(playerNo);
    if (!player || !pDyn) return;

    int32_t needed = 0;
    for (int32_t s = 0; s < kNumEquipSlots; ++s) {
        const MbItem& it = player->equipment().m_items[s];
        const MbItemKind* k = GetItemKindSafe(it.m_itemKindNo);
        if (k && (k->itemType() == kItemTypePistol || k->itemType() == kItemTypeMusket)) {
            needed += static_cast<int32_t>(it.getConsumedAmmo());
        }
    }
    for (const auto& e : pDyn->entries) {
        if (e.isEmpty()) continue;
        const MbItemKind* k = GetItemKindSafe(e.item_id);
        if (k && (k->itemType() == kItemTypePistol || k->itemType() == kItemTypeMusket)) {
            needed += static_cast<int32_t>(e.item_flags & 0xFFU) * e.quantity;
        }
    }
    if (needed <= 0) return;

    int32_t collected = 0;
    auto consumeBulletsFromInv = [&]() {
        std::vector<InvEntry> splitPartial;
        for (size_t i = 0; i < pDyn->entries.size() && needed > 0; ++i) {
            InvEntry& e = pDyn->entries[i];
            if (e.isEmpty()) continue;
            const MbItemKind* k = GetItemKindSafe(e.item_id);
            if (!k || k->itemType() != kItemTypeBullets) continue;

            while (e.quantity > 0 && needed > 0) {
                MbItem bag = e.toMbItem();
                const int32_t maxA = CallItemGetMaxAmmo(&bag);
                const int32_t used = static_cast<int32_t>(bag.getConsumedAmmo());
                const int32_t rem  = maxA - used;
                if (rem <= 0) {
                    e.quantity -= 1;
                    continue;
                }
                const int32_t take = std::min(rem, needed);
                collected += take;
                needed    -= take;
                const int32_t newUsed = used + take;
                e.quantity -= 1;
                if (newUsed < maxA) {
                    const uint32_t newFlags = (bag.m_itemFlags & 0xFFFFFF00U) | (static_cast<uint32_t>(newUsed) & 0xFFU);
                    splitPartial.push_back(InvEntry{bag.m_itemKindNo, newFlags, 1});
                }
            }
            if (e.quantity <= 0) {
                pDyn->clearSlotInPlace(static_cast<int32_t>(i));
            }
        }
        for (const auto& sp : splitPartial) {
            pDyn->addItems(sp.item_id, sp.item_flags, 1, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        }
    };
    consumeBulletsFromInv();

    for (int32_t s = 0; s < kNumEquipSlots && needed > 0; ++s) {
        MbItem& eq = player->equipment().m_items[s];
        const MbItemKind* k = GetItemKindSafe(eq.m_itemKindNo);
        if (!k || k->itemType() != kItemTypeBullets) continue;
        const int32_t maxA = CallItemGetMaxAmmo(&eq);
        const int32_t used = static_cast<int32_t>(eq.getConsumedAmmo());
        const int32_t rem  = maxA - used;
        const int32_t take = std::min(rem, needed);
        if (take > 0) {
            collected += take;
            needed    -= take;
            const int32_t newUsed = used + take;
            if (newUsed >= maxA) {
                eq = MbItem{-1, 0};
            } else {
                eq.m_itemFlags = (eq.m_itemFlags & 0xFFFFFF00U) | (static_cast<uint32_t>(newUsed) & 0xFFU);
            }
        }
    }

    for (int32_t s = 0; s < kNumEquipSlots && collected > 0; ++s) {
        MbItem& eq = player->equipment().m_items[s];
        const MbItemKind* k = GetItemKindSafe(eq.m_itemKindNo);
        if (!k || (k->itemType() != kItemTypePistol && k->itemType() != kItemTypeMusket)) continue;
        const int32_t used = static_cast<int32_t>(eq.getConsumedAmmo());
        const int32_t put  = std::min(used, collected);
        if (put > 0) {
            collected -= put;
            eq.m_itemFlags = (eq.m_itemFlags & 0xFFFFFF00U) | (static_cast<uint32_t>(used - put) & 0xFFU);
        }
    }

    std::vector<InvEntry> splitFirearms;
    for (size_t i = 0; i < pDyn->entries.size() && collected > 0; ++i) {
        InvEntry& e = pDyn->entries[i];
        if (e.isEmpty()) continue;
        const MbItemKind* k = GetItemKindSafe(e.item_id);
        if (!k || (k->itemType() != kItemTypePistol && k->itemType() != kItemTypeMusket)) continue;
        const int32_t used = static_cast<int32_t>(e.item_flags & 0xFFU);
        if (used <= 0) continue;

        if (e.quantity == 1) {
            const int32_t put = std::min(used, collected);
            collected -= put;
            e.item_flags = (e.item_flags & 0xFFFFFF00U) | (static_cast<uint32_t>(used - put) & 0xFFU);
        } else {
            while (e.quantity > 0 && collected > 0) {
                const int32_t put = std::min(used, collected);
                collected -= put;
                e.quantity -= 1;
                const uint32_t newFlags = (e.item_flags & 0xFFFFFF00U) | (static_cast<uint32_t>(used - put) & 0xFFU);
                splitFirearms.push_back(InvEntry{e.item_id, newFlags, 1});
            }
            if (e.quantity <= 0) {
                pDyn->clearSlotInPlace(static_cast<int32_t>(i));
            }
        }
    }
    for (const auto& sf : splitFirearms) {
        pDyn->addItems(sf.item_id, sf.item_flags, 1, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }
}

} // namespace

bool IsGameUnloading() {
    return g_isUnloading;
}

namespace dyn_internal {

bool InstallInvWindowOpenHook(HookInstallStats& stats) {
    const bool ok = InstallHookT("mbInventoryWindow::open", rva::mbInventoryWindow_open,
                                 prolog::mbInventoryWindow_open, sizeof(prolog::mbInventoryWindow_open),
                                 &HookInventoryWindowOpen, &g_origInvWindowOpen);
    stats.track("mbInventoryWindow::open", ok);
    return ok;
}

bool InstallGameUnloadHook(HookInstallStats& stats) {
    const bool ok = InstallHookT("mbGame::unload", rva::mbGame_unload,
                                 prolog::mbGame_unload, sizeof(prolog::mbGame_unload),
                                 &HookUnloadGame, &g_origUnloadGame);
    stats.track("mbGame::unload", ok);
    return ok;
}

void InstallDynamicGameHooks(HookInstallStats& stats, bool invOpenHooked, bool unloadHooked) {
    stats.track("mbGame::readTroops",
                InstallHookT("mbGame::readTroops", rva::mbGame_readTroops,
                             prolog::mbGame_readTroops, sizeof(prolog::mbGame_readTroops),
                             &HookReadTroops, &g_origReadTroops));
    if (!unloadHooked) {
        InstallGameUnloadHook(stats);
    }
    InstallSaveLoadMidHooks(stats);

    stats.track("mbGame::addItemToPlayer",
                InstallHookT("mbGame::addItemToPlayer", rva::mbGame_addItemToPlayer,
                             prolog::mbGame_addItemToPlayer, sizeof(prolog::mbGame_addItemToPlayer),
                             &HookGameAddItemToPlayer, &g_origGameAddItemToPlayer));
    stats.track("mbGame::addItemsToTroop",
                InstallHookT("mbGame::addItemsToTroop", rva::mbGame_addItemsToTroop,
                             prolog::mbGame_addItemsToTroop, sizeof(prolog::mbGame_addItemsToTroop),
                             &HookGameAddItemsToTroop, &g_origGameAddItemsToTroop));
    stats.track("mbGame::removeItemsFromTroop",
                InstallHookT("mbGame::removeItemsFromTroop", rva::mbGame_removeItemsFromTroop,
                             prolog::mbGame_removeItemsFromTroop, sizeof(prolog::mbGame_removeItemsFromTroop),
                             &HookGameRemoveItemsFromTroop, &g_origGameRemoveItems));
    stats.track("mbGame::ensureTroopInventorySpace",
                InstallHookT<GameEnsureSpaceFn>("mbGame::ensureTroopInventorySpace", rva::mbGame_ensureTroopInvSpace,
                                                prolog::mbGame_ensureTroopInvSpace, sizeof(prolog::mbGame_ensureTroopInvSpace),
                                                &HookGameEnsureTroopInvSpace));
    stats.track("mbGame::addMerchandiseToTroop",
                InstallHookT("mbGame::addMerchandiseToTroop", rva::mbGame_addMerchandiseToTroop,
                             prolog::mbGame_addMerchandiseToTroop, sizeof(prolog::mbGame_addMerchandiseToTroop),
                             &HookGameAddMerchandiseToTroop, &g_origGameAddMerch));
    stats.track("mbGame::countItemsOfTroop",
                InstallHookT("mbGame::countItemsOfTroop", rva::mbGame_countItemsOfTroop,
                             prolog::mbGame_countItemsOfTroop, sizeof(prolog::mbGame_countItemsOfTroop),
                             &HookGameCountItemsOfTroop, &g_origGameCountItems));

    stats.track("mbMission::storeInventory",
                InstallHookT("mbMission::storeInventory", rva::mbMission_storeInventory,
                             prolog::mbMission_storeInventory, sizeof(prolog::mbMission_storeInventory),
                             &HookMissionStoreInventory, &g_origMissionStoreInv));
    stats.track("mbMission::synchInventory",
                InstallHookT("mbMission::synchInventory", rva::mbMission_synchInventory,
                             prolog::mbMission_synchInventory, sizeof(prolog::mbMission_synchInventory),
                             &HookMissionSynchInventory, &g_origMissionSynchInv));
    stats.track("mbMission::replaceInventoryItem",
                InstallHookT<MissionReplaceItemFn>("mbMission::replaceInventoryItem", rva::mbMission_replaceInventoryItem,
                                                   prolog::mbMission_replaceInventoryItem, sizeof(prolog::mbMission_replaceInventoryItem),
                                                   &HookMissionReplaceInventoryItem));
    stats.track("mbMetaMission::prepareEvent",
                InstallHookT("mbMetaMission::prepareEvent", rva::mbMetaMission_prepareEvent,
                             prolog::mbMetaMission_prepareEvent, sizeof(prolog::mbMetaMission_prepareEvent),
                             &HookMetaMissionPrepareEvent, &g_origMetaPrepareEvent));
    if (!invOpenHooked) {
        InstallInvWindowOpenHook(stats);
    }
    InstallUpdateHourMidHook(stats);
    stats.track("mbGame::refillTroops",
                InstallHookT<GameRefillTroopsFn>("mbGame::refillTroops", rva::mbGame_refillTroops,
                                                 prolog::mbGame_refillTroops, sizeof(prolog::mbGame_refillTroops),
                                                 &HookGameRefillTroops));
    stats.track("mbTroop::refillItems",
                InstallHookT("mbTroop::refillItems", rva::mbTroop_refillItems,
                             prolog::mbTroop_refillItems, sizeof(prolog::mbTroop_refillItems),
                             &HookTroopRefillItems, &g_origTroopRefillItems));
    stats.track("mbTroop::dischargeItems",
                InstallHookT("mbTroop::dischargeItems", rva::mbTroop_dischargeItems,
                             prolog::mbTroop_dischargeItems, sizeof(prolog::mbTroop_dischargeItems),
                             &HookTroopDischargeItems, &g_origTroopDischargeItems));
}

void DisplayPlayerItemMessage(const char* locKey, int32_t itemId, int32_t count, uint32_t colorArgb) {
    if (!g_gameBase || !locKey) return;
    const MbItemKind* kind = GetItemKindSafe(itemId);
    if (!kind) return;

    using ItemNameFn = const RglString*(*)(const MbItemKind*);
    const RglString* nameRgl = GamePtr<ItemNameFn>(rva::mbItemKind_getName)(kind);
    const char* itemName = nameRgl ? nameRgl->c_str() : "";

    using CtorCstrFn = RglString*(*)(RglString*, const char*);
    using DtorFn     = void(*)(RglString*);
    using GetTextFn  = const RglString*(*)(const void*, const RglString*);
    using FormatFn   = RglString*(*)(RglString*, const char*, ...);
    using DisplayFn  = void(*)(const RglString*, uint32_t);

    RglString keyStr{};
    GamePtr<CtorCstrFn>(rva::rglString_ctorCstr)(&keyStr, locKey);
    const RglString* fmtRgl = GamePtr<GetTextFn>(rva::mbLanguageManager_getText)(
        GamePtr<const void*>(rva::g_languageManager), &keyStr);
    const char* fmt = fmtRgl ? fmtRgl->c_str() : "";

    RglString msgStr{};
    if (count > 0) {
        GamePtr<FormatFn>(rva::rglString_format)(&msgStr, fmt, count, itemName);
    } else {
        GamePtr<FormatFn>(rva::rglString_format)(&msgStr, fmt, itemName);
    }
    if (msgStr.m_length > 0) {
        GamePtr<DisplayFn>(rva::displayMessage)(&msgStr, colorArgb);
    }

    auto dtor = GamePtr<DtorFn>(rva::rglString_dtor);
    dtor(&msgStr);
    dtor(&keyStr);
}

int32_t AddNewItemsToTroopDynamic(int32_t troopNo,
                                  int32_t itemId,
                                  int32_t count,
                                  int32_t imod,
                                  int32_t* outTotalUnits) {
    if (outTotalUnits) *outTotalUnits = 0;
    if (count <= 0 || GetItemKindSafe(itemId) == nullptr) return 0;
    TroopDynInv* dyn = GetTroopDynInv(troopNo);
    if (!dyn) return 0;

    MbItem it{itemId, 0};
    CallItemInitializeFlags(&it);
    if (imod > 0 && imod < kImodMaxCount) {
        CallItemSetModifier(&it, imod);
    }
    const ItemMeta meta = QueryEngineItemMeta(it.m_itemKindNo, it.m_itemFlags);
    const int32_t unitMult = (meta.isConsumable() && g_config.stack_consumables_by_unit && meta.maxAmmo > 0)
                                 ? meta.maxAmmo : 1;
    const int32_t totalUnits = SaturatingMulI32(count, unitMult);
    if (outTotalUnits) *outTotalUnits = totalUnits;

    if (IsPreOpenOrderedNoMergeTroop(troopNo)) {
        const int32_t inserted = InsertOrderedDynInv(
            *dyn, it.m_itemKindNo, it.m_itemFlags, totalUnits, -1,
            QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        return (inserted > 0) ? count : 0;
    }
    const int32_t slot = dyn->addItems(
        it.m_itemKindNo, it.m_itemFlags, totalUnits,
        QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    return (slot >= 0) ? count : 0;
}

void AddItemToPlayerDynamic(MbGame* game, int32_t itemId, int32_t imod) {
    if (!game) return;
    int32_t qty = 0;
    if (AddNewItemsToTroopDynamic(game->playerTroopNo(), itemId, 1, imod, &qty) <= 0) {
        return;
    }
    if (game->showPlayerItemGainMessage() != 0) {
        if (qty > 1) {
            DisplayPlayerItemMessage("ui_got_number_value", itemId, qty, 0xFF80FF80U);
        } else {
            DisplayPlayerItemMessage("ui_got_item_value", itemId, 0, 0xFF80FF80U);
        }
    }
}

} // namespace dyn_internal

} // namespace wse2inv
