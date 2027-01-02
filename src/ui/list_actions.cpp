#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/lua_bridge.hpp"
#include "core/storage_adapter.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cstdio>

namespace wse2inv::list_ui {

namespace {

void FireTradePriceScript(int32_t itemId, bool isBuy, bool isReturnOrReclaim) {
    MbGame* game = GetGame();
    if (!game || itemId < 0) return;
    using ExecMappedFn = bool(*)(MbGame*, int32_t, int32_t, int32_t);
    const int32_t mappedId = isBuy ? 9 : 10;
    ScopedTradeSlotUndoGate gate;
    GamePtr<ExecMappedFn>(rva::mbGame_executeMappedScript)(game, mappedId, itemId, isReturnOrReclaim ? 1 : 0);
}

void DispatchTradePlanScripts(int32_t itemId, bool isBuy, const TradeStepPlan& plan) {
    for (int32_t i = 0; i < plan.scriptEventsReturn; ++i) {
        FireTradePriceScript(itemId, isBuy, true);
    }
    for (int32_t i = 0; i < plan.scriptEventsFresh; ++i) {
        FireTradePriceScript(itemId, isBuy, false);
    }
}

MbParty* GetMainPartySafe() {
    MbGame* game = GetGame();
    if (!game || !g_gameBase) return nullptr;
    const int32_t mainNo = game->mainPartyNo();
    void* hv = game->partiesHashVector();
    using FindPartyFn = int32_t(*)(void*, int32_t);
    const int32_t idx = GamePtr<FindPartyFn>(rva::rglHashVector_findParty)(hv, mainNo);
    if (idx < 0) return nullptr;
    uint8_t** blocks = *reinterpret_cast<uint8_t***>(reinterpret_cast<uint8_t*>(hv) + 0x138d8);
    if (!blocks) return nullptr;
    uint8_t* block = blocks[idx >> 4];
    if (!block) return nullptr;
    return reinterpret_cast<MbParty*>(block + static_cast<size_t>(idx & 0x0F) * MbParty::kStride);
}

CompanionSwitchPolicy QueryModCompanionSwitchPolicy(ListWindowState& st, int32_t troopNo, int32_t mode) {
    const LuaSwitchDecision luaDec = TryLuaCanSwitchInventoryTroop(troopNo, mode);
    if (luaDec == LuaSwitchDecision::Hidden)     return CompanionSwitchPolicy::Hidden;
    if (luaDec == LuaSwitchDecision::Restricted) return CompanionSwitchPolicy::Restricted;
    if (luaDec == LuaSwitchDecision::Allowed)    return CompanionSwitchPolicy::Allowed;
    if (st.scriptCanSwitch == -2) {
        st.scriptCanSwitch = FindModScriptByName("cf_wse_can_switch_inventory_troop");
    }
    if (st.scriptCanSwitch < 0) return CompanionSwitchPolicy::Allowed;
    int64_t reg0 = 1;
    const bool ok = CallModScriptPreservingState(st.scriptCanSwitch, troopNo, mode, &reg0);
    return ResolveCompanionSwitchPolicy(ok, reg0);
}

int32_t PickTargetEquipSlot(const MbTroop* centerTroop, const MbItem& item, int32_t preferredSlot) {
    if (!centerTroop || !item.isValid()) return -1;
    const MbItemKind* k = GetItemKindSafe(item.m_itemKindNo);
    if (!k) return -1;
    const uint8_t t = k->itemType();
    if (t == kItemTypeHeadArmor) return CallTroopCanEquipItemInSlot(centerTroop, &item, 4) ? 4 : -1;
    if (t == kItemTypeBodyArmor) return CallTroopCanEquipItemInSlot(centerTroop, &item, 5) ? 5 : -1;
    if (t == kItemTypeFootArmor) return CallTroopCanEquipItemInSlot(centerTroop, &item, 6) ? 6 : -1;
    if (t == kItemTypeHandArmor) return CallTroopCanEquipItemInSlot(centerTroop, &item, 7) ? 7 : -1;
    if (t == kItemTypeHorse)     return CallTroopCanEquipItemInSlot(centerTroop, &item, 8) ? 8 : -1;

    if (preferredSlot >= 0 && preferredSlot <= 3 && CallTroopCanEquipItemInSlot(centerTroop, &item, preferredSlot)) {
        return preferredSlot;
    }
    for (int32_t s = 0; s <= 3; ++s) {
        if (!centerTroop->equipment().m_items[s].isValid() && CallTroopCanEquipItemInSlot(centerTroop, &item, s)) {
            return s;
        }
    }
    const int32_t fallback = (preferredSlot >= 0 && preferredSlot <= 3) ? preferredSlot : 0;
    return CallTroopCanEquipItemInSlot(centerTroop, &item, fallback) ? fallback : -1;
}

std::wstring AnsiToWidePath(const std::string& ansiPath) {
    if (ansiPath.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_ACP, 0, ansiPath.data(), static_cast<int>(ansiPath.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_ACP, 0, ansiPath.data(), static_cast<int>(ansiPath.size()), wide.data(), needed);
    return wide;
}

} // namespace

// ===========================================================================
// Authoritative Vanilla Pricing & Container Capacity Queries
// ===========================================================================

int32_t QueryVanillaBuySellPrice(const MbItem& item, int32_t merchantTroopNo, bool isSelling,
                                 bool ignoreScripts, bool usePriceRate) {
    MbGame* game = GetGame();
    if (!game || !item.isValid()) return 0;
    using Fn = int32_t(*)(MbGame*, const MbItem*, int32_t, bool, bool, bool);
    const int32_t p = GamePtr<Fn>(rva::mbGame_getBuySellPrice)(
        game, &item, merchantTroopNo, isSelling, ignoreScripts, usePriceRate);
    return (p > 0) ? p : 0;
}

// Mirrors mbInventoryWindow::showItemTooltip (0x10bdb2..0x10bdec & 0x10bf20..0x10bf5a)
// identically for fresh (non-return) unit pricing in all 5 modes.
int32_t CalcFreshUnitPrice(MbInventoryWindow* win,
                           const MbItem& item, bool isRightPane,
                           bool isUnitConsumable, int32_t maxAmmo) {
    if (!win || !item.isValid()) return 0;
    const int32_t m = win->mode();
    const bool ignoreScripts =
        win->isMainPartyTroop() ||
        ((static_cast<uint32_t>(m - 1) <= 3U) && (m != kInvModeTrade));
    const bool usePriceRate = (m == kInvModeTrade);
    const int32_t merchantNo = win->otherTroopNo();

    const int32_t vanillaPack = QueryVanillaBuySellPrice(
        item, merchantNo, isRightPane, ignoreScripts, usePriceRate);

    if (isUnitConsumable && maxAmmo > 0) {
        return (vanillaPack <= 0) ? 0 : std::max(1, (vanillaPack + maxAmmo / 2) / maxAmmo);
    }
    return vanillaPack;
}

bool LeftContainerHasFiniteCapacity(const ListWindowState& st, MbInventoryWindow* win) {
    if (g_config.use_dynamic_inventory || !win) return false;
    const int32_t m = st.originalMode;
    if (m == kInvModeChest) return true;
    if (m == kInvModeLoot) {
        // Only treat hero/companion loot targets (not battlefield tempTroopNo loot pools) as finite containers.
        MbGame* game = GetGame();
        if (!game || st.leftPane.troopNo < 0 || st.leftPane.troopNo == game->tempTroopNo()) {
            return false;
        }
        const MbTroop* leftTroop = game->getTroopSafe(st.leftPane.troopNo);
        return leftTroop != nullptr && leftTroop->isHero();
    }
    return false;
}

bool IsRowTransferBlocked(const ListWindowState& st,
                          const PaneState& srcPane,
                          const PaneState& dstPane,
                          const VisualItemRow& row) {
    if (st.originalMode == kInvModeChest && !dstPane.isRightPane &&
        row.itemType == kItemTypeHorse && !g_config.can_stash_horses) {
        return true;
    }
    if (st.originalMode == kInvModeTrade &&
        st.tradeLedger.isCrossImodGoodsBlocked(row.itemId, row.imod, row.itemType, srcPane.isRightPane)) {
        return true;
    }
    return false;
}

bool CanPlayerAffordTrade(const ListWindowState& st, MbInventoryWindow* win) {
    if (st.originalMode != kInvModeTrade || !win) return true;
    const int32_t net = win->totalCost();
    if (net >= 0) return true;
    MbGame* game = GetGame();
    const MbTroop* player = game ? game->getTroopSafe(game->playerTroopNo()) : nullptr;
    return !player || (-net) <= player->gold();
}

int32_t CountDiscardPaneItems(const ListWindowState& st) {
    if (st.originalMode != kInvModeView && st.originalMode != kInvModeEquipOther) {
        return 0;
    }
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || st.leftPane.troopNo < 0) return 0;
    int64_t total = 0;
    adapter->forEachEntry(st.leftPane.troopNo, [&](int32_t, int32_t itemId, uint32_t, int32_t qty) {
        if (itemId >= 0 && qty > 0) {
            total += qty;
        }
    });
    return (total > INT32_MAX) ? INT32_MAX : static_cast<int32_t>(total);
}

// ===========================================================================
// Companion Enumeration, Mod Callbacks & Session Snapshots / Rollback
// ===========================================================================

void NotifyModStatusBarRefresh(ListWindowState& st, int32_t mode) {
    if (!g_config.use_dynamic_inventory) return;
    if (TryLuaStatusBarRefresh(st.centerTroopNo, mode, st.isBattleMode)) return;
    if (st.scriptStatusBar == -2) {
        st.scriptStatusBar = FindModScriptByName("wse_inventory_status_bar_refresh");
    }
    if (st.scriptStatusBar >= 0) {
        const int64_t params[3] = {
            static_cast<int64_t>(st.centerTroopNo),
            static_cast<int64_t>(mode),
            st.isBattleMode ? 1LL : 0LL,
        };
        CallModScriptPreservingState(st.scriptStatusBar, params, 3, nullptr);
    }
}

void NotifyModWindowClosed(ListWindowState& st,
                           int32_t centerTroopNo,
                           int32_t originalMode,
                           bool committed,
                           int32_t leftTroopNo) {
    if (!g_config.use_list_inventory || IsGameUnloading()) return;
    static bool s_inWindowClosed = false;
    if (s_inWindowClosed) return;
    struct ScopedClosedGuard {
        bool& flag;
        explicit ScopedClosedGuard(bool& f) : flag(f) { flag = true; }
        ~ScopedClosedGuard() { flag = false; }
    } closedGuard(s_inWindowClosed);

    if (TryLuaWindowClosed(centerTroopNo, originalMode, committed, leftTroopNo)) return;
    if (st.scriptWindowClosed == -2) {
        st.scriptWindowClosed = FindModScriptByName("wse_inventory_window_closed");
    }
    if (st.scriptWindowClosed >= 0) {
        const int64_t params[4] = {
            static_cast<int64_t>(centerTroopNo),
            static_cast<int64_t>(originalMode),
            committed ? 1LL : 0LL,
            static_cast<int64_t>(leftTroopNo),
        };
        CallModScriptPreservingState(st.scriptWindowClosed, params, 4, nullptr);
    }
}

void RebuildCompanionList(ListWindowState& st) {
    st.companions.clear();
    MbGame* game = GetGame();
    if (!game) return;

    auto addTroop = [&](int32_t troopNo, bool forceAllowed) {
        if (troopNo < 0) return;
        for (const auto& c : st.companions) {
            if (c.troopNo == troopNo) return;
        }
        const MbTroop* t = game->getTroopSafe(troopNo);
        if (!t) return;
        bool modRestricted = false;
        if (!forceAllowed && troopNo != game->playerTroopNo()) {
            const CompanionSwitchPolicy policy = QueryModCompanionSwitchPolicy(st, troopNo, st.originalMode);
            if (policy == CompanionSwitchPolicy::Hidden) {
                return;
            }
            modRestricted = (policy == CompanionSwitchPolicy::Restricted);
        }
        CompanionEntry ce{};
        ce.troopNo       = troopNo;
        ce.level         = t->level();
        ce.name          = GetTroopDisplayName(t);
        ce.modRestricted = modRestricted;
        st.companions.push_back(std::move(ce));
    };

    addTroop(game->playerTroopNo(), true);

    if (const MbParty* party = GetMainPartySafe()) {
        const MbPartyStack* stacks = party->stacks();
        const int32_t n = party->numStacks();
        for (int32_t i = 0; i < n && stacks; ++i) {
            if (stacks[i].isPrisoner()) break;
            const int32_t tNo = stacks[i].m_troopNo;
            const MbTroop* t = game->getTroopSafe(tNo);
            if (t && t->isHero()) {
                addTroop(tNo, false);
            }
        }
    }

    if (st.wasEquipOtherMode && st.originalOtherTroopNo >= 0) {
        addTroop(st.originalOtherTroopNo, true);
    }
}

void CaptureSessionSnapshots(ListWindowState& st) {
    st.snapshots.clear();
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    MbGame* game = GetGame();
    if (!adapter || !game) return;

    auto snapTroop = [&](int32_t troopNo) {
        if (troopNo < 0 || st.snapshots.find(troopNo) != st.snapshots.end()) return;
        st.snapshots.emplace(troopNo, adapter->captureSnapshot(troopNo));
    };

    snapTroop(game->playerTroopNo());
    snapTroop(st.leftPane.troopNo);
    snapTroop(st.originalOtherTroopNo);
    for (const auto& c : st.companions) {
        snapTroop(c.troopNo);
    }
}

void RollbackAllSessionChanges(ListWindowState& st, MbInventoryWindow* win) {
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (adapter) {
        for (const auto& kv : st.snapshots) {
            adapter->restoreSnapshot(kv.first, kv.second);
        }
    }
    st.slotUndo.rollbackAll([](void* slotsObj, int32_t slotNo, int64_t origVal) {
        RestoreOriginalMbSlot(slotsObj, slotNo, origVal);
    });
    st.tradeLedger.reset();
    st.incomingTracker.clear();
    if (win) {
        win->totalCost() = 0;
        RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    }
    CloseBatchDrawer(st.leftPane);
    CloseBatchDrawer(st.rightPane);
    CancelCustomDrag(st);
    st.charDragging                  = false;
    st.charDragRotated               = false;
    st.equipLmbDownSlot              = -1;
    st.leftPane.vScrollbar.dragging  = false;
    st.rightPane.vScrollbar.dragging = false;
    st.dropScrollbar.dragging        = false;
    st.dirtyRefresh = true;
}

// ===========================================================================
// Core Transfer, Equip, Unequip, Batch Drawer & Settlement Operations
// ===========================================================================

int32_t TransferRowItems(ListWindowState& st,
                         MbInventoryWindow* win,
                         PaneState& srcPane,
                         PaneState& dstPane,
                         const VisualItemRow& row,
                         int32_t requestedQty,
                         int32_t insertBeforeSlotIdx) {
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || !win || requestedQty <= 0) return 0;

