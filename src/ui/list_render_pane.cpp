#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/storage_adapter.hpp"
#include "ui/text_format.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wse2inv::list_ui {

// ===========================================================================
// Pane Row Aggregation, Positioning & Visual Updates
// ===========================================================================

PaneScrollMetrics GetPaneScrollMetrics(const PaneState& pane) {
    return ComputePaneScrollMetrics(pane.filteredRows,
                                    pane.drawer.visible,
                                    pane.drawer.targetKey64,
                                    pane.drawer.targetIsIncoming,
                                    kViewportRows,
                                    kListH,
                                    kRowStep,
                                    kRowH,
                                    kIncomingGapH,
                                    kDrawerH,
                                    pane.orderedSlotMode ? pane.drawer.targetSlotIdx : -1);
}

const VisualItemRow* FindRowByKey(const PaneState& pane, uint64_t exactKey64, bool isIncoming, int32_t slotIdx) {
    for (const auto& r : pane.filteredRows) {
        if (IsSameRowIdentity(pane, r, exactKey64, isIncoming, slotIdx)) return &r;
    }
    return nullptr;
}

void ApplyRowHoverVisual(PaneState& pane, int32_t rowIdx, bool hovered) {
    if (rowIdx < 0 || rowIdx >= kViewportRows) return;
    RowWidgetSlot& slot = pane.rows[rowIdx];
    if (!slot.boundValid) return;
    const int32_t dataIdx = pane.scrollTop + rowIdx;
    if (dataIdx < 0 || dataIdx >= static_cast<int32_t>(pane.filteredRows.size())) return;
    const VisualItemRow& row = pane.filteredRows[static_cast<size_t>(dataIdx)];
    const bool selected = IsSameRowIdentity(pane, row, pane.selectedKey64, pane.selectedIsIncoming, pane.selectedSlotIdx);

    if (slot.arrowBtn) {
        if (hovered) slot.arrowBtn->show();
        else slot.arrowBtn->hide();
    }
    if (slot.lockBtn && pane.isRightPane) {
        if (row.locked || hovered || selected) slot.lockBtn->show();
        else slot.lockBtn->hide();
    }
}

