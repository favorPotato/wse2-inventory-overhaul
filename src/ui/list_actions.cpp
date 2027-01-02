#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/storage_adapter.hpp"

#include <algorithm>
#include <cstdio>
#include <memory>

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

int32_t QueryVanillaBuySellPrice(const MbItem& item, int32_t merchantTroopNo, bool isSelling,
                                 bool ignoreScripts, bool usePriceRate) {
    MbGame* game = GetGame();
    if (!game || !item.isValid()) return 0;
    using Fn = int32_t(*)(MbGame*, const MbItem*, int32_t, bool, bool, bool);
    const int32_t p = GamePtr<Fn>(rva::mbGame_getBuySellPrice)(
        game, &item, merchantTroopNo, isSelling, ignoreScripts, usePriceRate);
    return (p > 0) ? p : 0;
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

} // namespace

// ===========================================================================
// Authoritative Vanilla Pricing & Container Capacity Queries
// ===========================================================================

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

bool IsItemTransferBlocked(const ListWindowState& st, bool srcIsRightPane, bool dstIsRightPane,
                           int32_t itemId, uint8_t imod, uint8_t itemType) {
    if (st.originalMode == kInvModeChest && !dstIsRightPane &&
        itemType == kItemTypeHorse && !g_config.can_stash_horses) {
        return true;
    }
    if (st.originalMode == kInvModeTrade &&
        st.tradeLedger.isCrossImodGoodsBlocked(itemId, imod, itemType, srcIsRightPane)) {
        return true;
    }
    return false;
}

bool IsRowTransferBlocked(const ListWindowState& st,
                          const PaneState& srcPane,
                          const PaneState& dstPane,
                          const VisualItemRow& row) {
    return IsItemTransferBlocked(st, srcPane.isRightPane, dstPane.isRightPane,
                                 row.itemId, row.imod, row.itemType);
}

bool CanPlayerAffordTrade(const ListWindowState& st, MbInventoryWindow* win) {
    if (st.originalMode != kInvModeTrade || !win) return true;
    const int32_t net = win->totalCost();
    if (net >= 0) return true;
    MbGame* game = GetGame();
    const MbTroop* player = game ? game->getTroopSafe(game->playerTroopNo()) : nullptr;
    return !player || (-net) <= player->gold();
}

// ===========================================================================
// Core Transfer, Equip, Unequip & Batch Drawer Operations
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

    if (IsRowTransferBlocked(st, srcPane, dstPane, row)) {
        return 0;
    }

    const bool dstFinite = !g_config.use_dynamic_inventory;
    const int32_t dstFree = adapter->getFreeSlots(dstPane.troopNo);
    const TransferLimitResult limit = ComputeMaxTransferable(
        std::min(requestedQty, row.quantity),
        g_config.use_dynamic_inventory,
        dstFinite,
        dstFree,
        dstPane.isRightPane);
    const int32_t qty = limit.maxCount;
    if (qty <= 0) {
        if (!g_config.use_dynamic_inventory && ShouldNotifyCapacityFull(limit)) {
            ShowCapacityFullToast(st, win, limit.reason);
        }
        return 0;
    }

    const bool isTrade = (st.originalMode == kInvModeTrade);
    const bool isPlayerSelling = srcPane.isRightPane;
    const int32_t srcSlotIdx = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
    std::unique_ptr<StorageSnapshot> srcOrderedSnap;
    const bool hasSrcOrderedSnap = (srcOrdered && srcSlotIdx >= 0);
    if (hasSrcOrderedSnap) {
        srcOrderedSnap = std::make_unique<StorageSnapshot>(adapter->captureSnapshot(srcPane.troopNo));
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
            adapter->restoreSnapshot(srcPane.troopNo, *srcOrderedSnap);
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
    HideCapacityFullToast(st);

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
    const int32_t srcSlotIdx = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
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
            ShowCapacityFullToast(st, win, CapacityLimitReason::PlayerFull);
            return false;
        }
        std::unique_ptr<StorageSnapshot> srcOrderedSnap;
        const bool hasSrcOrderedSnap = (srcOrdered && srcSlotIdx >= 0);
        if (hasSrcOrderedSnap) {
            srcOrderedSnap = std::make_unique<StorageSnapshot>(adapter->captureSnapshot(srcPane.troopNo));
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
                adapter->restoreSnapshot(srcPane.troopNo, *srcOrderedSnap);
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

    if (srcOrdered && srcSlotIdx >= 0 && srcPane.selectedSlotIdx == srcSlotIdx && row.quantity <= 1) {
        srcPane.selectedSlotIdx = -1;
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
    const TransferLimitResult limit = ComputeMaxTransferable(
        1, g_config.use_dynamic_inventory, dstFinite,
        adapter->getFreeSlots(dstPane.troopNo), dstPane.isRightPane);
    if (limit.maxCount <= 0) {
        if (!g_config.use_dynamic_inventory && ShouldNotifyCapacityFull(limit)) {
            ShowCapacityFullToast(st, win, limit.reason);
        }
        return false;
    }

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
                SyncDrawerNumBoxText(d);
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
    if (lim.maxCount <= 0) {
        if (!g_config.use_dynamic_inventory && ShouldNotifyCapacityFull(lim)) {
            ShowCapacityFullToast(st, win, lim.reason);
        }
        return;
    }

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
        SyncDrawerNumBoxText(d);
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

} // namespace wse2inv::list_ui