    const bool srcOrdered = (!srcPane.isRightPane && st.leftOrderedSlots);
    const bool dstOrdered = (!dstPane.isRightPane && st.leftOrderedSlots);

    const bool dstFinite = !g_config.use_dynamic_inventory;
    const int32_t dstFree = adapter->getFreeSlots(dstPane.troopNo);
    const TransferLimitResult limit = ComputeMaxTransferable(
        std::min(requestedQty, row.quantity),
        g_config.use_dynamic_inventory,
        dstFinite,
        dstFree,
        dstPane.isRightPane);
    const int32_t qty = limit.maxCount;
    if (qty <= 0) return 0;

    if (IsRowTransferBlocked(st, srcPane, dstPane, row)) {
        return 0;
    }

    const bool isTrade = (st.originalMode == kInvModeTrade);
    const bool isPlayerSelling = srcPane.isRightPane;
    const int32_t srcSlotIdx = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
    StorageSnapshot srcOrderedSnap{};
    const bool hasSrcOrderedSnap = (srcOrdered && srcSlotIdx >= 0);
    if (hasSrcOrderedSnap) {
        srcOrderedSnap = adapter->captureSnapshot(srcPane.troopNo);
    }

    const int32_t actualMoved = hasSrcOrderedSnap
        ? adapter->removeFromSlot(srcPane.troopNo, srcSlotIdx, qty)
        : adapter->removeByExactKey(srcPane.troopNo, row.itemId, row.itemFlags, qty);
    if (actualMoved <= 0) {
        return 0;
    }
    const int32_t actualAdded = dstOrdered
        ? adapter->addItemsOrdered(dstPane.troopNo, row.itemId, row.itemFlags, actualMoved, insertBeforeSlotIdx)
        : adapter->addItems(dstPane.troopNo, row.itemId, row.itemFlags, actualMoved);
    if (actualAdded < actualMoved) {
        if (hasSrcOrderedSnap) {
            adapter->restoreSnapshot(srcPane.troopNo, srcOrderedSnap);
            if (actualAdded > 0) {
                adapter->removeFromSlot(srcPane.troopNo, srcSlotIdx, actualAdded);
            }
        } else {
            adapter->addItems(srcPane.troopNo, row.itemId, row.itemFlags, actualMoved - actualAdded);
        }
    }
    if (actualAdded <= 0) {
        return 0;
    }