namespace {

void PositionRowSlotY(const PaneState& pane, RowWidgetSlot& s, float rowY) {
    if (std::fabs(s.y - rowY) < 0.0002f) return;
    s.y = rowY;
    const PaneColumnGeom& g = pane.colGeom;
    if (s.hitBtn)      s.hitBtn->setPosition(RglVector2{s.x, rowY});
    if (s.dividerLine) s.dividerLine->setPosition(RglVector2{s.x + 0.002f, rowY - 0.001f});
    if (s.incomingBar) s.incomingBar->setPosition(RglVector2{s.x, rowY});
    const float thumbY = rowY + (s.h - s.thumbH) * 0.5f;
    if (s.thumbBg)     s.thumbBg->setPosition(RglVector2{g.thumbX, thumbY});
    if (s.thumbIcon)   s.thumbIcon->setPosition(RglVector2{g.thumbX, thumbY});
    if (s.nameText)    s.nameText->setPosition(RglVector2{g.nameX, rowY});
    if (s.qtyText)     s.qtyText->setPosition(RglVector2{g.colQtyX, rowY});
    if (s.priceText)   s.priceText->setPosition(RglVector2{g.colPriceX, rowY});
    if (s.weightText)  s.weightText->setPosition(RglVector2{g.colWeightX, rowY});
    if (s.arrowBtn)    s.arrowBtn->setPosition(RglVector2{g.arrowX, rowY + (s.h - s.arrowH) * 0.5f});
    if (s.lockBtn && pane.isRightPane) {
        s.lockBtn->setPosition(RglVector2{g.lockX, rowY + g.lockYOffset});
    }
}

void UpdateBatchBtnVisual(PaneState& pane, bool enabled) {
    if (!pane.batchBtn || pane.batchBtnEnabled == enabled) return;
    pane.batchBtnEnabled = enabled;
    const RglVector2 ur = pane.batchBtn->upperRight();
    const auto ic = pane.isRightPane ? wse2_inv::assets::UiIcon::ArrowDoubleLeft
                                     : wse2_inv::assets::UiIcon::ArrowDoubleRight;
    if (enabled) {
        pane.batchBtn->enable();
        ApplyButtonStateTints(pane.batchBtn, kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown);
        SetButtonIconOverlay(pane.batchBtn, ic, ur.x, ur.y, 0.0155f, kColorBtnInk);
    } else {
        pane.batchBtn->disable();
        ApplyButtonStateTints(pane.batchBtn, kTintBtnDisabled, kTintBtnDisabled, kTintBtnDisabled);
        SetButtonIconOverlay(pane.batchBtn, ic, ur.x, ur.y, 0.0155f, kColorBtnDisabledInk);
    }
}

void UpdatePaneHeaderHighlights(PaneState& pane) {
    const CategoryCounts catCounts = ComputeCategoryCounts(pane.allRows);
    const float aspect = GetAspectComp();

    const float tabMaxTextW = std::max(0.024f, pane.tabW - 0.006f);
    for (int i = 0; i < kNumCategories; ++i) {
        pane.catItemTotals[i] = catCounts.itemTotals[i];
        if (!pane.catBtns[i]) continue;
        const bool active = (static_cast<int>(pane.category) == i);
        UpdateButtonSlotTintOrSolid(pane.catBtns[i], 4, pane.tabW, pane.tabH,
                                    active ? kTintTabActive : kTintTabInactive);
        UpdateButtonSlotTintOrSolid(pane.catBtns[i], 5, pane.tabW, pane.tabH,
                                    active ? kTintTabActiveHover : kTintTabHover);
        const uint32_t textCol = active ? kColorInkLight : 0xFF3E2A17U;
        pane.catBtns[i]->setTextColor(textCol);
        pane.catBtns[i]->setTextHighlightColor(textCol);
        std::string tabLbl = TrimTrailingSpaces(LocText(kCatKeys[i], kCatFallbacks[i]));
        if (catCounts.counts[i] > 0) {
            tabLbl += (ContainsCjkIdeograph(tabLbl) ? "  " : " ") + std::to_string(catCounts.counts[i]);
        }
        FitSingleLineTextToWidget(pane.catBtns[i], tabLbl, tabMaxTextW, 0.0155f, 0.68f, aspect);
        CenterWidgetTextInk(pane.catBtns[i], true, true);
    }

    auto setColSortHighlight = [&](RglSimpleButtonWidget* btn, UiSortKey key,
                                   bool centered, const char* locKey, const char* fallback) {
        if (!btn) return;
        const bool sortDisabled = pane.orderedSlotMode;
        const bool active = !sortDisabled && (pane.sortKey == key);
        const std::string lbl = TrimTrailingSpaces(LocText(locKey, fallback));
        const uint32_t textCol = sortDisabled ? kColorDisabledGray : (active ? kColorInkDark : kColorColHdrIdle);
        if (sortDisabled) {
            btn->disable();
            btn->clearStates();
        } else {
            btn->enable();
        }
        btn->setMesh(4, nullptr);
        btn->meshesInUse()[4] = false;
        btn->setTextColor(textCol);
        btn->setTextHighlightColor(textCol);

        constexpr float kTriH = 0.0088f;
        constexpr float kTriGap = 0.0020f;
        const float triW = kTriH * aspect;
        const RglVector2 ur = btn->upperRight();
        const float btnW = ur.x;
        const float btnH = ur.y;
        const float triReserve = active ? (kTriGap + triW) : 0.0f;
        const float availTextW = std::max(0.012f, btnW - 0.0012f - triReserve);
        FitSingleLineTextToWidget(btn, lbl, availTextW, 0.0145f, 0.72f, aspect);

        RglVector4 bMin{}, bMax{};
        const bool hasBounds = GetWidgetTextInkBounds(btn, bMin, bMax);
        const float inkW = hasBounds ? std::max(0.0f, bMax.x - bMin.x) : 0.0f;

        float explicitX = -1.0f;
        if (centered) {
            if (active && hasBounds) {
                const float groupW = inkW + kTriGap + triW;
                const float groupLeftX = std::max(0.0006f, (btnW - groupW) * 0.5f);
                const float dx = groupLeftX - bMin.x;
                const float dy = btnH * 0.5f - 0.5f * (bMin.y + bMax.y);
                TranslateWidgetTextMesh(btn, dx, dy);
                explicitX = std::min(btnW - triW - 0.0006f, groupLeftX + inkW + kTriGap);
            } else {
                CenterWidgetTextInk(btn, true, true);
            }
        } else {
            if (hasBounds) {
                const float dx = -bMin.x;
                const float dy = btnH * 0.5f - 0.5f * (bMin.y + bMax.y);
                TranslateWidgetTextMesh(btn, dx, dy);
                if (active) {
                    explicitX = std::min(btnW - triW - 0.0020f, inkW + 0.0035f);
                }
            }
        }
        SetSortButtonDirectionIcon(btn, active, pane.sortAsc, kColorInkDark, kTriH, explicitX);
    };

    setColSortHighlight(pane.colTypeBtn,   UiSortKey::Type,     true,  "ui_inv_sort_type", "Type");
    setColSortHighlight(pane.colItemBtn,   UiSortKey::Name,     false, "ui_inv_col_item",  "Item");
    setColSortHighlight(pane.colQtyBtn,    UiSortKey::Quantity, true,  "ui_inv_col_qty",   "Qty");
    setColSortHighlight(pane.colPriceBtn,  UiSortKey::Price,    true,  "ui_inv_col_price", "Price");
    setColSortHighlight(pane.colWeightBtn, UiSortKey::Weight,   true,  "ui_inv_col_weight","Weight");
}

} // namespace

void RebuildPaneRows(ListWindowState& st, PaneState& pane, MbInventoryWindow* win) {
    ++st.paneDataGeneration;
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || !win || pane.troopNo < 0) {
        pane.allRows.clear();
        pane.filteredRows.clear();
        return;
    }

    std::vector<RawVisualInputEntry> raw;
    adapter->forEachEntry(pane.troopNo, [&](int32_t slotIdx, int32_t itemNo, uint32_t itemFlags, int32_t qty) {
        const MbItemKind* kind = GetItemKindSafe(itemNo);
        if (!kind) return;
        const MbItem item{itemNo, itemFlags};
        const MbItem baseItem{itemNo, 0U};
        const ItemMeta meta = QueryEngineItemMeta(itemNo, itemFlags);
        const bool isUnitConsumable = meta.isConsumable() && g_config.stack_consumables_by_unit && meta.maxAmmo > 0;

        const int32_t freshPrice = CalcFreshUnitPrice(
            win, item, pane.isRightPane, isUnitConsumable, meta.maxAmmo);
        const int32_t returnPrice = (st.originalMode == kInvModeTrade)
            ? st.tradeLedger.previewReturnPrice(item.exactKey64(), pane.isRightPane)
            : -1;

        RawVisualInputEntry e{};
        e.slotIdx                 = slotIdx;
        e.itemId                  = itemNo;
        e.itemFlags               = itemFlags;
        e.quantity                = qty;
        e.itemType                = kind->itemType();
        e.properties              = kind->properties();
        e.unitPrice               = freshPrice;
        e.incomingReturnPrice     = returnPrice;
        e.unitWeight              = CalcUnitWeight(meta, g_config.stack_consumables_by_unit);
        e.isConsumableUnitStacked = isUnitConsumable;
        e.maxAmmo                 = meta.maxAmmo;
        e.displayName             = TrimTrailingSpaces(GetItemDisplayName(item));
        e.baseName                = TrimTrailingSpaces(GetItemDisplayName(baseItem));
        e.modifierPriceFactor     = QueryModifierPriceFactor(item.getModifierRaw());
        raw.push_back(std::move(e));
    });

    pane.orderedSlotMode = (!pane.isRightPane && st.leftOrderedSlots);
    pane.allRows = BuildVisualRows(raw, pane.isRightPane ? &st.lockSet : nullptr,
                                   &st.incomingTracker, pane.isRightPane, pane.orderedSlotMode);
    pane.filteredRows = FilterAndSortRows(pane.allRows, pane.category, pane.searchText,
                                          pane.sortKey, pane.sortAsc, pane.isRightPane, pane.orderedSlotMode);

    const PaneScrollMetrics metrics = GetPaneScrollMetrics(pane);
    if (pane.pendingScrollToBottom) {
        if (!pane.filteredRows.empty() && pane.filteredRows.back().isSessionIncoming) {
            pane.scrollTop = metrics.maxTop;
        }
        pane.pendingScrollToBottom = false;
    }
    if (pane.scrollTop > metrics.maxTop) pane.scrollTop = metrics.maxTop;
    if (pane.scrollTop < 0) pane.scrollTop = 0;
}

