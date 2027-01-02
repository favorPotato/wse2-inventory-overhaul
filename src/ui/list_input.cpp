#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/lua_bridge.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace wse2inv::list_ui {

namespace {

void DrainWidgetStates(RglWidget* wgt) {
    if (wgt) {
        wgt->clearStates();
    }
}

void CommitDrawerNumBoxText(BatchDrawerWidgets& d) {
    if (!d.numBox) return;
    const int32_t parsed = std::atoi(d.numBox->textRef().c_str());
    d.curQty = ClampDrawerQuantity(parsed, d.maxQty);
    SyncDrawerNumBoxAndSlider(d);
}

void DrainDrawerStates(BatchDrawerWidgets& d, bool blurNumBox) {
    DrainWidgetStates(d.minusBtn);
    DrainWidgetStates(d.plusBtn);
    DrainWidgetStates(d.slider);
    DrainWidgetStates(d.confirmBtn);
    if (d.numBox) {
        if (blurNumBox && d.numBox->focused()) {
            CommitDrawerNumBoxText(d);
            d.numBox->loseFocus();
            d.prevNumFocus = false;
        }
        d.numBox->clearStates();
    }
}

void DrainPaneRowStates(PaneState& pane) {
    for (int i = 0; i < kViewportRows; ++i) {
        DrainWidgetStates(pane.rows[i].hitBtn);
        DrainWidgetStates(pane.rows[i].arrowBtn);
        DrainWidgetStates(pane.rows[i].lockBtn);
    }
}

void DrainPaneHeaderStates(PaneState& pane) {
    for (int i = 0; i < kNumCategories; ++i) {
        DrainWidgetStates(pane.catBtns[i]);
    }
    DrainWidgetStates(pane.batchBtn);
    DrainWidgetStates(pane.searchClearBtn);
    DrainWidgetStates(pane.colTypeBtn);
    DrainWidgetStates(pane.colItemBtn);
    DrainWidgetStates(pane.colQtyBtn);
    DrainWidgetStates(pane.colPriceBtn);
    DrainWidgetStates(pane.colWeightBtn);
}

OrderedDropBandResult ComputeLeftOrderedDropTarget(const ListWindowState& st,
                                                   const RglVector2& cursor) {
    if (!st.leftOrderedSlots) return OrderedDropBandResult{};
    const PaneState& lp = st.leftPane;
    std::vector<OrderedDropRowBand> bands;
    bands.reserve(kViewportRows);
    for (int32_t i = 0; i < kViewportRows; ++i) {
        const RowWidgetSlot& s = lp.rows[i];
        if (!s.boundValid) continue;
        const int32_t dataIdx = lp.scrollTop + i;
        if (dataIdx < 0 || dataIdx >= static_cast<int32_t>(lp.filteredRows.size())) continue;
        const VisualItemRow& row = lp.filteredRows[static_cast<size_t>(dataIdx)];
        const int32_t rowSlot = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
        bands.push_back(OrderedDropRowBand{rowSlot, s.y, s.h});
    }
    const bool samePane = !st.dragFromRightPane && !st.dragFromEquipSlot;
    int32_t lastOrderedSlotIdx = -1;
    if (!lp.allRows.empty() && !lp.allRows.back().sourceSlots.empty()) {
        lastOrderedSlotIdx = lp.allRows.back().sourceSlots[0];
    }
    return ResolveOrderedListDropTarget(
        cursor.x, cursor.y,
        lp.innerX, lp.innerW, kListBotY, kListTopY,
        bands, samePane, st.dragSourceSlotIdx, lastOrderedSlotIdx);
}

} // namespace

// ===========================================================================
// Per-Frame Input, Search, Drawer, Drag & Tooltip Dispatch
// ===========================================================================