    if (srcOrdered) {
        if (srcPane.selectedSlotIdx >= 0 && !row.sourceSlots.empty() &&
            srcPane.selectedSlotIdx == row.sourceSlots[0] && actualAdded >= row.quantity) {
            srcPane.selectedSlotIdx = -1;
        }
        st.incomingTracker.addToPane(true, row.exactKey64, actualAdded);
        dstPane.pendingScrollToBottom = true;
    } else if (dstOrdered) {
        st.incomingTracker.consumeFromPane(true, row.exactKey64, actualAdded);
    } else {
        st.incomingTracker.recordTransfer(srcPane.isRightPane, row.exactKey64, actualAdded);
        if (st.incomingTracker.getEntry(dstPane.isRightPane, row.exactKey64).qty > 0) {
            dstPane.pendingScrollToBottom = true;
        }
    }

    if (isTrade) {
        const MbItem item{row.itemId, row.itemFlags};
        int32_t vanillaPack = QueryVanillaBuySellPrice(item, st.leftPane.troopNo, isPlayerSelling, false, true);
        for (int32_t u = 0; u < actualAdded; ++u) {
            const TradeStepPlan plan = isPlayerSelling
                ? st.tradeLedger.recordSell(row.exactKey64, row.itemId, row.imod, row.itemType, 1,
                                            vanillaPack, row.isConsumableUnitStacked, row.maxAmmo)
                : st.tradeLedger.recordBuy(row.exactKey64, row.itemId, row.imod, row.itemType, 1,
                                           vanillaPack, row.isConsumableUnitStacked, row.maxAmmo);
            DispatchTradePlanScripts(row.itemId, !isPlayerSelling, plan);
            // Re-query vanilla price whenever a price adjustment script fired so batch
            // trades of dynamic-price goods match unit-by-unit vanilla totals exactly.
            if ((plan.scriptEventsReturn > 0 || plan.scriptEventsFresh > 0) && (u + 1 < actualAdded)) {
                vanillaPack = QueryVanillaBuySellPrice(item, st.leftPane.troopNo, isPlayerSelling, false, true);
            }
        }
        win->totalCost() = st.tradeLedger.totalCost();
    }

