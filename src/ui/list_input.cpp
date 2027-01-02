#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/lua_bridge.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string>
#include <vector>

namespace wse2inv::list_ui {

namespace {

int32_t ParseDrawerQtyText(const char* text) {
    if (!text) return 0;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(text, &end, 10);
    if (end == text) return 0;
    if (errno == ERANGE || v > INT32_MAX) return (v < 0) ? 0 : INT32_MAX;
    if (v < 0) return 0;
    return static_cast<int32_t>(v);
}

int32_t AddAndClampDrawerQty(int32_t curQty, int32_t delta, int32_t maxQty) {
    const int64_t sum = static_cast<int64_t>(curQty) + static_cast<int64_t>(delta);
    const int32_t clamped = static_cast<int32_t>(std::clamp<int64_t>(sum, 0, INT32_MAX));
    return ClampDrawerQuantity(clamped, maxQty);
}

void CommitDrawerNumBoxText(BatchDrawerWidgets& d) {
    if (!d.numBox) return;
    const int32_t parsed = ParseDrawerQtyText(d.numBox->textRef().c_str());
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

} // namespace

// ===========================================================================
// Per-Frame Side-Pane Input, Search & Inline Batch Drawer Dispatch
// ===========================================================================

void ProcessPaneInput(ListWindowState& st, PaneState& pane, PaneState& oppPane,
                      MbInventoryWindow* win, const RglInputManager* input,
                      const RglVector2& cursor, int32_t scrollDelta,
                      bool& ioEscConsumed, bool& ioAnySbConsumed,
                      bool& ioDrawerInteracted, bool& ioDrawerSubmitted) {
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
            const int32_t parsed = ParseDrawerQtyText(d.numBox->textRef().c_str());
            d.curQty = ClampDrawerQuantity(parsed, d.maxQty);
        }
        const int32_t qtyDelta = ConsumeWheelNotches(d.wheelAccum, scrollDelta, shiftDown ? 10 : 1);
        if (qtyDelta != 0) {
            d.curQty = AddAndClampDrawerQty(d.curQty, qtyDelta, d.maxQty);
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
                ioDrawerSubmitted  = true;
                ClearNativeTooltip();
                st.hadItemTooltip  = false;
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
                    d.curQty = AddAndClampDrawerQty(d.curQty, delta, d.maxQty);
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
                    SyncDrawerNumBoxText(d);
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
                                 IsPointInWidget(cursor, slot.lockBtn);
        const bool onArrowStrip = slot.arrowBtn && !slot.arrowBtn->isHidden() &&
                                  IsPointInWidget(cursor, slot.arrowBtn);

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
                const int32_t transferQty = ResolveModifierBatchQty(
                    ctrlDown, shiftDown, altDown, rowCopy.quantity, 1);
                TransferRowItems(st, win, pane, oppPane, rowCopy, transferQty);
            }
            continue;
        }

        if (onLockBadge || onArrowStrip) {
            DrainWidgetStates(slot.hitBtn);
            continue;
        }

        // Cursor-proximity item tooltip + active companion requirement checks (suppressed while dragging or on drawer submit)
        if (i == newHoveredRow && !st.customDragging && !ioDrawerSubmitted) {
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
            const int32_t modQty = ResolveModifierBatchQty(
                ctrlDown, shiftDown, altDown, rowCopy.quantity, 0);
            if (modQty > 0) {
                TransferRowItems(st, win, pane, oppPane, rowCopy, modQty);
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

} // namespace wse2inv::list_ui