void ProcessPaneInput(ListWindowState& st, PaneState& pane, PaneState& oppPane,
                      MbInventoryWindow* win, const RglInputManager* input,
                      const RglVector2& cursor, int32_t scrollDelta,
                      bool& ioEscConsumed, bool& ioAnySbConsumed,
                      bool& ioDrawerInteracted) {
    const bool altDown   = input->keyDown(kKeyLAlt)   || input->keyDown(kKeyRAlt);
    const bool shiftDown = input->keyDown(kKeyLShift) || input->keyDown(kKeyRShift);
    const bool ctrlDown  = input->keyDown(kKeyLCtrl)  || input->keyDown(kKeyRCtrl);
    const bool overHelp  = IsCursorOverHelp(st, cursor);

    if (!pane.isRightPane) {
        st.anySearchFocusedThisFrame =
            st.leftPane.prevSearchFocus ||
            st.rightPane.prevSearchFocus ||
            (st.leftPane.searchBox && st.leftPane.searchBox->focused()) ||
            (st.rightPane.searchBox && st.rightPane.searchBox->focused());
    }

    if (overHelp) {
        DrainPaneHeaderStates(pane);
    }

    // 1. Category tabs
    if (!overHelp) {
        for (int i = 0; i < kNumCategories; ++i) {
            if (pane.catBtns[i] && pane.catBtns[i]->checkState(kWidgetStateTriggered)) {
                pane.category = static_cast<UiCategory>(i);
                pane.scrollTop = 0;
                CloseBatchDrawer(pane);
                st.dirtyRefresh = true;
            }
        }
    }

    // 2. Top-header >> / << Batch Transfer Button
    if (!overHelp && pane.batchBtnEnabled && pane.batchBtn && pane.batchBtn->checkState(kWidgetStateTriggered)) {
        const auto indices = CollectBatchTransferableIndices(pane.filteredRows, pane.isRightPane, &st.lockSet);
        std::vector<VisualItemRow> batch;
        batch.reserve(indices.size());
        for (size_t idx : indices) batch.push_back(pane.filteredRows[idx]);
        IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
        for (const auto& r : batch) {
            if (IsRowTransferBlocked(st, pane, oppPane, r)) {
                continue;
            }
            if (TransferRowItems(st, win, pane, oppPane, r, r.quantity) <= 0 &&
                !g_config.use_dynamic_inventory &&
                (!adapter || adapter->getFreeSlots(oppPane.troopNo) <= 0)) {
                break;
            }
        }
        CloseBatchDrawer(pane);
    }

    // 3. Search clear 'x' button & Search box live text + Esc blur-first
    if (!overHelp && pane.searchClearBtn && pane.searchClearBtn->checkState(kWidgetStateTriggered)) {
        pane.searchText.clear();
        pane.scrollTop = 0;
        CloseBatchDrawer(pane);
        if (pane.searchBox) {
            SetWidgetTextSafe(pane.searchBox, "");
            if (pane.searchBox->focused()) {
                pane.searchBox->loseFocus();
            }
        }
        st.dirtyRefresh = true;
    }

    if (pane.searchBox) {
        if (!overHelp && input->keyClicked(kKeyLmb)) {
            const bool onLeftPad = IsPointInRect(cursor, pane.innerX, kSearchY,
                                                 std::max(0.0f, pane.searchInputStartX - pane.innerX), kSearchH);
            const bool onHiddenClearStrip = pane.searchText.empty() &&
                IsPointInRect(cursor, pane.innerX + pane.innerW - 0.020f, kSearchY, 0.020f, kSearchH);
            if (onLeftPad || onHiddenClearStrip) {
                pane.searchBox->obtainFocus();
            }
        }
        bool focused = pane.searchBox->focused();
        if (overHelp && !pane.prevSearchFocus && focused) {
            pane.searchBox->loseFocus();
            focused = false;
        }
        const bool hadSearchFocus = pane.prevSearchFocus || focused;
        if (focused != pane.prevSearchFocus && pane.searchHint) {
            if (pane.searchText.empty() && !focused) pane.searchHint->show();
            else pane.searchHint->hide();
        }
        if (hadSearchFocus && input->keyClicked(kKeyEsc)) {
            if (focused) {
                pane.searchBox->loseFocus();
                focused = false;
                if (pane.searchHint && pane.searchText.empty()) {
                    pane.searchHint->show();
                }
            }
            ioEscConsumed = true;
        }
        const std::string curTxt = pane.searchBox->textRef().c_str();
        if (curTxt != pane.searchText) {
            pane.searchText = curTxt;
            pane.scrollTop = 0;
            CloseBatchDrawer(pane);
            st.dirtyRefresh = true;
        }
        pane.prevSearchFocus = focused;
    }

    // 4. Sort header clicks (5 dimensions asc/desc; disabled in ordered-slot mode)
    auto checkSortBtn = [&](RglSimpleButtonWidget* btn, UiSortKey key) {
        if (!btn) return;
        if (pane.orderedSlotMode) {
            DrainWidgetStates(btn);
            return;
        }
        if (!overHelp && btn->checkState(kWidgetStateTriggered)) {
            if (pane.sortKey == key) pane.sortAsc = !pane.sortAsc;
            else {
                pane.sortKey = key;
                pane.sortAsc = (key == UiSortKey::Type || key == UiSortKey::Name);
            }
            pane.scrollTop = 0;
            CloseBatchDrawer(pane);
            st.dirtyRefresh = true;
        }
    };
    checkSortBtn(pane.colTypeBtn,   UiSortKey::Type);
    checkSortBtn(pane.colItemBtn,   UiSortKey::Name);
    checkSortBtn(pane.colQtyBtn,    UiSortKey::Quantity);
    checkSortBtn(pane.colPriceBtn,  UiSortKey::Price);
    checkSortBtn(pane.colWeightBtn, UiSortKey::Weight);

    // Compute drawer visibility / hit region BEFORE wheel & scrollbar routing
    const bool drawerShown = pane.drawer.visible && pane.drawer.bgPanel && !pane.drawer.bgPanel->isHidden();
    const bool overDrawer  = drawerShown && !overHelp &&
                             IsPointInRect(cursor, pane.drawer.x, pane.drawer.y, pane.drawer.w, pane.drawer.h);

    // 5. Mouse wheel routing: step quantity over open drawer; otherwise scroll pane (3 rows/notch)
    if (overDrawer && scrollDelta != 0) {
        auto& d = pane.drawer;
        if (d.numBox && d.numBox->focused()) {
            const int32_t parsed = std::atoi(d.numBox->textRef().c_str());
            d.curQty = ClampDrawerQuantity(parsed, d.maxQty);
        }
        const int32_t qtyDelta = ConsumeWheelNotches(d.wheelAccum, scrollDelta, shiftDown ? 10 : 1);
        if (qtyDelta != 0) {
            d.curQty = ClampDrawerQuantity(d.curQty + qtyDelta, d.maxQty);
            SyncDrawerNumBoxAndSlider(d);
        }
    } else if (!overHelp && scrollDelta != 0 && IsPointInRect(cursor, pane.paneX, kWinBotY, pane.paneW, kWinH)) {
        const int32_t maxTop = GetPaneScrollMetrics(pane).maxTop;
        if (maxTop <= 0) {
            pane.wheelAccum = 0;
        } else {
            const int32_t rowDelta = ConsumeWheelNotches(pane.wheelAccum, scrollDelta, 3);
            if (rowDelta != 0) {
                pane.scrollTop = std::clamp(pane.scrollTop - rowDelta, 0, maxTop);
                st.dirtyRefresh = true;
            }
        }
    }

    // 6. Self-drawn slim scrollbar click & drag sync
    const bool otherSbDragging = oppPane.vScrollbar.dragging || st.dropScrollbar.dragging ||
                                 (ioAnySbConsumed && !pane.vScrollbar.dragging);
    bool sbConsumed = otherSbDragging;
    {
        const int32_t maxTop = GetPaneScrollMetrics(pane).maxTop;
        const bool allowSb = !overHelp && !overDrawer && !st.customDragging && !st.charDragging && !otherSbDragging;
        bool ownConsumed = false;
        if (ProcessSlimScrollbarInput(pane.vScrollbar, input, cursor, pane.scrollTop, maxTop,
                                      kColorScrollThumb, kColorScrollThumbHover, ownConsumed, allowSb)) {
            st.dirtyRefresh = true;
        }
        if (ownConsumed) {
            ioAnySbConsumed = true;
        }
        sbConsumed = sbConsumed || ownConsumed;
    }

    // 7. Stacked-only inline batch drawer interaction (- | slider | + | numeric box | confirm)
    if (drawerShown) {
        auto& d = pane.drawer;
        if (overHelp) {
            d.lmbDownInside = false;
            DrainDrawerStates(d, true);
        } else {
            if (overDrawer && input->keyClicked(kKeyLmb)) {
                d.lmbDownInside = true;
            }
            if (d.lmbDownInside || (overDrawer && input->keyReleased(kKeyLmb))) {
                ioDrawerInteracted = true;
            }
            if (!input->keyDown(kKeyLmb)) {
                d.lmbDownInside = false;
            }

            auto executeDrawerConfirm = [&]() {
                if (const VisualItemRow* r = FindRowByKey(pane, d.targetKey64, d.targetIsIncoming, d.targetSlotIdx)) {
                    const VisualItemRow copy = *r;
                    TransferRowItems(st, win, pane, oppPane, copy, d.curQty, d.insertBeforeSlotIdx);
                }
                CloseBatchDrawer(pane);
                ioDrawerInteracted = true;
                st.dirtyRefresh = true;
            };

            const bool anySearchFocused =
                st.anySearchFocusedThisFrame ||
                (st.leftPane.searchBox && st.leftPane.searchBox->focused()) ||
                (st.rightPane.searchBox && st.rightPane.searchBox->focused());

            // Parse numBox focus/Esc/Enter BEFORE +/-/slider/confirm so typed numbers are never lost.
            bool drawerClosedThisFrame = false;
            if (d.numBox) {
                const bool curFocus      = d.numBox->focused();
                const bool wasNumFocused = curFocus || d.prevNumFocus;
                const bool numTrig       = d.numBox->checkState(kWidgetStateTriggered);
                const bool enterKey      = input->keyClicked(kKeyReturn) || input->keyClicked(kKeyNumpadEnter);

                if (wasNumFocused && input->keyClicked(kKeyEsc)) {
                    SyncDrawerNumBoxAndSlider(d);
                    if (curFocus) {
                        d.numBox->loseFocus();
                    }
                    d.prevNumFocus = false;
                    ioEscConsumed = true;
                } else if (!anySearchFocused && (enterKey || (curFocus && numTrig))) {
                    if (wasNumFocused) {
                        CommitDrawerNumBoxText(d);
                    }
                    executeDrawerConfirm();
                    drawerClosedThisFrame = true;
                } else {
                    if (d.prevNumFocus && !curFocus) {
                        CommitDrawerNumBoxText(d);
                    }
                    d.prevNumFocus = d.numBox->focused();
                }
            } else if (!anySearchFocused && (input->keyClicked(kKeyReturn) || input->keyClicked(kKeyNumpadEnter))) {
                executeDrawerConfirm();
                drawerClosedThisFrame = true;
            }

            if (!drawerClosedThisFrame) {
                auto stepDrawerQty = [&](int32_t delta) {
                    if (d.numBox && d.numBox->focused()) {
                        CommitDrawerNumBoxText(d);
                        d.numBox->loseFocus();
                        d.prevNumFocus = false;
                    }
                    d.curQty = ClampDrawerQuantity(d.curQty + delta, d.maxQty);
                    SyncDrawerNumBoxAndSlider(d);
                    ioDrawerInteracted = true;
                };
                if (d.minusBtn && d.minusBtn->checkState(kWidgetStateTriggered)) {
                    stepDrawerQty(-1);
                }
                if (d.plusBtn && d.plusBtn->checkState(kWidgetStateTriggered)) {
                    stepDrawerQty(+1);
                }
                if (d.slider && d.slider->checkState(kWidgetStateTriggered)) {
                    if (d.numBox && d.numBox->focused()) {
                        d.numBox->loseFocus();
                        d.prevNumFocus = false;
                    }
                    using GetPctFn = float(*)(RglSliderWidget*);
                    const float pct = GamePtr<GetPctFn>(rva::rglSlider_getPercentage)(d.slider);
                    d.curQty = SliderPercentToQuantity(pct, d.maxQty);
                    char b[32]{};
                    std::snprintf(b, sizeof(b), "%d", d.curQty);
                    SetWidgetTextSafe(d.numBox, b);
                    ioDrawerInteracted = true;
                }
                if (d.confirmBtn && d.confirmBtn->checkState(kWidgetStateTriggered)) {
                    if (d.numBox && d.numBox->focused()) {
                        CommitDrawerNumBoxText(d);
                    }
                    executeDrawerConfirm();
                }
            }
        }
    } else if (pane.drawer.visible) {
        DrainDrawerStates(pane.drawer, true);
    }

    // 8. Lightweight O(1) hover tracking
    int32_t newHoveredRow = -1;
    if (!overDrawer && !overHelp && !sbConsumed && !st.customDragging) {
        const PaneColumnGeom& g = pane.colGeom;
        for (int32_t i = 0; i < kViewportRows; ++i) {
            const RowWidgetSlot& slot = pane.rows[i];
            if (!slot.boundValid) continue;
            if (IsPointInRect(cursor, g.hoverMinX, slot.y, g.hoverMaxX - g.hoverMinX, slot.h)) {
                newHoveredRow = i;
                break;
            }
        }
    }
    if (newHoveredRow != pane.hoveredRowIdx) {
        if (pane.hoveredRowIdx >= 0) ApplyRowHoverVisual(pane, pane.hoveredRowIdx, false);
        if (newHoveredRow >= 0)      ApplyRowHoverVisual(pane, newHoveredRow, true);
        pane.hoveredRowIdx = newHoveredRow;
    }

    // 9. Pooled row interactions
    if (overDrawer || overHelp || sbConsumed) {
        DrainPaneRowStates(pane);
        if (!input->keyDown(kKeyLmb)) {
            pane.subControlLmbDown = false;
        }
        return;
    }

    for (int i = 0; i < kViewportRows; ++i) {
        RowWidgetSlot& slot = pane.rows[i];
        if (!slot.boundValid) continue;
        const int32_t dataIdx = pane.scrollTop + i;
        if (dataIdx >= static_cast<int32_t>(pane.filteredRows.size())) continue;
        const VisualItemRow rowCopy = pane.filteredRows[static_cast<size_t>(dataIdx)];

        const bool onLockBadge = pane.isRightPane && slot.lockBtn && !slot.lockBtn->isHidden() &&
                                 IsPointInRect(cursor, slot.lockBtn->absPos().x, slot.lockBtn->absPos().y,
                                               slot.lockW, slot.lockH);
        const bool onArrowStrip = slot.arrowBtn && !slot.arrowBtn->isHidden() &&
                                  IsPointInRect(cursor, slot.arrowBtn->absPos().x, slot.arrowBtn->absPos().y,
                                                slot.arrowW, slot.arrowH);

        if ((onLockBadge || onArrowStrip) && input->keyClicked(kKeyLmb)) {
            pane.subControlLmbDown = true;
        }

        if (pane.isRightPane && slot.lockBtn && slot.lockBtn->checkState(kWidgetStateTriggered)) {
            DrainWidgetStates(slot.hitBtn);
            if (!st.customDragging && !st.dragCancelledWhileHeld) {
                st.lockSet.toggle(rowCopy.itemId, rowCopy.imod);
                st.dirtyRefresh = true;
            }
            continue;
        }

        if (slot.arrowBtn && slot.arrowBtn->checkState(kWidgetStateTriggered)) {
            DrainWidgetStates(slot.hitBtn);
            if (!st.customDragging && !st.dragCancelledWhileHeld) {
                int32_t transferQty = 1;
                if (ctrlDown)       transferQty = rowCopy.quantity;
                else if (shiftDown) transferQty = std::min(10, rowCopy.quantity);
                else if (altDown)   transferQty = 1;
                TransferRowItems(st, win, pane, oppPane, rowCopy, transferQty);
            }
            continue;
        }

        if (onLockBadge || onArrowStrip) {
            DrainWidgetStates(slot.hitBtn);
            continue;
        }

        // Cursor-proximity item tooltip + active companion requirement checks (suppressed while dragging)
        if (i == newHoveredRow && !st.customDragging) {
            const MbItem item{rowCopy.itemId, rowCopy.itemFlags};
            UpdateEightStatIcons(st, &item);

            HoverTooltipContext hctx{};
            hctx.active              = true;
            hctx.isFromEquipmentSlot = false;
            hctx.centerTroopNo       = st.centerTroopNo;
            hctx.selectedWeaponSlot  = (st.selectedEquipSlot >= 0 && st.selectedEquipSlot <= 3) ? st.selectedEquipSlot : -1;
            hctx.hoveredQuantity     = rowCopy.quantity;
            hctx.hoveredUnitWeight   = rowCopy.unitWeight;
            hctx.isUnitConsumable    = rowCopy.isConsumableUnitStacked;
            hctx.hoveredMaxAmmo      = rowCopy.maxAmmo;
            hctx.hoveredUnitPrice    = rowCopy.unitPrice;
            if (st.originalMode == kInvModeTrade && rowCopy.isSessionIncoming) {
                const int32_t retPrice = st.tradeLedger.previewReturnPrice(rowCopy.exactKey64, pane.isRightPane);
                if (retPrice >= 0) {
                    hctx.hasReturnReclaimPrice = true;
                    hctx.isReturnPrice         = pane.isRightPane;
                    hctx.returnReclaimPrice    = retPrice;
                }
            }
            const int32_t gridType   = pane.isRightPane ? 0 : 1;
            const int32_t rawSlot    = rowCopy.sourceSlots.empty() ? 0 : rowCopy.sourceSlots[0];
            const int32_t scriptSlot = rawSlot + kNumEquipSlots;
            const int32_t slotNo     = (rawSlot >= 0 && rawSlot < kVanillaMaxInvSlots) ? rawSlot : 0;

            {
                const bool isLeft = !pane.isRightPane;
                auto& c = st.itemTooltipCache;
                const bool hit = c.valid &&
                                 c.gen == st.paneDataGeneration &&
                                 c.isLeft == isLeft &&
                                 c.troopNo == pane.troopNo &&
                                 c.scriptSlot == scriptSlot &&
                                 c.exactKey64 == rowCopy.exactKey64 &&
                                 c.rank == rowCopy.orderedRank;
                if (!hit) {
                    bool hasExtra = false;
                    uint32_t colorArgb = 0U;
                    std::string outS0;
                    const bool luaHandled = TryLuaItemExtraTooltip(
                        isLeft, pane.troopNo, scriptSlot,
                        rowCopy.itemId, static_cast<int32_t>(rowCopy.imod), rowCopy.orderedRank,
                        hasExtra, colorArgb, outS0);
                    if (!luaHandled) {
                        if (st.scriptItemTooltip == -2) {
                            st.scriptItemTooltip = FindModScriptByName("wse_inventory_item_extra_tooltip");
                        }
                        if (st.scriptItemTooltip >= 0) {
                            const int64_t params[6] = {
                                isLeft ? 1 : 0,
                                pane.troopNo,
                                scriptSlot,
                                rowCopy.itemId,
                                static_cast<int64_t>(rowCopy.imod),
                                rowCopy.orderedRank,
                            };
                            int64_t reg0 = 0;
                            const bool ok = CallModScriptPreservingState(st.scriptItemTooltip, params, 6, &reg0, &outS0);
                            hasExtra  = ok && (reg0 != 0) && !outS0.empty();
                            colorArgb = (reg0 > 1) ? static_cast<uint32_t>(reg0) : 0U;
                        }
                    }
                    c.valid      = true;
                    c.gen        = st.paneDataGeneration;
                    c.isLeft     = isLeft;
                    c.troopNo    = pane.troopNo;
                    c.scriptSlot = scriptSlot;
                    c.exactKey64 = rowCopy.exactKey64;
                    c.rank       = rowCopy.orderedRank;
                    c.hasExtra   = hasExtra;
                    c.colorArgb  = colorArgb;
                    c.text       = hasExtra ? std::move(outS0) : std::string{};
                }
                if (c.hasExtra) {
                    hctx.hasExtraModTooltip   = true;
                    hctx.extraModTooltipText  = c.text;
                    hctx.extraModTooltipColor = c.colorArgb;
                }
            }

            SetHoverTooltipContext(hctx);
            InvokeEnhancedItemTooltip(win, item, cursor, gridType, slotNo, 100, st.centerTroopNo, 0, 0.0f);
            ClearHoverTooltipContext();
            st.hadItemTooltip = true;
        }

        if (pane.subControlLmbDown) {
            DrainWidgetStates(slot.hitBtn);
            continue;
        }

        if (slot.hitBtn && slot.hitBtn->checkState(kWidgetStateRmbUp)) {
            if (!st.customDragging && !st.dragCancelledWhileHeld && rowCopy.defaultEquipSlot >= 0) {
                EquipRowToCenterTroop(st, win, pane, rowCopy);
            }
            continue;
        }

        if (slot.hitBtn && slot.hitBtn->checkState(kWidgetStateLmbDown)) {
            st.dragPending       = true;
            st.customDragging    = false;
            st.dragFromRightPane = pane.isRightPane;
            st.dragFromEquipSlot = false;
            st.dragIsIncoming    = rowCopy.isSessionIncoming;
            st.dragSourceSlotIdx = rowCopy.sourceSlots.empty() ? -1 : rowCopy.sourceSlots[0];
            st.dragOwnerTroopNo  = pane.troopNo;
            st.dragExactKey64    = rowCopy.exactKey64;
            st.dragItem          = MbItem{rowCopy.itemId, rowCopy.itemFlags};
            st.dragStartPos      = cursor;
        }

        if (slot.hitBtn && slot.hitBtn->checkState(kWidgetStateTriggered)) {
            if (st.customDragging || st.dragCancelledWhileHeld) {
                continue;
            }
            pane.selectedKey64      = rowCopy.exactKey64;
            pane.selectedIsIncoming = rowCopy.isSessionIncoming;
            pane.selectedSlotIdx    = rowCopy.sourceSlots.empty() ? -1 : rowCopy.sourceSlots[0];
            if (ctrlDown) {
                TransferRowItems(st, win, pane, oppPane, rowCopy, rowCopy.quantity);
            } else if (shiftDown) {
                TransferRowItems(st, win, pane, oppPane, rowCopy, std::min(10, rowCopy.quantity));
            } else if (altDown) {
                TransferRowItems(st, win, pane, oppPane, rowCopy, 1);
            } else if (rowCopy.quantity > 1) {
                if (pane.drawer.visible &&
                    IsSameRowIdentity(pane, rowCopy, pane.drawer.targetKey64,
                                      pane.drawer.targetIsIncoming, pane.drawer.targetSlotIdx)) {
                    CloseBatchDrawer(pane);
                    ioDrawerInteracted = true;
                } else {
                    OpenStackedBatchDrawer(st, win, pane, rowCopy);
                    if (pane.drawer.visible) {
                        ioDrawerInteracted = true;
                    }
                }
            } else {
                CloseBatchDrawer(pane);
            }
            st.dirtyRefresh = true;
        }
    }

    if (!input->keyDown(kKeyLmb)) {
        pane.subControlLmbDown = false;
    }
}