    st.dirtyRefresh = true;
    return actualAdded;
}

bool EquipRowToCenterTroop(ListWindowState& st,
                           MbInventoryWindow* win,
                           PaneState& srcPane,
                           const VisualItemRow& row,
                           int32_t explicitSlot) {
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    MbGame* game = GetGame();
    MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!adapter || !win || !centerTroop) return false;

    if (st.isBattleMode && row.itemType == kItemTypeHorse) return false;

    const MbItem item{row.itemId, row.itemFlags};
    const int32_t targetSlot = PickTargetEquipSlot(centerTroop, item, explicitSlot >= 0 ? explicitSlot : st.selectedEquipSlot);
    if (targetSlot < 0 || targetSlot >= 9) return false;
    if (st.isBattleMode && targetSlot == 8) return false;

    const MbItem displaced = centerTroop->equipment().m_items[targetSlot];

    const bool buyingFromMerchant = (!srcPane.isRightPane && st.originalMode == kInvModeTrade);
    const bool srcOrdered = (!srcPane.isRightPane && st.leftOrderedSlots);
    if (!buyingFromMerchant && srcPane.troopNo == st.centerTroopNo && !srcOrdered) {
        if (!adapter->equipByExactKey(st.centerTroopNo, row.itemId, row.itemFlags, targetSlot)) return false;
    } else {
        if (buyingFromMerchant &&
            st.tradeLedger.isCrossImodGoodsBlocked(row.itemId, row.imod, row.itemType, false)) {
            return false;
        }
        // Removing 1 item from player's own inventory guarantees 1 freed vanilla96 slot for a 1-for-1 companion swap.
        const bool freesPlayerSlot = (!buyingFromMerchant && srcPane.troopNo == st.rightPane.troopNo);
        if (displaced.isValid() && !g_config.use_dynamic_inventory && !freesPlayerSlot &&
            adapter->getFreeSlots(st.rightPane.troopNo) <= 0) {
            return false;
        }
        const int32_t srcSlotIdx = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
        StorageSnapshot srcOrderedSnap{};
        const bool hasSrcOrderedSnap = (srcOrdered && srcSlotIdx >= 0);
        if (hasSrcOrderedSnap) {
            srcOrderedSnap = adapter->captureSnapshot(srcPane.troopNo);
        }
        const int32_t removed = hasSrcOrderedSnap
            ? adapter->removeFromSlot(srcPane.troopNo, srcSlotIdx, 1)
            : adapter->removeByExactKey(srcPane.troopNo, row.itemId, row.itemFlags, 1);
        if (removed < 1) {
            return false;
        }
        if (displaced.isValid() &&
            adapter->addItems(st.rightPane.troopNo, displaced.m_itemKindNo, displaced.m_itemFlags, 1) < 1) {
            if (hasSrcOrderedSnap) {
                adapter->restoreSnapshot(srcPane.troopNo, srcOrderedSnap);
            } else {
                adapter->addItems(srcPane.troopNo, row.itemId, row.itemFlags, 1);
            }
            return false;
        }
        centerTroop->equipment().m_items[targetSlot] = item;
        if (buyingFromMerchant) {
            const int32_t vanillaPack = QueryVanillaBuySellPrice(item, st.leftPane.troopNo, false, false, true);
            const TradeStepPlan plan = st.tradeLedger.recordBuy(
                row.exactKey64, row.itemId, row.imod, row.itemType, 1,
                vanillaPack, row.isConsumableUnitStacked, row.maxAmmo);
            win->totalCost() = st.tradeLedger.totalCost();
            DispatchTradePlanScripts(row.itemId, true, plan);
        }
    }

    if (row.isSessionIncoming) {
        st.incomingTracker.consumeFromPane(srcPane.isRightPane, row.exactKey64, 1);
    }
    RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    st.dirtyRefresh = true;
    return true;
}