void UpdatePaneWidgets(ListWindowState& st, PaneState& pane, MbInventoryWindow* win) {
    if (!st.uiBuilt || !win) return;

    const float aspect = GetAspectComp();
    const auto* wm = GamePtr<const RglWindowManager*>(rva::g_windowManager);
    const RglVector2 cursor = wm ? wm->cursorPos() : RglVector2{-1.0f, -1.0f};
    const int32_t total = static_cast<int32_t>(pane.filteredRows.size());
    pane.hoveredRowIdx = -1;

    RefreshBatchDrawerLimits(st, win, pane);

    const bool overHelp = IsCursorOverHelp(st, cursor);
    const PaneScrollMetrics scrollMetrics = GetPaneScrollMetrics(pane);

    auto setVisible = [](RglWidget* wgt, bool vis) {
        if (!wgt) return;
        if (vis) wgt->show();
        else wgt->hide();
    };

    const bool hasTransferable = !CollectBatchTransferableIndices(
        pane.filteredRows, pane.isRightPane, &st.lockSet).empty();
    UpdateBatchBtnVisual(pane, hasTransferable);

    if (pane.isRightPane && st.helpOpen && pane.searchBox && pane.searchBox->focused()) {
        pane.searchBox->loseFocus();
    }
    setVisible(pane.searchClearBtn, !pane.searchText.empty());
    if (pane.incomingDivider) pane.incomingDivider->hide();

    UpdatePaneHeaderHighlights(pane);

    if (pane.searchHint && pane.searchBox) {
        const bool showHint = pane.searchText.empty() && !pane.searchBox->focused();
        setVisible(pane.searchHint, showHint);
    }

    if (pane.emptyText) {
        if (total == 0 && !pane.drawer.visible) {
            constexpr float kEmptyFontH = 0.017f;
            const RglVector2 emptyTextSize{kEmptyFontH * aspect, kEmptyFontH};
            const float maxEmptyW = std::max(0.080f, pane.innerW - 0.036f);
            std::string emptyMsg;
            if (!pane.searchText.empty()) {
                std::string qDisplay = PadTrailingCjk(TrimSpaces(pane.searchText));
                emptyMsg = FormatLoc1Str("ui_inv_no_match", "No items match \"%s\"", qDisplay.c_str());
                if (MeasureTextWidth(emptyMsg, emptyTextSize) > maxEmptyW) {
                    const float shellW = MeasureTextWidth(FormatLoc1Str("ui_inv_no_match", "No items match \"%s\"", ""), emptyTextSize);
                    const float qBudget = maxEmptyW - shellW;
                    if (qBudget > 0.020f) {
                        qDisplay = TruncateSingleLineWithEllipsis(qDisplay, qBudget, emptyTextSize);
                        emptyMsg = FormatLoc1Str("ui_inv_no_match", "No items match \"%s\"", qDisplay.c_str());
                    }
                    emptyMsg = TruncateSingleLineWithEllipsis(emptyMsg, maxEmptyW, emptyTextSize);
                }
            } else {
                emptyMsg = TruncateSingleLineWithEllipsis(LocText("ui_inv_no_items", "No items"), maxEmptyW, emptyTextSize);
            }
            SetWidgetTextSafe(pane.emptyText, emptyMsg);
            pane.emptyText->show();
        } else {
            pane.emptyText->hide();
        }
    }

    constexpr float kNameFontH = 0.0148f;
    const RglVector2 nameTextSize{kNameFontH * aspect, kNameFontH};

    float curY = kListTopY;
    bool  drawerPlaced = false;

    auto hideRowSlot = [](RowWidgetSlot& slot) {
        slot.boundValid    = false;
        slot.boundLocked   = false;
        slot.boundSelected = false;
        slot.boundIncoming = false;
        slot.boundKey64    = 0;
        slot.boundSlotIdx  = -1;
        if (slot.hitBtn)      slot.hitBtn->hide();
        if (slot.dividerLine) slot.dividerLine->hide();
        if (slot.incomingBar) slot.incomingBar->hide();
        if (slot.thumbBg)     slot.thumbBg->hide();
        if (slot.thumbIcon)   slot.thumbIcon->hide();
        if (slot.nameText)    slot.nameText->hide();
        if (slot.qtyText)     slot.qtyText->hide();
        if (slot.priceText)   slot.priceText->hide();
        if (slot.weightText)  slot.weightText->hide();
        if (slot.arrowBtn)    slot.arrowBtn->hide();
        if (slot.lockBtn)     slot.lockBtn->hide();
    };

    for (int32_t i = 0; i < kViewportRows; ++i) {
        RowWidgetSlot& slot = pane.rows[i];
        const int32_t dataIdx = pane.scrollTop + i;
        if (dataIdx >= total) {
            hideRowSlot(slot);
            continue;
        }

        const VisualItemRow& row = pane.filteredRows[static_cast<size_t>(dataIdx)];
        const bool isFirstIncomingAfterNormal =
            row.isSessionIncoming && dataIdx > 0 &&
            !pane.filteredRows[static_cast<size_t>(dataIdx - 1)].isSessionIncoming;

        if (isFirstIncomingAfterNormal && i > 0) {
            if (curY - kIncomingGapH - kRowH < kListBotY - 0.002f) {
                hideRowSlot(slot);
                continue;
            }
            const float divY = curY - kIncomingGapH * 0.5f - 0.0011f;
            if (pane.incomingDivider) {
                pane.incomingDivider->setPosition(RglVector2{pane.colGeom.contentX + 0.010f, divY});
                pane.incomingDivider->show();
            }
            curY -= kIncomingGapH;
        }

        const float rowY = curY - kRowH;
        if (rowY < kListBotY - 0.002f) {
            hideRowSlot(slot);
            continue;
        }

        PositionRowSlotY(pane, slot, rowY);

        const int32_t rowSlotIdx = row.sourceSlots.empty() ? -1 : row.sourceSlots[0];
        const bool selected    = IsSameRowIdentity(pane, row, pane.selectedKey64, pane.selectedIsIncoming, pane.selectedSlotIdx);
        const bool keyChanged  = (!slot.boundValid || slot.boundKey64 != row.exactKey64 ||
                                  (pane.orderedSlotMode && slot.boundSlotIdx != rowSlotIdx));
        const bool lockChanged = (!slot.boundValid || slot.boundLocked != row.locked);
        const bool tierChanged = (!slot.boundValid || slot.boundTier != row.modifierTier);
        const bool selChanged  = (!slot.boundValid || slot.boundSelected != selected);
        const bool incChanged  = (!slot.boundValid || slot.boundIncoming != row.isSessionIncoming);

        slot.boundValid    = true;
        slot.boundLocked   = row.locked;
        slot.boundSelected = selected;
        slot.boundIncoming = row.isSessionIncoming;
        slot.boundTier     = row.modifierTier;
        slot.boundKey64    = row.exactKey64;
        slot.boundSlotIdx  = rowSlotIdx;

        const PaneColumnGeom& g = pane.colGeom;
        const bool hovered = !overHelp && !st.customDragging &&
                             IsPointInRect(cursor, g.hoverMinX, slot.y, g.hoverMaxX - g.hoverMinX, slot.h);
        if (hovered) pane.hoveredRowIdx = i;

        if (slot.hitBtn) {
            slot.hitBtn->show();
            if (selChanged || incChanged) {
                const uint32_t idleFill = row.isSessionIncoming
                    ? kColorIncomingRowBg
                    : ((i % 2 == 0) ? kColorRowEvenGlaze : kColorRowOddGlaze);
                SetRowHitBtnMesh(slot.hitBtn, 4, g.glazeOffX, g.glazeW, slot.h,
                                 selected ? kColorRowSelected : idleFill);
            }
        }
        const bool isLastNormalBeforeIncoming =
            !row.isSessionIncoming && (dataIdx + 1 < total) &&
            pane.filteredRows[static_cast<size_t>(dataIdx + 1)].isSessionIncoming;
        const bool isDrawerOwner =
            pane.drawer.visible &&
            IsSameRowIdentity(pane, row, pane.drawer.targetKey64, pane.drawer.targetIsIncoming, pane.drawer.targetSlotIdx);
        const bool canPlaceDrawerBelow = isDrawerOwner && (rowY - kDrawerH - 0.002f >= kListBotY - 0.002f);

        if (slot.dividerLine) {
            if (isLastNormalBeforeIncoming || canPlaceDrawerBelow) slot.dividerLine->hide();
            else slot.dividerLine->show();
        }
        if (slot.incomingBar) {
            if (row.isSessionIncoming) slot.incomingBar->show();
            else slot.incomingBar->hide();
        }

        if (slot.thumbBg) {
            slot.thumbBg->show();
            if (tierChanged) {
                const uint32_t tierCol = GetModifierTierBorderColor(row.modifierTier);
                if (RglMesh* brd = slot.thumbBg->meshes()[1]) {
                    SetMeshMaterialColor(brd, tierCol);
                }
            }
        }
        if (slot.thumbIcon) {
            slot.thumbIcon->show();
            if (keyChanged) {
                BindItemThumbnailToWidget(slot.thumbIcon, MbItem{row.itemId, row.itemFlags},
                                          pane.troopNo, slot.thumbW, slot.thumbH, aspect);
            }
        }
        if (slot.nameText) {
            slot.nameText->show();
            bool twoLines = false;
            std::string labelSrc = !row.baseName.empty() ? row.baseName : row.displayName;
            if (pane.orderedSlotMode && row.orderedRank > 0) {
                labelSrc = "#" + std::to_string(row.orderedRank) + " " + labelSrc;
            }
            if (row.consumableMax > 0) {
                char abuf[32]{};
                std::snprintf(abuf, sizeof(abuf), IsCjkUi() ? " (%d/%d )" : " (%d/%d)",
                              row.consumableRemaining, row.consumableMax);
                labelSrc = PadTrailingCjk(TrimTrailingSpaces(labelSrc)) + abuf;
            }
            const std::string wrapped = WrapTextTwoLinesWithEllipsis(labelSrc, slot.nameW - 0.002f, nameTextSize, twoLines);
            slot.nameText->setTextPosition(RglVector2{0.0f, twoLines ? CalcTwoLineTextY(slot.h, kNameFontH)
                                                                     : CalcSingleLineTextY(slot.h, kNameFontH)});
            slot.nameText->setTextColor(kColorInkDark);
            SetWidgetTextSafe(slot.nameText, wrapped);
        }
        if (slot.qtyText) {
            slot.qtyText->show();
            char qbuf[32]{};
            std::snprintf(qbuf, sizeof(qbuf), "%d", row.quantity);
            slot.qtyText->setTextColor((row.quantity > 1) ? kColorInkDark : kColorInkMuted);
            FitSingleLineTextToWidget(slot.qtyText, qbuf, g.colQtyW - 0.002f, 0.0145f, 0.72f, aspect);
            CenterWidgetTextInk(slot.qtyText, true, true);
        }
        if (slot.priceText) {
            slot.priceText->show();
            FitSingleLineTextToWidget(slot.priceText, FormatExactListPrice(row.unitPrice), g.colPriceW - 0.002f, 0.0148f, 0.70f, aspect);
            CenterWidgetTextInk(slot.priceText, true, true);
        }
        if (slot.weightText) {
            slot.weightText->show();
            char wbuf[32]{};
            std::snprintf(wbuf, sizeof(wbuf), "%.1f", static_cast<double>(row.unitWeight));
            FitSingleLineTextToWidget(slot.weightText, wbuf, g.colWeightW - 0.002f, 0.0145f, 0.72f, aspect);
            CenterWidgetTextInk(slot.weightText, true, true);
        }
        if (slot.arrowBtn) {
            if (hovered) slot.arrowBtn->show();
            else slot.arrowBtn->hide();
        }
        if (slot.lockBtn && pane.isRightPane) {
            if (keyChanged || lockChanged) {
                ApplyLockBadgeVisual(slot.lockBtn, slot.lockW, slot.lockH, row.locked);
                if (row.locked) {
                    SetWidgetTooltipSafe(slot.lockBtn,
                                         LocText("ui_inv_locked_unlock_tip", "Locked (click to unlock)"));
                } else {
                    SetWidgetTooltipSafe(slot.lockBtn, LocText("ui_inv_lock", "Lock"));
                }
            }
            if (row.locked || hovered || selected) slot.lockBtn->show();
            else slot.lockBtn->hide();
        }

        curY -= kRowStep;

        if (canPlaceDrawerBelow) {
            const float dx = pane.colGeom.contentX + 0.002f;
            const float dw = std::max(0.180f, pane.colGeom.contentW - 0.004f);
            const float dy = rowY - kDrawerH - 0.002f;
            PositionInlineBatchDrawer(pane, dx, dy, dw);
            drawerPlaced = true;
            curY = dy - 0.003f;
        }
    }

    PaneScrollMetrics finalScrollMetrics = scrollMetrics;
    if (pane.drawer.visible && !drawerPlaced) {
        CloseBatchDrawer(pane);
        finalScrollMetrics = GetPaneScrollMetrics(pane);
        pane.scrollTop = std::clamp(pane.scrollTop, 0, finalScrollMetrics.maxTop);
        st.dirtyRefresh = true;
    } else {
        const bool vis = pane.drawer.visible && drawerPlaced;
        auto& d = pane.drawer;
        setVisible(d.bgPanel, vis);
        setVisible(d.minusBtn, vis);
        setVisible(d.slider, vis);
        setVisible(d.plusBtn, vis);
        setVisible(d.numBox, vis);
        setVisible(d.confirmBtn, vis);
    }

    SyncSlimScrollbar(pane.vScrollbar,
                      pane.sbX, kListBotY, pane.sbW, kListH,
                      pane.scrollTop, finalScrollMetrics.visibleForBar, total,
                      false,
                      kColorScrollTrack, kColorScrollThumb, kColorScrollThumbHover,
                      overHelp ? RglVector2{-1.0f, -1.0f} : cursor);

    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter) return;
    const float wt = adapter->calcInventoryWeight(pane.troopNo);
    auto appendFullTag = [](std::string& dst) {
        const std::string fullLbl = PadTrailingCjk(TrimSpaces(LocText("ui_inv_full", "Full")));
        dst = PadTrailingCjk(TrimTrailingSpaces(dst)) + " (" + fullLbl;
        if (IsCjkUi() && !dst.empty() && dst.back() != ' ') dst.push_back(' ');
        dst.push_back(')');
    };
    auto showFooterWeight = [&]() {
        if (!pane.footerWtText) return;
        pane.footerWtText->setPosition(RglVector2{pane.innerX + pane.innerW * 0.50f, kFooterY});
        pane.footerWtText->setUpperRight(RglVector2{pane.footerWtW, kFooterH});
        pane.footerWtText->show();
        pane.footerWtText->setTextColor(kColorFooterInk);
        SetWidgetTextSafe(pane.footerWtText, NormalizeFooterColon(
            FormatLoc1Float("ui_weight", "Weight: %2.1f", wt)));
        AlignWidgetTextInkRight(pane.footerWtText, pane.footerWtW, true);
    };

    int32_t footerState = 0; // 0 = normal, 2 = empty/trade-left
    if (pane.footerMidText) pane.footerMidText->hide();
    if (pane.isRightPane) {
        if (!g_config.use_dynamic_inventory) {
            const int32_t used = adapter->getUsedSlots(pane.troopNo);
            const int32_t cap  = adapter->getMaxSlots(pane.troopNo);
            const bool isFull  = (used >= cap);
            if (pane.footerCapText) {
                pane.footerCapText->setPosition(RglVector2{pane.innerX + 0.011f, kFooterY});
                pane.footerCapText->setUpperRight(RglVector2{pane.footerCapW, kFooterH});
                pane.footerCapText->show();
                pane.footerCapText->setTextColor(isFull ? kColorFooterOverInk : kColorFooterInk);
                SetWidgetTextSafe(pane.footerCapText, NormalizeFooterColon(
                    FormatLoc2Int("ui_inv_capacity_value", "Capacity: %d / %d", used, cap)));
                AlignWidgetTextInkLeft(pane.footerCapText, 0.0f, true);
                const std::string sklName = TrimTrailingSpaces(GetDynamicSkillName(kSkillInvManagement, "Inventory Management"));
                std::string tip1 = TrimTrailingSpaces(FormatLoc2Int("ui_inv_inv_capacity_value", "Inventory Capacity: %d / %d", used, cap));
                if (isFull) appendFullTag(tip1);
                const std::string tip2 = FormatLoc1Str("ui_inv_capacity_skill_hint", "Increased by %s skill", sklName.c_str());
                SetWidgetTooltipSafe(pane.footerCapText, tip1 + "\n" + tip2);
            }
            showFooterWeight();
        } else {
            const StatusBarOverride ov = GetInventoryStatusBarOverride();
            constexpr float kFooterPadX = 0.011f;
            const float ovMaxW = pane.innerW - 2.0f * kFooterPadX;
            if (ov.active) {
                const std::string leftDisp   = NormalizeTooltipText(NormalizeFooterColon(ov.text));
                const std::string centerDisp = NormalizeTooltipText(NormalizeFooterColon(ov.centerText));
                const std::string rightDisp  = NormalizeTooltipText(NormalizeFooterColon(ov.rightText));
                const bool hasL = !leftDisp.empty() && pane.footerCapText != nullptr;
                const bool hasC = !centerDisp.empty() && pane.footerMidText != nullptr;
                const bool hasR = !rightDisp.empty() && pane.footerWtText != nullptr;

                if (!hasL && pane.footerCapText) pane.footerCapText->hide();
                if (!hasC && pane.footerMidText) pane.footerMidText->hide();
                if (!hasR && pane.footerWtText)  pane.footerWtText->hide();

                constexpr float kSplitGap = 0.008f;
                const RglVector2 baseSize{0.0160f * aspect, 0.0160f};

                auto renderLeft = [&](float x, float w, float minScale) {
                    pane.footerCapText->setPosition(RglVector2{x, kFooterY});
                    pane.footerCapText->setUpperRight(RglVector2{w, kFooterH});
                    pane.footerCapText->show();
                    pane.footerCapText->setTextColor(ov.colorArgb != 0U ? ov.colorArgb : kColorFooterInk);
                    FitSingleLineTextToWidget(pane.footerCapText, leftDisp, w - 0.002f, 0.0160f, minScale, aspect);
                    AlignWidgetTextInkLeft(pane.footerCapText, 0.0f, true);
                };
                auto renderCenter = [&](float x, float w, float minScale) {
                    pane.footerMidText->setPosition(RglVector2{x, kFooterY});
                    pane.footerMidText->setUpperRight(RglVector2{w, kFooterH});
                    pane.footerMidText->show();
                    pane.footerMidText->setTextColor(ov.centerColorArgb != 0U ? ov.centerColorArgb : kColorFooterInk);
                    FitSingleLineTextToWidget(pane.footerMidText, centerDisp, w - 0.002f, 0.0160f, minScale, aspect);
                    CenterWidgetTextInk(pane.footerMidText, true, true);
                };
                auto renderRight = [&](float x, float w, float minScale) {
                    pane.footerWtText->setPosition(RglVector2{x, kFooterY});
                    pane.footerWtText->setUpperRight(RglVector2{w, kFooterH});
                    pane.footerWtText->show();
                    pane.footerWtText->setTextColor(ov.rightColorArgb != 0U ? ov.rightColorArgb : kColorFooterInk);
                    FitSingleLineTextToWidget(pane.footerWtText, rightDisp, w - 0.002f, 0.0160f, minScale, aspect);
                    AlignWidgetTextInkRight(pane.footerWtText, w, true);
                };

                if (hasL && hasC && hasR) {
                    const float mL = MeasureTextWidth(leftDisp, baseSize) + 0.006f;
                    const float mC = MeasureTextWidth(centerDisp, baseSize) + 0.006f;
                    const float mR = MeasureTextWidth(rightDisp, baseSize) + 0.006f;
                    const float avail = std::max(0.060f, ovMaxW - 2.0f * kSplitGap);
                    if (mL + mC + mR <= avail) {
                        const float leftX  = pane.innerX + kFooterPadX;
                        const float rightX = pane.innerX + pane.innerW - kFooterPadX - mR;
                        renderLeft(leftX, mL, 0.68f);
                        renderRight(rightX, mR, 0.68f);

                        RglVector4 lMin{}, lMax{}, rMin{}, rMax{};
                        const float leftInkRight = GetWidgetTextInkBounds(pane.footerCapText, lMin, lMax)
                            ? (leftX + lMax.x) : (leftX + mL);
                        const float rightInkLeft = GetWidgetTextInkBounds(pane.footerWtText, rMin, rMax)
                            ? (rightX + rMin.x) : rightX;
                        const float minMidL   = leftInkRight + kSplitGap;
                        const float maxMidR   = rightInkLeft - kSplitGap;
                        const float availMidW = std::max(0.010f, maxMidR - minMidL);

                        pane.footerMidText->setPosition(RglVector2{minMidL, kFooterY});
                        pane.footerMidText->setUpperRight(RglVector2{availMidW, kFooterH});
                        pane.footerMidText->show();
                        pane.footerMidText->setTextColor(ov.centerColorArgb != 0U ? ov.centerColorArgb : kColorFooterInk);
                        FitSingleLineTextToWidget(pane.footerMidText, centerDisp, availMidW - 0.002f, 0.0160f, 0.68f, aspect);

                        RglVector4 cMin{}, cMax{};
                        if (GetWidgetTextInkBounds(pane.footerMidText, cMin, cMax)) {
                            const float inkHalfW   = 0.5f * (cMax.x - cMin.x);
                            const float barCenterX = pane.innerX + pane.innerW * 0.5f;
                            const float midLo = minMidL + inkHalfW;
                            const float midHi = maxMidR - inkHalfW;
                            const float desiredCenterX = (midLo <= midHi)
                                ? std::clamp(barCenterX, midLo, midHi)
                                : (0.5f * (minMidL + maxMidR));
                            const float curCenterX = minMidL + 0.5f * (cMin.x + cMax.x);
                            const float dy = kFooterH * 0.5f - 0.5f * (cMin.y + cMax.y);
                            TranslateWidgetTextMesh(pane.footerMidText, desiredCenterX - curCenterX, dy);
                        } else {
                            CenterWidgetTextInk(pane.footerMidText, true, true);
                        }
                    } else {
                        const float sum = std::max(0.001f, mL + mC + mR);
                        const float leftW  = avail * (mL / sum);
                        const float rightW = avail * (mR / sum);
                        const float midW   = std::max(0.0f, avail - leftW - rightW);
                        const float leftX  = pane.innerX + kFooterPadX;
                        const float midX   = leftX + leftW + kSplitGap;
                        const float rightX = pane.innerX + pane.innerW - kFooterPadX - rightW;
                        renderLeft(leftX, leftW, 0.68f);
                        renderCenter(midX, midW, 0.68f);
                        renderRight(rightX, rightW, 0.68f);
                    }
                } else if (hasL && hasR) {
                    const float measuredRight = MeasureTextWidth(rightDisp, baseSize) + 0.006f;
                    const float rightW = std::clamp(measuredRight, ovMaxW * 0.34f, ovMaxW * 0.50f);
                    const float leftW  = std::max(0.050f, ovMaxW - rightW - kSplitGap);
                    renderLeft(pane.innerX + kFooterPadX, leftW, 0.72f);
                    renderRight(pane.innerX + pane.innerW - kFooterPadX - rightW, rightW, 0.72f);
                } else if (hasL && hasC) {
                    const float measuredCenter = MeasureTextWidth(centerDisp, baseSize) + 0.006f;
                    const float midW  = std::clamp(measuredCenter, ovMaxW * 0.34f, ovMaxW * 0.50f);
                    const float leftW = std::max(0.050f, ovMaxW - midW - kSplitGap);
                    renderLeft(pane.innerX + kFooterPadX, leftW, 0.72f);
                    renderCenter(pane.innerX + kFooterPadX + leftW + kSplitGap, midW, 0.72f);
                } else if (hasC && hasR) {
                    const float measuredRight = MeasureTextWidth(rightDisp, baseSize) + 0.006f;
                    const float rightW = std::clamp(measuredRight, ovMaxW * 0.34f, ovMaxW * 0.50f);
                    const float midW   = std::max(0.050f, ovMaxW - rightW - kSplitGap);
                    renderCenter(pane.innerX + kFooterPadX, midW, 0.72f);
                    renderRight(pane.innerX + pane.innerW - kFooterPadX - rightW, rightW, 0.72f);
                } else if (hasL) {
                    renderLeft(pane.innerX + kFooterPadX, ovMaxW, 0.78f);
                } else if (hasC) {
                    renderCenter(pane.innerX + kFooterPadX, ovMaxW, 0.78f);
                } else if (hasR) {
                    renderRight(pane.innerX + kFooterPadX, ovMaxW, 0.78f);
                }
            } else {
                if (pane.footerCapText) {
                    pane.footerCapText->setPosition(RglVector2{pane.innerX + kFooterPadX, kFooterY});
                    pane.footerCapText->setUpperRight(RglVector2{pane.footerCapW, kFooterH});
                    pane.footerCapText->hide();
                }
                showFooterWeight();
            }
        }
    } else {
        st.leftFooterHintKind = 0;
        if (st.originalMode == kInvModeTrade) {
            footerState = 2;
            if (pane.footerCapText) pane.footerCapText->hide();
            if (pane.footerWtText)  pane.footerWtText->hide();
        } else if (LeftContainerHasFiniteCapacity(st, win)) {
            const int32_t used = adapter->getUsedSlots(pane.troopNo);
            const int32_t cap  = adapter->getMaxSlots(pane.troopNo);
            const bool isFull  = (used >= cap);
            if (pane.footerCapText) {
                pane.footerCapText->show();
                pane.footerCapText->setTextColor(isFull ? kColorFooterOverInk : kColorFooterInk);
                SetWidgetTextSafe(pane.footerCapText, NormalizeFooterColon(
                    FormatLoc2Int("ui_inv_capacity_value", "Capacity: %d / %d", used, cap)));
                AlignWidgetTextInkLeft(pane.footerCapText, 0.0f, true);
                std::string tip = (st.originalMode == kInvModeChest)
                    ? TrimTrailingSpaces(FormatLoc2Int("ui_inv_chest_capacity_value", "Chest Capacity: %d / %d", used, cap))
                    : TrimTrailingSpaces(FormatLoc2Int("ui_inv_capacity_value", "Capacity: %d / %d", used, cap));
                if (isFull) appendFullTag(tip);
                SetWidgetTooltipSafe(pane.footerCapText, tip);
            }
            showFooterWeight();
        } else {
            if (pane.footerCapText) {
                if (st.leftOrderedSlots || st.isBattleMode) {
                    st.leftFooterHintKind = st.leftOrderedSlots ? 1 : 2;
                    const std::string hint = st.leftOrderedSlots
                        ? TrimTrailingSpaces(LocText("ui_inv_footer_queue_hint", "Drag or Up / Down to sort"))
                        : TrimTrailingSpaces(LocText("ui_inv_footer_battle_hint", "Battle changes revert after"));
                    pane.footerCapText->show();
                    pane.footerCapText->setTextColor(kColorInkSubtle);
                    FitSingleLineTextToWidget(pane.footerCapText, hint, pane.footerCapW - 0.002f, 0.0148f, 0.72f, aspect);
                    AlignWidgetTextInkLeft(pane.footerCapText, 0.0f, true);
                    SetWidgetTooltipSafe(pane.footerCapText, "");
                } else {
                    pane.footerCapText->hide();
                }
            }
            showFooterWeight();
        }
    }

    if (pane.footerBg && pane.lastFooterState != footerState) {
        pane.lastFooterState = footerState;
        const uint32_t bgCol  = (footerState == 2) ? kColorFooterEmptyBg : kColorFooterBg;
        const uint32_t brdCol = (footerState == 2) ? kColorFooterEmptyBorder : kColorFooterBorder;
        if (RglMesh* m0 = pane.footerBg->meshes()[0]) SetMeshMaterialColor(m0, bgCol);
        if (RglMesh* m1 = pane.footerBg->meshes()[1]) SetMeshMaterialColor(m1, brdCol);
    }
}