void SyncLeftOrderedDragInsertBar(ListWindowState& st, const RglVector2& cursor) {
    if (!st.dragInsertBar) return;
    if (!st.customDragging || !st.leftOrderedSlots || st.dragFromEquipSlot) {
        st.dragInsertBar->hide();
        return;
    }
    const bool overLeft = IsPointInRect(cursor, st.leftPane.paneX, kWinBotY, st.leftPane.paneW, kWinH);
    if (!overLeft) {
        st.dragInsertBar->hide();
        return;
    }
    const MbItemKind* dragKind = st.dragItem.isValid() ? GetItemKindSafe(st.dragItem.m_itemKindNo) : nullptr;
    const uint8_t dragItemType = dragKind ? dragKind->itemType() : 0U;
    const uint8_t dragImod     = st.dragItem.getModifierRaw();
    const bool chestHorseBlocked = (st.originalMode == kInvModeChest &&
                                    dragItemType == kItemTypeHorse &&
                                    !g_config.can_stash_horses);
    const bool sellCrossImodBlocked = (st.originalMode == kInvModeTrade && dragKind &&
                                       st.tradeLedger.isCrossImodGoodsBlocked(
                                           st.dragItem.m_itemKindNo, dragImod, dragItemType, true));
    const bool canDropLeft = !st.dragFromRightPane || (!chestHorseBlocked && !sellCrossImodBlocked);
    if (!canDropLeft) {
        st.dragInsertBar->hide();
        return;
    }
    const OrderedDropBandResult drop = ComputeLeftOrderedDropTarget(st, cursor);
    if (drop.inViewport && drop.showBar) {
        st.dragInsertBar->setPosition(RglVector2{st.leftPane.innerX, drop.barY - 0.0018f});
        st.dragInsertBar->show();
    } else {
        st.dragInsertBar->hide();
    }
}