bool UnequipCenterSlotToPane(ListWindowState& st,
                             MbInventoryWindow* win,
                             int32_t equipSlot,
                             PaneState& dstPane) {
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    MbGame* game = GetGame();
    MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!adapter || !win || !centerTroop || equipSlot < 0 || equipSlot >= 9) return false;
    if (st.isBattleMode && equipSlot == 8) return false;

    MbItem& eq = centerTroop->equipment().m_items[equipSlot];
    if (!eq.isValid()) return false;

    const bool dstFinite = !g_config.use_dynamic_inventory;
    if (dstFinite && adapter->getFreeSlots(dstPane.troopNo) <= 0) return false;

    const MbItemKind* k = GetItemKindSafe(eq.m_itemKindNo);
    if (!k) return false;

    if (st.originalMode == kInvModeChest && !dstPane.isRightPane &&
        k->itemType() == kItemTypeHorse && !g_config.can_stash_horses) {
        return false;
    }

    const bool sellingToMerchant = (!dstPane.isRightPane && st.originalMode == kInvModeTrade);
    const MbItem movedEq = eq;
    if (sellingToMerchant && st.tradeLedger.isCrossImodGoodsBlocked(movedEq.m_itemKindNo, movedEq.getModifierRaw(), k->itemType(), true)) {
        return false;
    }

    const bool dstOrdered = (!dstPane.isRightPane && st.leftOrderedSlots);
    const int32_t added = dstOrdered
        ? adapter->addItemsOrdered(dstPane.troopNo, movedEq.m_itemKindNo, movedEq.m_itemFlags, 1, -1)
        : adapter->addItems(dstPane.troopNo, movedEq.m_itemKindNo, movedEq.m_itemFlags, 1);
    if (added < 1) {
        return false;
    }
    eq = MbItem{-1, 0};

    bool addLeftIncoming = !dstPane.isRightPane && !dstOrdered;
    if (sellingToMerchant) {
        const ItemMeta meta = QueryEngineItemMeta(movedEq.m_itemKindNo, movedEq.m_itemFlags);
        const int32_t vanillaPack = QueryVanillaBuySellPrice(movedEq, st.leftPane.troopNo, true, false, true);
        const TradeStepPlan plan = st.tradeLedger.recordSell(
            movedEq.exactKey64(), movedEq.m_itemKindNo, movedEq.getModifierRaw(), k->itemType(), 1,
            vanillaPack, false, meta.maxAmmo);
        win->totalCost() = st.tradeLedger.totalCost();
        DispatchTradePlanScripts(movedEq.m_itemKindNo, false, plan);
        // Only highlight in merchant incoming section when fresh units were sold (not pure return offset).
        addLeftIncoming = !dstOrdered && (plan.freshUnits > 0);
    }
    if (addLeftIncoming) {
        st.incomingTracker.addToPane(false, movedEq.exactKey64(), 1);
        dstPane.pendingScrollToBottom = true;
    }

    RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    st.dirtyRefresh = true;
    return true;
}

bool CanSwapWeaponSlots(const MbTroop* troop, int32_t slotA, int32_t slotB) {
    if (!troop || slotA < 0 || slotA > 3 || slotB < 0 || slotB > 3 || slotA == slotB) return false;
    const MbItem& itemA = troop->equipment().m_items[slotA];
    const MbItem& itemB = troop->equipment().m_items[slotB];
    if (!itemA.isValid()) return false;
    if (!CallTroopCanEquipItemInSlot(troop, &itemA, slotB)) return false;
    if (itemB.isValid() && !CallTroopCanEquipItemInSlot(troop, &itemB, slotA)) return false;
    return true;
}