void UpdatePaneHeaderTitlesAndGold(ListWindowState& st, MbInventoryWindow* win) {
    MbGame* game = GetGame();
    if (!game || !win) return;
    const float aspect = GetAspectComp();
    constexpr float kTitleFontH   = 0.0175f;
    constexpr float kTitleGoldGap = 0.008f;
    constexpr float kMinTitleW    = 0.048f;
    const RglVector2 titleSize{kTitleFontH * aspect, kTitleFontH};

    auto showGoldText = [&](RglWidget* goldWgt, int32_t goldAmount) -> float {
        if (!goldWgt) return 0.0f;
        const std::string curStr = FormatCurrencyNative(goldAmount);
        const std::string fullGold = FormatLoc1Str("ui_money_value", "Money: %s", curStr.c_str());
        const float goldW = goldWgt->upperRight().x;
        FitSingleLineTextToWidget(goldWgt, fullGold, goldW - 0.002f, 0.0148f, 0.65f, aspect);
        AlignWidgetTextInkRight(goldWgt, goldW, true);
        goldWgt->show();
        RglVector4 bMin{}, bMax{};
        if (GetWidgetTextInkBounds(goldWgt, bMin, bMax) && bMax.x > bMin.x) {
            return bMax.x - bMin.x;
        }
        return MeasureTextWidth(fullGold, goldWgt->textSize());
    };

    auto calcTitleMaxW = [&](const PaneState& pane, bool showingGold, float measuredGoldW) -> float {
        if (!showingGold) {
            return pane.titleMaxW;
        }
        const float avail = (pane.goldRight - measuredGoldW - kTitleGoldGap) - pane.titleX;
        return std::max(kMinTitleW, std::min(pane.titleMaxW, avail));
    };

    if (const MbTroop* player = game->getTroopSafe(st.rightPane.troopNo)) {
        const float rightGoldW = showGoldText(st.rightPane.goldText, player->gold());
        if (st.rightPane.titleText) {
            const float rightTitleMaxW = calcTitleMaxW(st.rightPane, true, rightGoldW);
            const std::string pName = TruncateSingleLineWithEllipsis(
                GetTroopDisplayName(player), rightTitleMaxW, titleSize);
            SetWidgetTextSafe(st.rightPane.titleText, pName);
            AlignWidgetTextInkLeft(st.rightPane.titleText, 0.0f, true);
        }
    }

    const bool showLeftGold = (st.originalMode == kInvModeTrade);
    const LeftTitleOverride leftOv = GetInventoryLeftTitleOverride();
    st.lastLeftTitleGen = leftOv.generation;
    std::string leftTitle;
    if (leftOv.active && !leftOv.text.empty()) {
        leftTitle = leftOv.text;
    } else if (st.originalMode == kInvModeTrade) {
        if (const MbTroop* m = game->getTroopSafe(st.leftPane.troopNo)) {
            leftTitle = GetTroopDisplayName(m);
        }
    } else if (st.originalMode == kInvModeLoot) {
        leftTitle = TrimTrailingSpaces(LocText("ui_loot", "Loot"));
    } else if (st.originalMode == kInvModeChest) {
        if (const MbTroop* c = game->getTroopSafe(st.leftPane.troopNo)) {
            leftTitle = GetTroopDisplayName(c);
        }
        leftTitle = ResolveChestDisplayTitle(leftTitle, TrimTrailingSpaces(LocText("ui_chest", "Chest")));
    } else {
        leftTitle = TrimTrailingSpaces(LocText("ui_dump", "Discard"));
    }

    float leftGoldW = 0.0f;
    if (showLeftGold) {
        const MbTroop* merchant = game->getTroopSafe(st.leftPane.troopNo);
        leftGoldW = showGoldText(st.leftPane.goldText, merchant ? merchant->gold() : 0);
    } else {
        if (st.leftPane.goldText) st.leftPane.goldText->hide();
    }
    if (st.leftPane.titleText) {
        const float maxW = calcTitleMaxW(st.leftPane, showLeftGold, leftGoldW);
        SetWidgetTextSafe(st.leftPane.titleText, TruncateSingleLineWithEllipsis(leftTitle, maxW, titleSize));
        AlignWidgetTextInkLeft(st.leftPane.titleText, 0.0f, true);
    }
}

} // namespace wse2inv::list_ui