void UpdateDragActivationAndVisuals(ListWindowState& st, MbInventoryWindow* win,
                                    const RglInputManager* input, const RglVector2& cursor,
                                    float dt) {
    if (!input || !win) return;

    if (st.dragPending) {
        if (!input->keyDown(kKeyLmb)) {
            st.dragPending = false;
        } else {
            const float screenW = static_cast<float>(std::max(640, *GamePtr<const int32_t*>(rva::g_screenWidth)));
            const float screenH = static_cast<float>(std::max(480, *GamePtr<const int32_t*>(rva::g_screenHeight)));
            const float dxPx = (cursor.x - st.dragStartPos.x) * screenW;
            const float dyPx = (cursor.y - st.dragStartPos.y) * (screenH / 0.75f);
            if (dxPx * dxPx + dyPx * dyPx >= kDragDeadzonePx * kDragDeadzonePx) {
                st.dragPending    = false;
                st.customDragging = true;
                ClearNativeTooltip();
                st.hadItemTooltip = false;
                if (st.helpOpen) {
                    SetHelpPopoverVisible(st, false);
                    st.dirtyRefresh = true;
                }
                if (st.leftPane.hoveredRowIdx >= 0) {
                    ApplyRowHoverVisual(st.leftPane, st.leftPane.hoveredRowIdx, false);
                    st.leftPane.hoveredRowIdx = -1;
                }
                if (st.rightPane.hoveredRowIdx >= 0) {
                    ApplyRowHoverVisual(st.rightPane, st.rightPane.hoveredRowIdx, false);
                    st.rightPane.hoveredRowIdx = -1;
                }
                if (st.dragGhostIcon) {
                    const float aspect = GetAspectComp();
                    const float ghostW = kDragGhostH * aspect;
                    st.dragGhostIcon->setUpperRight(RglVector2{ghostW, kDragGhostH});
                    BindItemThumbnailToWidget(st.dragGhostIcon, st.dragItem, st.dragOwnerTroopNo,
                                              ghostW, kDragGhostH, aspect);
                    st.dragGhostIcon->show();
                }
            }
        }
    }

    if (!st.customDragging) {
        return;
    }

    const float aspect = GetAspectComp();
    if (st.dragGhostIcon) {
        const float ghostW = kDragGhostH * aspect;
        st.dragGhostIcon->setPosition(RglVector2{cursor.x - ghostW * 0.5f, cursor.y - kDragGhostH * 0.5f});
    }

    const MbItemKind* dragKind = st.dragItem.isValid() ? GetItemKindSafe(st.dragItem.m_itemKindNo) : nullptr;
    const uint8_t dragItemType = dragKind ? dragKind->itemType() : 0U;
    const uint8_t dragImod     = st.dragItem.getModifierRaw();
    const bool chestHorseBlocked = (st.originalMode == kInvModeChest &&
                                    dragItemType == kItemTypeHorse &&
                                    !g_config.can_stash_horses);
    const bool sellCrossImodBlocked = (st.originalMode == kInvModeTrade && dragKind &&
                                       st.tradeLedger.isCrossImodGoodsBlocked(
                                           st.dragItem.m_itemKindNo, dragImod, dragItemType, true));
    const bool buyCrossImodBlocked  = (st.originalMode == kInvModeTrade && dragKind &&
                                       st.tradeLedger.isCrossImodGoodsBlocked(
                                           st.dragItem.m_itemKindNo, dragImod, dragItemType, false));

    const bool overLeft  = IsPointInRect(cursor, st.leftPane.paneX, kWinBotY, st.leftPane.paneW, kWinH);
    const bool overRight = IsPointInRect(cursor, st.rightPane.paneX, kWinBotY, st.rightPane.paneW, kWinH);

    const bool fromOutsideLeft = (st.dragFromRightPane || st.dragFromEquipSlot);
    const bool canDropLeft  = (fromOutsideLeft && !chestHorseBlocked && !sellCrossImodBlocked) ||
                              (!fromOutsideLeft && st.leftOrderedSlots);
    const bool canDropRight = (!st.dragFromRightPane || st.dragFromEquipSlot) &&
                              (st.dragFromEquipSlot || !buyCrossImodBlocked);

    auto syncHiFrame = [](RglWidget* frame, bool visible, bool hot) {
        if (!frame) return;
        if (visible) {
            if (RglMesh* m = frame->meshes()[0]) {
                SetMeshMaterialColor(m, hot ? kColorDragTargetHot : kColorDragTargetIdle);
            }
            frame->show();
        } else {
            frame->hide();
        }
    };

    syncHiFrame(st.dragPaneHiLeft,  canDropLeft,  overLeft);
    syncHiFrame(st.dragPaneHiRight, canDropRight, overRight);

    // Edge auto-scroll while dragging over the left ordered queue
    if (canDropLeft && st.leftOrderedSlots && !st.dragFromEquipSlot &&
        cursor.x >= st.leftPane.paneX && cursor.x <= st.leftPane.paneX + st.leftPane.paneW) {
        constexpr float kEdgeZone  = 0.045f;
        constexpr float kOuterPadY = 0.025f;
        const int32_t maxTop = GetPaneScrollMetrics(st.leftPane).maxTop;
        int32_t scrollDir = 0;
        float proximity = 0.0f;
        if (maxTop > 0) {
            if (cursor.y >= kListTopY - kEdgeZone && cursor.y <= kListTopY + kOuterPadY && st.leftPane.scrollTop > 0) {
                scrollDir = -1;
                proximity = std::clamp((cursor.y - (kListTopY - kEdgeZone)) / kEdgeZone, 0.0f, 1.0f);
            } else if (cursor.y <= kListBotY + kEdgeZone && cursor.y >= kListBotY - kOuterPadY && st.leftPane.scrollTop < maxTop) {
                scrollDir = +1;
                proximity = std::clamp(((kListBotY + kEdgeZone) - cursor.y) / kEdgeZone, 0.0f, 1.0f);
            }
        }
        if (scrollDir != 0) {
            const float clampedDt = std::clamp(dt, 0.0f, 0.1f);
            const float interval  = std::clamp(0.18f - 0.12f * proximity, 0.06f, 0.18f);
            st.dragAutoScrollAccum += clampedDt;
            if (st.dragAutoScrollAccum >= interval) {
                st.dragAutoScrollAccum -= interval;
                st.leftPane.scrollTop = std::clamp(st.leftPane.scrollTop + scrollDir, 0, maxTop);
                st.dirtyRefresh = true;
            }
        } else {
            st.dragAutoScrollAccum = 0.0f;
        }
    } else {
        st.dragAutoScrollAccum = 0.0f;
    }

    SyncLeftOrderedDragInsertBar(st, cursor);

    MbGame* game = GetGame();
    const MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    for (int s = 0; s < 9; ++s) {
        RglWidget* ew = win->equipSlotWidget(0, s);
        bool validSlot = false;
        if (!st.dropdownOpen && centerTroop && ew && !(st.isBattleMode && s == 8)) {
            if (st.dragFromEquipSlot) {
                validSlot = (st.dragEquipSlot >= 0 && st.dragEquipSlot <= 3 && s <= 3 &&
                             CanSwapWeaponSlots(centerTroop, st.dragEquipSlot, s));
            } else {
                validSlot = CallTroopCanEquipItemInSlot(centerTroop, &st.dragItem, s);
            }
        }
        if (validSlot && st.dragEquipHiFrames[s]) {
            st.dragEquipHiFrames[s]->setPosition(ew->absPos());
            const bool overSlot = IsPointInRect(cursor, ew->absPos().x, ew->absPos().y,
                                                ew->upperRight().x, ew->upperRight().y);
            syncHiFrame(st.dragEquipHiFrames[s], true, overSlot);
        } else {
            syncHiFrame(st.dragEquipHiFrames[s], false, false);
        }
    }
}