bool SwapCenterWeaponSlots(ListWindowState& st, MbInventoryWindow* win, int32_t slotA, int32_t slotB) {
    if (!win) return false;
    MbGame* game = GetGame();
    MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!CanSwapWeaponSlots(centerTroop, slotA, slotB)) return false;

    MbItem& itemA = centerTroop->equipment().m_items[slotA];
    MbItem& itemB = centerTroop->equipment().m_items[slotB];
    std::swap(itemA, itemB);
    if (st.selectedEquipSlot == slotA) {
        st.selectedEquipSlot = slotB;
    } else if (st.selectedEquipSlot == slotB) {
        st.selectedEquipSlot = itemA.isValid() ? slotA : -1;
    }
    RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    st.dirtyRefresh = true;
    return true;
}

void CloseBatchDrawer(PaneState& pane) {
    auto& d = pane.drawer;
    d.visible             = false;
    d.prevNumFocus        = false;
    d.lmbDownInside       = false;
    d.targetSlotIdx       = -1;
    d.insertBeforeSlotIdx = -1;
    d.wheelAccum          = 0;
    if (d.numBox) {
        if (d.numBox->focused()) {
            d.numBox->loseFocus();
        }
        d.numBox->clearStates();
        d.numBox->hide();
    }
    if (d.bgPanel) d.bgPanel->hide();
    if (d.minusBtn) {
        d.minusBtn->clearStates();
        d.minusBtn->hide();
    }
    if (d.slider) {
        d.slider->clearStates();
        d.slider->hide();
    }
    if (d.plusBtn) {
        d.plusBtn->clearStates();
        d.plusBtn->hide();
    }
    if (d.confirmBtn) {
        d.confirmBtn->clearStates();
        d.confirmBtn->hide();
    }
}

void RefreshBatchDrawerLimits(ListWindowState& st, MbInventoryWindow* win, PaneState& pane) {
    auto& d = pane.drawer;
    if (!d.visible) return;
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || !win) {
        CloseBatchDrawer(pane);
        return;
    }

    const VisualItemRow* r = FindRowByKey(pane, d.targetKey64, d.targetIsIncoming, d.targetSlotIdx);
    PaneState& dstPane = pane.isRightPane ? st.leftPane : st.rightPane;
    if (!r || r->quantity <= 1 || IsRowTransferBlocked(st, pane, dstPane, *r)) {
        CloseBatchDrawer(pane);
        return;
    }

    const bool dstFinite = !g_config.use_dynamic_inventory;
    const auto lim = ComputeMaxTransferable(r->quantity, g_config.use_dynamic_inventory,
                                            dstFinite, adapter->getFreeSlots(dstPane.troopNo),
                                            dstPane.isRightPane);
    if (lim.maxCount <= 0) {
        CloseBatchDrawer(pane);
        return;
    }

    if (lim.maxCount != d.maxQty) {
        d.maxQty = lim.maxCount;
        d.curQty = ClampDrawerQuantity(d.curQty, d.maxQty);
        SyncDrawerSlider(d);
        if (d.numBox) {
            d.numBox->intValueMin() = 1;
            d.numBox->intValueMax() = (d.maxQty < INT32_MAX) ? (d.maxQty + 1) : INT32_MAX;
            if (!d.numBox->focused()) {
                char b[32]{};
                std::snprintf(b, sizeof(b), "%d", d.curQty);
                SetWidgetTextSafe(d.numBox, b);
            }
        }
    }
}

void OpenStackedBatchDrawer(ListWindowState& st, MbInventoryWindow* win, PaneState& pane,
                            const VisualItemRow& row, int32_t insertBeforeSlotIdx) {
    if (row.quantity <= 1) return;
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || !win) return;

    PaneState& dstPane = pane.isRightPane ? st.leftPane : st.rightPane;
    if (IsRowTransferBlocked(st, pane, dstPane, row)) return;

    const bool dstFinite = !g_config.use_dynamic_inventory;
    const auto lim = ComputeMaxTransferable(row.quantity, g_config.use_dynamic_inventory,
                                            dstFinite, adapter->getFreeSlots(dstPane.troopNo),
                                            dstPane.isRightPane);
    if (lim.maxCount <= 0) return;

    // Enforce single-drawer exclusivity across panes.
    CloseBatchDrawer(dstPane);

    auto& d = pane.drawer;
    d.visible             = true;
    d.prevNumFocus        = false;
    d.lmbDownInside       = false;
    d.wheelAccum          = 0;
    d.targetKey64         = row.exactKey64;
    d.targetIsIncoming    = row.isSessionIncoming;
    d.targetSlotIdx       = (pane.orderedSlotMode && !row.sourceSlots.empty()) ? row.sourceSlots[0] : -1;
    d.insertBeforeSlotIdx = insertBeforeSlotIdx;
    d.maxQty              = lim.maxCount;
    d.curQty              = lim.maxCount;

    // If the selected row is at the bottom-most visible slot, scroll down 1 so the inline
    // drawer opens directly beneath it inside the list viewport without covering the footer.
    for (int32_t idx = 0; idx < static_cast<int32_t>(pane.filteredRows.size()); ++idx) {
        const auto& fr = pane.filteredRows[static_cast<size_t>(idx)];
        if (IsSameRowIdentity(pane, fr, row.exactKey64, row.isSessionIncoming, d.targetSlotIdx)) {
            const int32_t rel = idx - pane.scrollTop;
            if (rel >= kViewportRows - 1) {
                pane.scrollTop = std::max(0, idx - (kViewportRows - 2));
            }
            break;
        }
    }

    SyncDrawerSlider(d);
    if (d.numBox) {
        if (d.numBox->focused()) {
            d.numBox->loseFocus();
        }
        d.numBox->intValueMin() = 1;
        d.numBox->intValueMax() = (d.maxQty < INT32_MAX) ? (d.maxQty + 1) : INT32_MAX;
        char b[32]{}; std::snprintf(b, sizeof(b), "%d", d.curQty);
        SetWidgetTextSafe(d.numBox, b);
    }

    if (d.confirmBtn) {
        std::string verb;
        if (!pane.isRightPane) {
            verb = (st.originalMode == kInvModeTrade) ? LocText("ui_inv_buy", "Buy")
                                                      : LocText("ui_take", "Take");
        } else {
            if (st.originalMode == kInvModeTrade) verb = LocText("ui_sell", "Sell");
            else if (st.originalMode == kInvModeChest) verb = LocText("ui_inv_store", "Store");
            else verb = LocText("ui_dump", "Discard");
        }
        const float confirmMaxW = std::max(0.040f, d.confirmBtn->upperRight().x - 0.008f);
        FitSingleLineTextToWidget(d.confirmBtn, TrimTrailingSpaces(verb), confirmMaxW, 0.0145f, 0.72f, GetAspectComp());
        CenterWidgetTextInk(d.confirmBtn, true, true);
    }
    st.dirtyRefresh = true;
}

void HideDragVisuals(ListWindowState& st) {
    if (st.dragGhostIcon)   st.dragGhostIcon->hide();
    if (st.dragPaneHiLeft)  st.dragPaneHiLeft->hide();
    if (st.dragPaneHiRight) st.dragPaneHiRight->hide();
    if (st.dragInsertBar)   st.dragInsertBar->hide();
    for (int s = 0; s < 9; ++s) {
        if (st.dragEquipHiFrames[s]) st.dragEquipHiFrames[s]->hide();
    }
}

void CancelCustomDrag(ListWindowState& st) {
    st.dragPending       = false;
    st.customDragging    = false;
    st.dragSourceSlotIdx   = -1;
    st.dragAutoScrollAccum = 0.0f;
    HideDragVisuals(st);
}

void CloseInventoryWindowCleanly(ListWindowState& st, MbInventoryWindow* win, bool committed) {
    if (!win) return;
    const int32_t centerTroopNo = st.centerTroopNo;
    const int32_t originalMode  = st.originalMode;
    const int32_t leftTroopNo   = st.leftPane.troopNo;
    auto blurIfFocused = [](RglTextBoxWidget* box) {
        if (box && box->focused()) {
            box->loseFocus();
        }
    };
    blurIfFocused(st.leftPane.searchBox);
    blurIfFocused(st.rightPane.searchBox);
    blurIfFocused(st.leftPane.drawer.numBox);
    blurIfFocused(st.rightPane.drawer.numBox);
    CancelCustomDrag(st);
    st.dragCancelledWhileHeld = false;
    ClearNativeTooltip();
    ClearHoverTooltipContext();
    RestoreNativeTooltipStyle();
    SetInventoryLeftTitleOverride("");
    SetInventoryLeftOrderedSlotsOverride(false);
    st.leftOrderedSlots         = false;
    st.leftPane.orderedSlotMode = false;
    st.leftPane.troopNo         = -1;
    if (st.wasEquipOtherMode) {
        win->otherTroopNo() = st.originalOtherTroopNo;
    }
    const int32_t srcWin = win->sourceWindowNo();
    st.windowOpen = false;
    st.clearWidgetsOnly();
    st.clearSessionBuffers();
    if (!IsGameUnloading()) {
        NotifyModWindowClosed(st, centerTroopNo, originalMode, committed, leftTroopNo);
    }
    if (srcWin == 100) {
        using RetConvFn = void(*)();
        GamePtr<RetConvFn>(rva::mbMeetingRedirector_return)();
    } else {
        using ChangeWinFn = void(*)(void*, int32_t);
        GamePtr<ChangeWinFn>(rva::mbGameScreen_changeWindow)(GamePtr<void*>(rva::g_gameScreen), srcWin);
    }
}

void CommitAndClose(ListWindowState& st, MbInventoryWindow* win) {
    MbGame* game = GetGame();
    if (!game || !win) return;

    const int32_t net = win->totalCost();
    const int32_t playerNo = game->playerTroopNo();
    MbTroop* player = game->getTroopSafe(playerNo);
    MbTroop* merchant = (st.originalMode == kInvModeTrade) ? game->getTroopSafe(st.leftPane.troopNo) : nullptr;

    if (st.originalMode == kInvModeTrade && player && merchant) {
        if (net < 0 && (-net) > player->gold()) {
            const std::string needStr = FormatCurrencyNative(-net);
            const std::string warnMsg = FormatLoc1Str("ui_you_dont_have_value", "You don't have %s.", needStr.c_str());
            if (st.paymentText) {
                const float payMaxW = std::max(0.080f, st.paymentText->upperRight().x - 0.004f);
                FitSingleLineTextToWidget(st.paymentText, warnMsg, payMaxW, 0.0156f, 0.76f, GetAspectComp());
                st.paymentText->setTextColor(kColorPayCrimson);
                CenterWidgetTextInk(st.paymentText, true, true);
                if (st.paymentBg) st.paymentBg->show();
                st.paymentText->show();
            }
            ShowNativeMessageOkDialog(warnMsg);
            return;
        }
        if (net > 0 && net > merchant->gold()) {
            ShowNativeMerchantCantAffordDialog(win, merchant, net);
            return;
        }
        if (net < 0) {
            using RemGoldFn = void(*)(MbGame*, int32_t, int32_t);
            GamePtr<RemGoldFn>(rva::mbGame_removeGold)(game, -net, playerNo);
            merchant->gold() += (-net);
        } else if (net > 0) {
            using AddGoldFn = void(*)(MbGame*, int32_t, int32_t);
            GamePtr<AddGoldFn>(rva::mbGame_addGold)(game, net, playerNo);
            merchant->gold() = std::max(0, merchant->gold() - net);
        }
    } else if (st.originalMode == kInvModeView || st.originalMode == kInvModeEquipOther) {
        const int32_t discardCount = CountDiscardPaneItems(st);
        if (discardCount > 0) {
            ShowNativeDiscardConfirmDialog(win, discardCount);
            return;
        }
    }

    win->totalCost() = 0;
    CloseInventoryWindowCleanly(st, win, true);
}