void ProcessCenterAndDragInput(ListWindowState& st, MbInventoryWindow* win,
                               const RglInputManager* input, const RglVector2& cursor,
                               int32_t scrollDelta, bool boxConsumedEsc,
                               bool anySbConsumed, bool& ioDrawerInteracted) {
    bool equipHovered = false;
    const bool altDown   = input->keyDown(kKeyLAlt)   || input->keyDown(kKeyRAlt);
    const bool shiftDown = input->keyDown(kKeyLShift) || input->keyDown(kKeyRShift);
    const bool ctrlDown  = input->keyDown(kKeyLCtrl)  || input->keyDown(kKeyRCtrl);
    const bool dragActive = st.customDragging || st.dragPending;
    const bool anyBoxFocused =
        (st.leftPane.searchBox && st.leftPane.searchBox->focused()) ||
        (st.rightPane.searchBox && st.rightPane.searchBox->focused()) ||
        (st.leftPane.drawer.numBox && st.leftPane.drawer.numBox->focused()) ||
        (st.rightPane.drawer.numBox && st.rightPane.drawer.numBox->focused());

    // 1. Companion Switcher controls, Q / E hotkeys & Scrollable Dropdown
    if (!st.isBattleMode && !st.companions.empty()) {
        auto findCurIdx = [&]() -> int {
            for (size_t i = 0; i < st.companions.size(); ++i) {
                if (st.companions[i].troopNo == st.centerTroopNo) return static_cast<int>(i);
            }
            return 0;
        };
        auto stepCompanion = [&](int dir) {
            const int idx = findCurIdx();
            const int n = static_cast<int>(st.companions.size());
            for (int step = 1; step <= n; ++step) {
                const int cand = (idx + dir * step + n * 2) % n;
                if (!st.companions[static_cast<size_t>(cand)].modRestricted) {
                    SwitchCenterTroop(st, win, st.companions[static_cast<size_t>(cand)].troopNo);
                    break;
                }
            }
        };

        if (dragActive) {
            DrainWidgetStates(st.prevCharBtn);
            DrainWidgetStates(st.nextCharBtn);
            DrainWidgetStates(st.charDropBtn);
        } else {
            const bool noMods = !altDown && !ctrlDown && !shiftDown;
            if ((st.prevCharBtn && st.prevCharBtn->checkState(kWidgetStateTriggered)) ||
                (!anyBoxFocused && noMods && st.companions.size() > 1 && input->keyClicked(kKeyQ))) {
                stepCompanion(-1);
            }
            if ((st.nextCharBtn && st.nextCharBtn->checkState(kWidgetStateTriggered)) ||
                (!anyBoxFocused && noMods && st.companions.size() > 1 && input->keyClicked(kKeyE))) {
                stepCompanion(+1);
            }
            if (st.charDropBtn && st.charDropBtn->checkState(kWidgetStateTriggered)) {
                st.dropdownOpen = !st.dropdownOpen;
                if (st.dropdownOpen) {
                    AutoScrollDropdownToCurrent(st);
                    if (st.helpOpen) {
                        SetHelpPopoverVisible(st, false);
                        st.dirtyRefresh = true;
                    }
                } else {
                    st.dropScrollbar.dragging = false;
                }
                UpdateCenterPaymentAndSwitcher(st, win);
            }
        }

        if (st.dropdownOpen) {
            const int32_t totalComp     = static_cast<int32_t>(st.companions.size());
            const int32_t maxVis        = GetDropdownMaxVisible(st);
            const int32_t maxDropScroll = std::max(0, totalComp - maxVis);
            const bool overDrop = IsPointInRect(cursor, st.dropX, st.dropY, st.dropW, st.dropH) ||
                                  IsCursorOnSlimScrollbar(st.dropScrollbar, cursor);
            const bool overHeaderBtn = st.charDropBtn &&
                IsPointInRect(cursor, st.charDropBtn->absPos().x, st.charDropBtn->absPos().y,
                              st.charDropBtn->upperRight().x, st.charDropBtn->upperRight().y);

            if (scrollDelta != 0 && overDrop) {
                if (maxDropScroll <= 0) {
                    st.dropdownWheelAccum = 0;
                } else {
                    const int32_t dropDelta = ConsumeWheelNotches(st.dropdownWheelAccum, scrollDelta, 2);
                    if (dropDelta != 0) {
                        st.dropdownScroll = std::clamp(st.dropdownScroll - dropDelta, 0, maxDropScroll);
                        UpdateCenterPaymentAndSwitcher(st, win);
                    }
                }
            }
            bool dropSbConsumed = false;
            if (ProcessSlimScrollbarInput(st.dropScrollbar, input, cursor, st.dropdownScroll, maxDropScroll,
                                          kColorDropScrollThumb, kColorDropScrollThumbHover, dropSbConsumed)) {
                UpdateCenterPaymentAndSwitcher(st, win);
            }
            if (dropSbConsumed) {
                anySbConsumed = true;
            }

            bool pickedItem = false;
            if (!dropSbConsumed) {
                for (int i = 0; i < maxVis; ++i) {
                    if (st.dropItems[i] && st.dropItems[i]->checkState(kWidgetStateTriggered)) {
                        const int idx = st.dropdownScroll + i;
                        if (idx < totalComp) {
                            SwitchCenterTroop(st, win, st.companions[static_cast<size_t>(idx)].troopNo);
                        }
                        st.dropdownOpen = false;
                        st.dropScrollbar.dragging = false;
                        UpdateCenterPaymentAndSwitcher(st, win);
                        pickedItem = true;
                        break;
                    }
                }
            } else {
                for (int i = 0; i < maxVis; ++i) {
                    DrainWidgetStates(st.dropItems[i]);
                }
            }
            if (!pickedItem && !dropSbConsumed && input->keyClicked(kKeyLmb) && !overDrop && !overHeaderBtn) {
                st.dropdownOpen = false;
                st.dropScrollbar.dragging = false;
                UpdateCenterPaymentAndSwitcher(st, win);
            }
        }
    }

    // 1b. Keyboard reordering in left ordered-slot mode (Up/Down step, Shift+Up/Down top/bottom)
    if (st.leftOrderedSlots && !anyBoxFocused && !st.dropdownOpen && !dragActive &&
        !altDown && !ctrlDown && st.leftPane.selectedSlotIdx >= 0 && !st.leftPane.allRows.empty()) {
        const bool upHit   = input->keyClicked(kKeyUp);
        const bool downHit = input->keyClicked(kKeyDown);
        if (upHit != downHit) {
            PaneState& lp = st.leftPane;
            int32_t curIdx = -1;
            for (size_t i = 0; i < lp.allRows.size(); ++i) {
                if (!lp.allRows[i].sourceSlots.empty() &&
                    lp.allRows[i].sourceSlots[0] == lp.selectedSlotIdx) {
                    curIdx = static_cast<int32_t>(i);
                    break;
                }
            }
            if (curIdx >= 0) {
                int32_t dstSlotIdx = -2;
                if (upHit && curIdx > 0) {
                    const size_t targetRowIdx = shiftDown ? 0U : static_cast<size_t>(curIdx - 1);
                    if (!lp.allRows[targetRowIdx].sourceSlots.empty()) {
                        dstSlotIdx = lp.allRows[targetRowIdx].sourceSlots[0];
                    }
                } else if (downHit && curIdx + 1 < static_cast<int32_t>(lp.allRows.size())) {
                    if (shiftDown) {
                        dstSlotIdx = -1;
                    } else {
                        const size_t targetRowIdx = static_cast<size_t>(curIdx + 1);
                        if (!lp.allRows[targetRowIdx].sourceSlots.empty()) {
                            dstSlotIdx = lp.allRows[targetRowIdx].sourceSlots[0];
                        }
                    }
                }
                if (dstSlotIdx >= -1) {
                    int32_t newSlotIdx = -1;
                    if (IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
                        adapter && adapter->reorderOrderedSlot(lp.troopNo, lp.selectedSlotIdx, dstSlotIdx, &newSlotIdx)) {
                        if (newSlotIdx >= 0) {
                            lp.selectedSlotIdx = newSlotIdx;
                        }
                        CloseBatchDrawer(st.leftPane);
                        CloseBatchDrawer(st.rightPane);
                        RebuildPaneRows(st, lp, win);
                        for (size_t i = 0; i < lp.filteredRows.size(); ++i) {
                            if (IsSameRowIdentity(lp, lp.filteredRows[i], lp.selectedKey64, false, lp.selectedSlotIdx)) {
                                const int32_t dataIdx = static_cast<int32_t>(i);
                                if (dataIdx < lp.scrollTop) {
                                    lp.scrollTop = dataIdx;
                                } else if (dataIdx >= lp.scrollTop + kViewportRows) {
                                    lp.scrollTop = dataIdx - (kViewportRows - 1);
                                }
                                lp.scrollTop = std::clamp(lp.scrollTop, 0, GetPaneScrollMetrics(lp).maxTop);
                                break;
                            }
                        }
                        st.dirtyRefresh = true;
                    }
                }
            }
        }
    }

    // 2. Corner ? Help Button: hover-only preview (blocked during active scrollbar/char/item drag)
    const bool anySbActive = anySbConsumed || st.leftPane.vScrollbar.dragging ||
                             st.rightPane.vScrollbar.dragging || st.dropScrollbar.dragging;
    {
        if (st.helpBtn) {
            (void)st.helpBtn->checkState(kWidgetStateTriggered);
        }
        const bool overHelpBtn = st.helpBtn &&
            IsPointInRect(cursor, st.helpBtn->absPos().x, st.helpBtn->absPos().y,
                          st.helpBtn->upperRight().x, st.helpBtn->upperRight().y);
        const bool overHelpBridge = st.helpOpen && st.helpBtn &&
            IsPointInRect(cursor, st.helpX, st.helpY, st.helpW,
                          (st.helpBtn->absPos().y + st.helpBtn->upperRight().y) - st.helpY);

        const bool wantHoverOpen = !st.dropdownOpen && !st.customDragging && !anySbActive && !st.charDragging &&
            (overHelpBtn || (st.helpOpen && overHelpBridge));
        if (wantHoverOpen != st.helpOpen) {
            SetHelpPopoverVisible(st, wantHoverOpen);
            st.dirtyRefresh = true;
        }
    }

    // 2b. Center 3D Character Preview Rotation
    const bool wasCharDragging = st.charDragging;
    if (!st.dropdownOpen) {
        if (RglWidget* cb = win->charButtonWidget(0)) {
            if (cb->checkState(kWidgetStateLmbDown)) {
                st.charDragging    = true;
                st.charDragRotated = false;
                st.charDragStartX  = cursor.x;
            }
            if (st.charDragging) {
                if (input->keyDown(kKeyLmb)) {
                    const float dx = cursor.x - st.charDragStartX;
                    constexpr float kRotateStepDx = 0.045f;
                    if (std::fabs(dx) >= kRotateStepDx) {
                        const int32_t step = (dx > 0.0f) ? 1 : 3;
                        win->charRotation(0) = (win->charRotation(0) + step) & 3;
                        st.charDragStartX  = cursor.x;
                        st.charDragRotated = true;
                        RefreshCenterCharacterImage(st, win, st.centerTroopNo);
                    }
                } else {
                    st.charDragging = false;
                }
            }
            if (cb->checkState(kWidgetStateTriggered)) {
                if (!st.charDragRotated) {
                    win->charRotation(0) = (win->charRotation(0) + 1) & 3;
                    RefreshCenterCharacterImage(st, win, st.centerTroopNo);
                }
                st.charDragRotated = false;
            }
        }
    } else {
        st.charDragging = false;
    }

    // 3. Center Equipment Slots 0..8
    const bool overlayBlocksEquip = st.dropdownOpen || anySbActive || IsCursorOverHelp(st, cursor);

    MbGame* game = GetGame();
    MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;

    for (int s = 0; s < 9; ++s) {
        RglWidget* ew = win->equipSlotWidget(0, s);
        if (!ew) continue;

        if (!overlayBlocksEquip && !st.customDragging && centerTroop &&
            IsPointInRect(cursor, ew->absPos().x, ew->absPos().y, ew->upperRight().x, ew->upperRight().y)) {
            const MbItem& eqItem = centerTroop->equipment().m_items[s];
            if (eqItem.isValid()) {
                equipHovered = true;
                HoverTooltipContext hctx{};
                hctx.active              = true;
                hctx.isFromEquipmentSlot = true;
                hctx.centerTroopNo       = st.centerTroopNo;
                hctx.selectedWeaponSlot  = (st.selectedEquipSlot >= 0 && st.selectedEquipSlot <= 3) ? st.selectedEquipSlot : -1;
                SetHoverTooltipContext(hctx);
                InvokeEnhancedItemTooltip(win, eqItem, cursor, 2, s, 100, st.centerTroopNo, 0, 0.0f);
                ClearHoverTooltipContext();
                st.hadItemTooltip = true;
            }
        }

        if (overlayBlocksEquip) {
            DrainWidgetStates(ew);
            continue;
        }

        // Read and clear every polled state bit unconditionally (zero short-circuit sticky bits).
        const bool ewRmbUp   = ew->checkState(kWidgetStateRmbUp);
        const bool ewLmbDown = ew->checkState(kWidgetStateLmbDown);
        const bool ewTrig    = ew->checkState(kWidgetStateTriggered);
        const bool ewLmbUp   = ew->checkState(kWidgetStateLmbUp);

        if (ewRmbUp) {
            if (!st.customDragging && !st.dragCancelledWhileHeld) {
                UnequipCenterSlotToPane(st, win, s, st.rightPane);
            }
        } else if (ewLmbDown) {
            st.equipLmbDownSlot = s;
            if (!(st.isBattleMode && s == 8) && centerTroop && centerTroop->equipment().m_items[s].isValid()) {
                st.dragPending       = true;
                st.customDragging    = false;
                st.dragFromEquipSlot = true;
                st.dragFromRightPane = false;
                st.dragSourceSlotIdx = -1;
                st.dragEquipSlot     = s;
                st.dragOwnerTroopNo  = st.centerTroopNo;
                st.dragItem          = centerTroop->equipment().m_items[s];
                st.dragStartPos      = cursor;
            }
        } else if (ewTrig || ewLmbUp) {
            if (st.equipLmbDownSlot == s && !wasCharDragging && !st.charDragging &&
                !st.customDragging && !st.dragCancelledWhileHeld &&
                !(st.isBattleMode && s == 8) && centerTroop && centerTroop->equipment().m_items[s].isValid()) {
                st.selectedEquipSlot = (st.selectedEquipSlot == s) ? -1 : s;
                SyncEquipSelectHighlight(st, win);
            }
        }
    }
    if (!input->keyDown(kKeyLmb)) {
        st.equipLmbDownSlot = -1;
    }

    // 3b. Immediate (0ms) dark-walnut/gold tooltips for stat cells, category tabs, and 4012 status bar
    if (!overlayBlocksEquip && !st.customDragging && !st.charDragging &&
        !equipHovered && !st.hadItemTooltip) {
        for (int i = 0; i < kNumStatCells; ++i) {
            if (!st.statTips[i].empty() &&
                IsPointInRect(cursor, st.statCellX[i], st.statCellY[i], st.statCellW[i], st.statCellH[i])) {
                ShowSingleLineStyledTooltip(st.statTips[i].c_str(), cursor);
                st.hadItemTooltip = true;
                break;
            }
        }
    }
    if (!overlayBlocksEquip && !st.customDragging && !st.charDragging && !st.hadItemTooltip) {
        const PaneState* panes[2] = { &st.leftPane, &st.rightPane };
        for (const PaneState* p : panes) {
            for (int i = 0; i < kNumCategories; ++i) {
                RglSimpleButtonWidget* btn = p->catBtns[i];
                if (btn && !btn->isHidden() &&
                    IsPointInRect(cursor, btn->absPos().x, btn->absPos().y, btn->upperRight().x, btn->upperRight().y)) {
                    const std::string tip = FormatLoc1Int("ui_inv_cat_total_items", "Total items: %d", p->catItemTotals[i]);
                    ShowSingleLineStyledTooltip(tip.c_str(), cursor);
                    st.hadItemTooltip = true;
                    break;
                }
            }
            if (st.hadItemTooltip) break;
        }
    }
    if (!overlayBlocksEquip && !st.customDragging && !st.charDragging && !st.hadItemTooltip &&
        g_config.use_dynamic_inventory &&
        IsPointInRect(cursor, st.rightPane.innerX, kFooterY, st.rightPane.innerW, kFooterH)) {
        const StatusBarTooltipOverride tipOv = GetInventoryStatusBarTooltipOverride();
        if (tipOv.active) {
            ShowMultiLineStyledTooltip(tipOv.sections, cursor);
            st.hadItemTooltip = true;
        }
    }
    if (!overlayBlocksEquip && !st.customDragging && !st.charDragging && !st.hadItemTooltip &&
        st.leftFooterHintKind != 0 && st.leftPane.footerCapText && !st.leftPane.footerCapText->isHidden() &&
        IsPointInRect(cursor, st.leftPane.innerX, kFooterY, st.leftPane.innerW * 0.60f, kFooterH)) {
        std::string sec1;
        if (st.leftFooterHintKind == 1) {
            sec1 = TrimTrailingSpaces(LocText("ui_inv_help_queue_section", "Queue Sorting"))
                 + "\n" + TrimTrailingSpaces(LocText("ui_inv_help_ordered_drag", "Drag item - Reorder or insert at position"))
                 + "\n" + TrimTrailingSpaces(LocText("ui_inv_help_ordered_keys", "Up / Down - Move selected item"))
                 + "\n" + TrimTrailingSpaces(LocText("ui_inv_help_ordered_keys_shift", "Shift + Up / Down - Move to top or bottom"));
        } else if (st.leftFooterHintKind == 2) {
            sec1 = TrimTrailingSpaces(LocText("ui_inv_help_battle_rules", "Battle Rules"))
                 + "\n" + TrimTrailingSpaces(LocText("ui_inv_help_battle_lock", "Cannot switch companion or mount during battle"))
                 + "\n" + TrimTrailingSpaces(LocText("ui_inv_help_battle_revert", "Battle baggage changes apply to this battle only and revert afterward"));
        }
        if (!sec1.empty()) {
            ShowMultiLineStyledTooltip(sec1, "", cursor);
            st.hadItemTooltip = true;
        }
    }

    // 4. Cancel active drag on Esc or Right-Click, or complete drop on LMB release
    if (st.customDragging && (input->keyClicked(kKeyEsc) || input->keyClicked(kKeyRmb))) {
        CancelCustomDrag(st);
        st.dragCancelledWhileHeld = input->keyDown(kKeyLmb) || input->keyDown(kKeyRmb);
        return;
    }

    bool completedDragDrop = false;
    if (st.customDragging && !input->keyDown(kKeyLmb)) {
        completedDragDrop = true;
        const bool overLeft      = IsPointInRect(cursor, st.leftPane.paneX, kWinBotY, st.leftPane.paneW, kWinH);
        const bool overRight     = IsPointInRect(cursor, st.rightPane.paneX, kWinBotY, st.rightPane.paneW, kWinH);
        const bool overPaperdoll = IsPointInRect(cursor, kCenterX, st.statBandY, kCenterW, kPaperTopY - st.statBandY);

        if (st.dragFromEquipSlot) {
            if (overRight) {
                UnequipCenterSlotToPane(st, win, st.dragEquipSlot, st.rightPane);
            } else if (overLeft) {
                UnequipCenterSlotToPane(st, win, st.dragEquipSlot, st.leftPane);
            } else if (!st.dropdownOpen && st.dragEquipSlot >= 0 && st.dragEquipSlot <= 3) {
                for (int s = 0; s <= 3; ++s) {
                    if (s == st.dragEquipSlot) continue;
                    RglWidget* ew = win->equipSlotWidget(0, s);
                    if (ew && IsPointInRect(cursor, ew->absPos().x, ew->absPos().y,
                                            ew->upperRight().x, ew->upperRight().y)) {
                        SwapCenterWeaponSlots(st, win, st.dragEquipSlot, s);
                        break;
                    }
                }
            }
        } else {
            PaneState& srcPane = st.dragFromRightPane ? st.rightPane : st.leftPane;
            PaneState& dstPane = st.dragFromRightPane ? st.leftPane  : st.rightPane;
            if (const VisualItemRow* r = FindRowByKey(srcPane, st.dragExactKey64, st.dragIsIncoming, st.dragSourceSlotIdx)) {
                const VisualItemRow copy = *r;
                int32_t hitEquipSlot = -1;
                if (!st.dropdownOpen && overPaperdoll) {
                    for (int s = 0; s < 9; ++s) {
                        RglWidget* ew = win->equipSlotWidget(0, s);
                        if (ew && IsPointInRect(cursor, ew->absPos().x, ew->absPos().y,
                                                ew->upperRight().x, ew->upperRight().y)) {
                            hitEquipSlot = s;
                            break;
                        }
                    }
                }
                if (!st.dropdownOpen && overPaperdoll && copy.defaultEquipSlot >= 0) {
                    EquipRowToCenterTroop(st, win, srcPane, copy, hitEquipSlot);
                } else if (!st.dragFromRightPane && overLeft && st.leftOrderedSlots) {
                    const OrderedDropBandResult drop = ComputeLeftOrderedDropTarget(st, cursor);
                    if (drop.inViewport) {
                        int32_t newSlotIdx = -1;
                        if (IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
                            adapter && adapter->reorderOrderedSlot(st.leftPane.troopNo, st.dragSourceSlotIdx, drop.targetSlotIdx, &newSlotIdx)) {
                            if (newSlotIdx >= 0) {
                                st.leftPane.selectedKey64      = copy.exactKey64;
                                st.leftPane.selectedIsIncoming = false;
                                st.leftPane.selectedSlotIdx    = newSlotIdx;
                            }
                            CloseBatchDrawer(st.leftPane);
                            CloseBatchDrawer(st.rightPane);
                            st.dirtyRefresh = true;
                        }
                    }
                } else if ((st.dragFromRightPane && overLeft) || (!st.dragFromRightPane && overRight)) {
                    const bool orderedInsert = (st.dragFromRightPane && overLeft && st.leftOrderedSlots);
                    bool allowTransfer = true;
                    int32_t insertBeforeSlotIdx = -1;
                    if (orderedInsert) {
                        const OrderedDropBandResult drop = ComputeLeftOrderedDropTarget(st, cursor);
                        allowTransfer = drop.inViewport;
                        insertBeforeSlotIdx = drop.targetSlotIdx;
                    }
                    if (allowTransfer) {
                        if (ctrlDown) {
                            const int32_t moved = TransferRowItems(st, win, srcPane, dstPane, copy, copy.quantity, insertBeforeSlotIdx);
                            if (orderedInsert && moved > 0) {
                                CloseBatchDrawer(st.leftPane);
                                CloseBatchDrawer(st.rightPane);
                            }
                        } else if (shiftDown) {
                            const int32_t moved = TransferRowItems(st, win, srcPane, dstPane, copy, std::min(10, copy.quantity), insertBeforeSlotIdx);
                            if (orderedInsert && moved > 0) {
                                CloseBatchDrawer(st.leftPane);
                                CloseBatchDrawer(st.rightPane);
                            }
                        } else if (altDown || copy.quantity == 1) {
                            const int32_t moved = TransferRowItems(st, win, srcPane, dstPane, copy, 1, insertBeforeSlotIdx);
                            if (orderedInsert && moved > 0) {
                                CloseBatchDrawer(st.leftPane);
                                CloseBatchDrawer(st.rightPane);
                            }
                        } else {
                            OpenStackedBatchDrawer(st, win, srcPane, copy, insertBeforeSlotIdx);
                            if (srcPane.drawer.visible) {
                                ioDrawerInteracted = true;
                            }
                        }
                    }
                }
            }
        }
        CancelCustomDrag(st);
    }

    if (st.dragCancelledWhileHeld && !input->keyDown(kKeyLmb) && !input->keyDown(kKeyRmb)) {
        st.dragCancelledWhileHeld = false;
    }

    // 4b. Click-outside dismiss for open batch drawer (on LMB release to avoid shifting rows on LMB-down)
    if (input->keyReleased(kKeyLmb) && !ioDrawerInteracted && !anySbActive &&
        !completedDragDrop && !st.customDragging && !st.dragCancelledWhileHeld) {
        if (st.leftPane.drawer.visible) {
            CloseBatchDrawer(st.leftPane);
            st.dirtyRefresh = true;
        }
        if (st.rightPane.drawer.visible) {
            CloseBatchDrawer(st.rightPane);
            st.dirtyRefresh = true;
        }
    }

    // 5. Bottom 3-Button Settlement Bar (Cancel | Reset | Done)
    if (st.cancelBtn && st.cancelBtn->checkState(kWidgetStateTriggered)) {
        RollbackAllSessionChanges(st, win);
        CloseInventoryWindowCleanly(st, win, false);
        return;
    }
    if (st.resetBtn && st.resetBtn->checkState(kWidgetStateTriggered)) {
        RollbackAllSessionChanges(st, win);
        RefreshAllListUi(st, win);
        return;
    }
    if (!st.doneBtnEnabled) {
        DrainWidgetStates(st.doneBtn);
    } else if (st.doneBtn && st.doneBtn->checkState(kWidgetStateTriggered)) {
        CommitAndClose(st, win);
        return;
    }

    // 6. Unified Esc unwind chain -> Clean main view Esc = Cancel & Exit across all modes
    if (!boxConsumedEsc && !anyBoxFocused && input->keyClicked(kKeyEsc)) {
        if (st.dragPending) {
            CancelCustomDrag(st);
            st.dragCancelledWhileHeld = input->keyDown(kKeyLmb);
        } else if (st.leftPane.drawer.visible || st.rightPane.drawer.visible) {
            CloseBatchDrawer(st.leftPane);
            CloseBatchDrawer(st.rightPane);
            st.dirtyRefresh = true;
        } else if (st.dropdownOpen) {
            st.dropdownOpen = false;
            st.dropScrollbar.dragging = false;
            UpdateCenterPaymentAndSwitcher(st, win);
        } else {
            RollbackAllSessionChanges(st, win);
            CloseInventoryWindowCleanly(st, win, false);
        }
    }
}

} // namespace wse2inv::list_ui