void SwitchCenterTroop(ListWindowState& st, MbInventoryWindow* win, int32_t newTroopNo) {
    if (st.isBattleMode || newTroopNo == st.centerTroopNo) return;
    for (const auto& c : st.companions) {
        if (c.troopNo == newTroopNo) {
            if (c.modRestricted) return;
            CancelCustomDrag(st);
            st.centerTroopNo          = newTroopNo;
            st.selectedEquipSlot      = -1;
            st.equipLmbDownSlot       = -1;
            st.dropdownOpen           = false;
            st.dropScrollbar.dragging = false;
            RefreshCenterCharacterImage(st, win, st.centerTroopNo);
            st.dirtyRefresh = true;
            return;
        }
    }
}

void AutoScrollDropdownToCurrent(ListWindowState& st) {
    const int32_t totalComp = static_cast<int32_t>(st.companions.size());
    const int32_t maxVis    = GetDropdownMaxVisible(st);
    const int32_t maxScroll = std::max(0, totalComp - maxVis);
    int32_t curIdx = 0;
    for (int32_t i = 0; i < totalComp; ++i) {
        if (st.companions[static_cast<size_t>(i)].troopNo == st.centerTroopNo) {
            curIdx = i;
            break;
        }
    }
    if (curIdx < st.dropdownScroll) {
        st.dropdownScroll = curIdx;
    } else if (curIdx >= st.dropdownScroll + maxVis) {
        st.dropdownScroll = curIdx - maxVis + 1;
    }
    st.dropdownScroll = std::clamp(st.dropdownScroll, 0, maxScroll);
}

// ===========================================================================
// Per-Save Lock Sidecar Persistence (<savegame_path>.locks, e.g. sg00.sav.locks)
// ===========================================================================

std::string QuerySavegamePathAnsi(int32_t slotNo) {
    if (!g_gameBase || slotNo < 0 || slotNo > 99) return {};
    RglString outStr{};
    using GetSavePathFn = RglString*(*)(RglString*, int32_t);
    GamePtr<GetSavePathFn>(rva::mbGetSavegamePath)(&outStr, slotNo);
    std::string result;
    if (outStr.m_buffer && outStr.m_length > 0) {
        result.assign(outStr.m_buffer, static_cast<size_t>(outStr.m_length));
    }
    using DtorFn = void(*)(RglString*);
    GamePtr<DtorFn>(rva::rglString_dtor)(&outStr);
    return result;
}

bool AnsiPathFileExists(const std::string& ansiPath) {
    const std::wstring wPath = AnsiToWidePath(ansiPath);
    if (wPath.empty()) return false;
    const DWORD attr = GetFileAttributesW(wPath.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void LoadLockSidecarFromPath(const std::string& locksPath, ItemLockSet& lockSet) {
    lockSet.clear();
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (wPath.empty()) return;
    HANDLE h = CreateFileW(
        wPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER fileSize{};
    if (GetFileSizeEx(h, &fileSize) && fileSize.QuadPart > 0 && fileSize.QuadPart < 1024 * 1024) {
        const DWORD sz = static_cast<DWORD>(fileSize.QuadPart);
        std::string buf(sz, '\0');
        DWORD readBytes = 0;
        if (ReadFile(h, buf.data(), sz, &readBytes, nullptr)) {
            buf.resize(readBytes);
            lockSet.deserializeText(buf);
        }
    }
    CloseHandle(h);
}

void DeleteLockSidecarAtPath(const std::string& locksPath) {
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (!wPath.empty()) {
        DeleteFileW(wPath.c_str());
    }
}

void SaveOrDeleteLockSidecarAtPath(const std::string& locksPath, const ItemLockSet& lockSet) {
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (wPath.empty()) return;
    if (lockSet.empty()) {
        DeleteFileW(wPath.c_str());
        return;
    }
    const std::string data = lockSet.serializeText();
    const std::wstring tmpPath = wPath + L".tmp";
    HANDLE h = CreateFileW(
        tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const BOOL wroteOk = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
                         written == static_cast<DWORD>(data.size());
    const BOOL flushedOk = wroteOk && FlushFileBuffers(h);
    CloseHandle(h);
    if (!flushedOk ||
        !MoveFileExW(tmpPath.c_str(), wPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
    }
}

} // namespace wse2inv::list_ui
