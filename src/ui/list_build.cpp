#include "ui/list_internal.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace wse2inv::list_ui {

namespace {

PaneColumnGeom ComputePaneColumnGeom(const PaneState& pane, float aspect) {
    PaneColumnGeom g{};
    // Scrollbar is embedded on the outer wood frame; content width never shifts.
    g.contentX = pane.innerX;
    g.contentW = pane.innerW;

    // Keep 16:9 / ultrawide (aspect <= 0.75) layout identical; on narrower 4:3 aspects
    // cap thumbnail width (preserving 1:1 pixel square) and widen numeric columns so
    // labels and values never clip or collide with sort indicators.
    const bool isNarrowAspect = (aspect > 0.755f);
    if (isNarrowAspect) {
        g.thumbW = std::min(kThumbH * aspect, 0.0540f);
        g.thumbH = g.thumbW / aspect;
    } else {
        g.thumbH = kThumbH;
        g.thumbW = kThumbH * aspect;
    }

    const float rightEdge = g.contentX + g.contentW;
    constexpr float kArrowStripW  = 0.0110f; // ~21px inner parchment strip for box-free hover chevron
    constexpr float kOuterEdgePad = 0.0050f;
    const float thumbNameGap      = isNarrowAspect ? 0.0085f : 0.0110f;
    constexpr float kColGapPW     = 0.0035f;
    constexpr float kColGapQP     = 0.0035f;

    const float thumbLeftPad = pane.isRightPane ? kArrowStripW : kOuterEdgePad;
    const float rightPad     = pane.isRightPane ? kOuterEdgePad : kArrowStripW;

    g.thumbX     = g.contentX + thumbLeftPad;
    g.glazeOffX  = (g.thumbX + g.thumbW) - g.contentX;
    g.glazeW     = std::max(0.020f, g.contentW - g.glazeOffX);

    const float colScale = isNarrowAspect ? (aspect / 0.75f) : 1.0f;
    g.colQtyW    = 0.0270f * std::min(colScale, 1.15f);
    g.colPriceW  = 0.0420f * std::min(colScale, 1.12f);
    g.colWeightW = 0.0310f * std::min(colScale, 1.15f);

    g.colWeightX = rightEdge - rightPad - g.colWeightW;
    g.colPriceX  = g.colWeightX - kColGapPW - g.colPriceW;
    g.colQtyX    = g.colPriceX - kColGapQP - g.colQtyW;
    g.colTypeX   = g.thumbX;
    g.colTypeW   = g.thumbW;
    g.nameX      = g.thumbX + g.thumbW + thumbNameGap;
    g.colItemX   = g.nameX;
    g.colItemW   = std::max(0.050f, g.colQtyX - g.colItemX - 0.0040f);
    g.nameW      = g.colItemW;

    // Inline box-free transfer chevrons staying strictly inside the wood frame.
    g.hoverMinX = g.contentX;
    g.hoverMaxX = rightEdge;
    g.arrowW    = kArrowStripW;
    if (pane.isRightPane) {
        g.arrowX      = g.contentX;
        g.lockH       = 0.0155f;
        g.lockW       = g.lockH * aspect;
        g.lockX       = rightEdge - g.lockW - 0.0006f;
        g.lockYOffset = kRowH - g.lockH - 0.0006f;
    } else {
        g.arrowX      = rightEdge - kArrowStripW;
        g.lockH       = 0.0f;
        g.lockW       = 0.0f;
        g.lockX       = 0.0f;
        g.lockYOffset = 0.0f;
    }
    return g;
}

float ComputeDrawerConfirmW(float dw) {
    const float confirmOffX = kDrawerPadX + kDrawerStepBtnW + kDrawerGap + kDrawerSliderW +
                              kDrawerGap + kDrawerStepBtnW + kDrawerGap + 0.002f +
                              kDrawerNumW + kDrawerGap + 0.002f;
    return std::max(0.056f, (dw - kDrawerPadX) - confirmOffX);
}

void BuildPaneHeaderTitleAndGold(RglContainerWidget* root, PaneState& pane,
                                 float titleX, float goldRight, float titleMaxW) {
    constexpr float kGoldW        = 0.168f;
    constexpr float kTitleGoldGap = 0.008f;
    constexpr float kMinTitleW    = 0.048f;
    const float goldMaxW = std::min(kGoldW, std::max(0.080f, goldRight - titleX - kMinTitleW - kTitleGoldGap));
    const float goldX    = goldRight - goldMaxW;

    pane.titleX    = titleX;
    pane.goldRight = goldRight;
    pane.titleMaxW = titleMaxW;

    pane.titleText = CreateCleanText(root, "", titleX, kHeaderY, pane.titleMaxW, kHeaderH,
                                     0.0175f, kColorInkDark, kTextFlagLeftAlign | kTextFlagSingleLine);
    pane.goldText  = CreateCleanText(root, "", goldX, kHeaderY, goldMaxW, kHeaderH,
                                     0.0148f, kColorGoldHeaderInk, kTextFlagRightAlign | kTextFlagSingleLine);
}

void BuildPaneUi(ListWindowState& st, PaneState& pane, RglContainerWidget* root) {
    const float px     = pane.paneX;
    const float pw     = pane.paneW;
    const float ix     = px + 0.008f;
    const float iw     = pw - 0.016f;
    const float aspect = GetAspectComp();
    pane.innerX = ix;
    pane.innerW = iw;
    pane.sbW    = 0.0046f;
    const float sbHitW = 0.0090f;
    const float sbHitX = pane.isRightPane ? (px + pw - sbHitW) : px;
    pane.sbX    = pane.isRightPane ? (px + pw - 0.0040f - pane.sbW * 0.5f)
                                   : (px + 0.0040f - pane.sbW * 0.5f);

    // 1. Top Header Bar
    (void)CreateSolidBarWidget(root, ix, kHeaderY - 0.0014f, iw, 0.0014f, 0.0f, kColorHeaderDivider);

    constexpr float kBatchW = 0.032f;
    constexpr float kBatchH = 0.026f;
    const float batchY = kHeaderY + (kHeaderH - kBatchH) * 0.5f;
    const float batchX = pane.isRightPane ? (ix + 0.001f) : (ix + iw - kBatchW - 0.001f);

    pane.batchBtn = CreateBeveledButton(
        root, "", batchX, batchY, kBatchW, kBatchH, 0.015f,
        kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (pane.batchBtn) {
        const auto ic = pane.isRightPane ? wse2_inv::assets::UiIcon::ArrowDoubleLeft
                                         : wse2_inv::assets::UiIcon::ArrowDoubleRight;
        SetButtonIconOverlay(pane.batchBtn, ic, kBatchW, kBatchH, 0.0155f, kColorBtnInk);
        std::string batchTip;
        if (!pane.isRightPane) {
            batchTip = (st.originalMode == kInvModeTrade) ? LocText("ui_inv_buy_all", "Buy All")
                                                          : LocText("ui_inv_take_all", "Take All");
        } else {
            if (st.originalMode == kInvModeTrade) batchTip = LocText("ui_inv_sell_unlocked", "Sell Unlocked");
            else if (st.originalMode == kInvModeChest) batchTip = LocText("ui_inv_store_unlocked", "Store Unlocked");
            else batchTip = LocText("ui_inv_discard_unlocked", "Discard Unlocked");
        }
        SetWidgetTooltipSafe(pane.batchBtn, batchTip);
    }

    constexpr float kGoldBtnH     = 0.025f;
    const float goldBtnY          = kHeaderY + (kHeaderH - kGoldBtnH) * 0.5f;
    constexpr float kTitleGoldGap = 0.008f;
    constexpr float kMinTitleW    = 0.048f;
    if (pane.isRightPane) {
        // Right header: [<<] [Player Title] [Gold Text] [?]
        constexpr float kHelpW = 0.024f;
        const float helpX     = ix + iw - kHelpW - 0.001f;
        const float titleX    = ix + kBatchW + 0.0080f;
        const float goldRight = helpX - 0.0100f;
        BuildPaneHeaderTitleAndGold(
            root, pane, titleX, goldRight, std::max(kMinTitleW, goldRight - titleX - kTitleGoldGap));

        st.helpBtn = CreateBeveledButton(
            root, "", helpX, goldBtnY, kHelpW, kGoldBtnH, 0.015f,
            kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
        if (st.helpBtn) {
            SetButtonIconOverlay(st.helpBtn, wse2_inv::assets::UiIcon::HelpQuestion,
                                 kHelpW, kGoldBtnH, 0.0155f, kColorBtnInk);
            const float badgeH = 0.0066f;
            const float badgeW = badgeH * aspect;
            st.helpBadge = CreateSolidFramedBox(
                root,
                helpX + kHelpW - badgeW - 0.0014f,
                goldBtnY + kGoldBtnH - badgeH - 0.0014f,
                badgeW, badgeH, kZEdgeScrollbar,
                kColorHelpBadgeFill, kColorHelpBadgeBorder, 0.0011f);
            if (st.helpBadge) {
                st.helpBadge->disable();
                st.helpBadge->hide();
            }
        }
    } else {
        // Left header: [Title] [Gold Text (Trade only)] [>>]
        const float titleX    = ix + 0.0080f;
        const float goldRight = batchX - 0.0100f;
        BuildPaneHeaderTitleAndGold(
            root, pane, titleX, goldRight, std::max(kMinTitleW, batchX - titleX - 0.008f));
    }

    // 2. 5 Equal Beveled Category Tabs
    constexpr float kTabGap = 0.003f;
    const float tabW = (iw - static_cast<float>(kNumCategories - 1) * kTabGap) / static_cast<float>(kNumCategories);
    pane.tabW = tabW;
    pane.tabH = kTabH;

    for (int i = 0; i < kNumCategories; ++i) {
        const std::string lbl = TrimTrailingSpaces(LocText(kCatKeys[i], kCatFallbacks[i]));
        const float tx = ix + static_cast<float>(i) * (tabW + kTabGap);
        pane.catBtns[i] = CreateBeveledButton(
            root, lbl.c_str(), tx, kTabY, tabW, kTabH, 0.0155f,
            i == 0 ? kTintTabActive : kTintTabInactive,
            i == 0 ? kTintTabActiveHover : kTintTabHover,
            kTintTabDown,
            i == 0 ? kColorInkLight : 0xFF3E2A17U);
    }

    // 3. Full-Width Search Box + Outer Frame + Magnifier + Clear 'x' Button
    constexpr float kClrW   = 0.018f;
    constexpr float kClrPad = 0.020f;
    const float searchW     = iw;
    const float searchX     = ix;
    const float glassH      = 0.0135f;
    const float glassW      = glassH * aspect;
    const float glassX      = searchX + 0.0055f;
    const float inputStartX = glassX + glassW + 0.0075f;
    pane.searchInputStartX  = inputStartX;

    (void)CreateSolidFramedBox(root, searchX, kSearchY, searchW, kSearchH, 0.0f,
                               kColorInputBg, kColorInputBorder, 0.0016f);

    const float inputW = std::max(0.060f, (searchX + searchW - kClrPad) - inputStartX);
    pane.searchBox = CreateCleanTextBox(root, "", inputStartX, kSearchY, inputW, kSearchH,
                                        0.0155f, 0.0f, false);
    if (pane.searchBox) {
        pane.searchBox->setMesh(0, nullptr);
        pane.searchBox->meshesInUse()[0] = false;
        pane.searchBox->setMesh(1, nullptr);
        pane.searchBox->meshesInUse()[1] = false;
        pane.searchBox->maxLength() = 48;
        SetWidgetTooltipSafe(pane.searchBox, LocText("ui_inv_search", "Search"));
    }
    (void)CreateIconWidget(root, wse2_inv::assets::UiIcon::SearchGlass,
                           glassX, kSearchY + (kSearchH - glassH) * 0.5f,
                           glassW, glassH, kColorInkMuted);
    pane.searchHint = CreateCleanText(root, TrimTrailingSpaces(LocText("ui_inv_search", "Search")).c_str(),
                                      inputStartX, kSearchY, inputW, kSearchH,
                                      0.0150f, kColorPlaceholder,
                                      kTextFlagLeftAlign | kTextFlagSingleLine);
    if (pane.searchHint) {
        AlignWidgetTextInkLeft(pane.searchHint, 0.0f, true);
    }

    pane.searchClearBtn = CreateFlatButton(
        root, "\xC3\x97", searchX + searchW - kClrW - 0.002f, kSearchY + 0.002f, kClrW, kSearchH - 0.004f,
        0.0160f, 0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U, kColorInkMuted);
    if (pane.searchClearBtn) {
        CenterWidgetTextInk(pane.searchClearBtn, true, true);
        pane.searchClearBtn->zOffset() = 4.0f;
        pane.searchClearBtn->hide();
    }

    // 4. Unified 5-Column Sortable Header (Type | Item | Qty | Price | Weight)
    const PaneColumnGeom g = ComputePaneColumnGeom(pane, aspect);
    pane.colGeom = g;

    (void)CreateSolidBarWidget(root, ix, kColHeadY, iw, kColHeadH, 0.0f, kColorHeaderStrip);
    (void)CreateSolidBarWidget(root, ix, kColHeadY - 0.0014f, iw, 0.0014f, 0.0f, kColorHeaderDivider);

    pane.colTypeBtn   = CreateFlatButton(root, TrimTrailingSpaces(LocText("ui_inv_sort_type", "Type")).c_str(),
                                         g.colTypeX, kColHeadY, g.colTypeW, kColHeadH, 0.0145f,
                                         0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U,
                                         kColorColHdrIdle, kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
    pane.colItemBtn   = CreateFlatButton(root, TrimTrailingSpaces(LocText("ui_inv_col_item", "Item")).c_str(),
                                         g.colItemX, kColHeadY, g.colItemW, kColHeadH, 0.0145f,
                                         0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U,
                                         kColorColHdrIdle, kTextFlagLeftAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
    if (pane.colItemBtn) {
        SetWidgetTooltipSafe(pane.colItemBtn, LocText("ui_inv_sort_name", "Name"));
    }
    pane.colQtyBtn    = CreateFlatButton(root, TrimTrailingSpaces(LocText("ui_inv_col_qty", "Qty")).c_str(),
                                         g.colQtyX, kColHeadY, g.colQtyW, kColHeadH, 0.0145f,
                                         0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U,
                                         kColorColHdrIdle, kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
    pane.colPriceBtn  = CreateFlatButton(root, TrimTrailingSpaces(LocText("ui_inv_col_price", "Price")).c_str(),
                                         g.colPriceX, kColHeadY, g.colPriceW, kColHeadH, 0.0145f,
                                         0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U,
                                         kColorColHdrIdle, kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
    pane.colWeightBtn = CreateFlatButton(root, TrimTrailingSpaces(LocText("ui_inv_col_weight", "Weight")).c_str(),
                                         g.colWeightX, kColHeadY, g.colWeightW, kColHeadH, 0.0145f,
                                         0x00000000U, kColorHeaderHover, kColorHeaderDown, 0x00000000U,
                                         kColorColHdrIdle, kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
    if (pane.colTypeBtn)   SetWidgetTooltipSafe(pane.colTypeBtn,   LocText("ui_inv_sort_type",     "Type"));
    if (pane.colQtyBtn)    SetWidgetTooltipSafe(pane.colQtyBtn,    LocText("ui_inv_sort_quantity", "Quantity"));
    if (pane.colPriceBtn)  SetWidgetTooltipSafe(pane.colPriceBtn,  LocText("ui_inv_sort_price",    "Price"));
    if (pane.colWeightBtn) SetWidgetTooltipSafe(pane.colWeightBtn, LocText("ui_inv_sort_weight",   "Weight"));

    // Dual-layer dark-wood + warm-gold engraved divider between normal and session-incoming sections
    {
        const float divW = std::max(0.020f, g.contentW - 0.020f);
        pane.incomingDivider = CreateCleanText(root, "", g.contentX + 0.010f, kListBotY, divW, 0.0022f, 0.010f, kColorInkDark);
        if (pane.incomingDivider) {
            pane.incomingDivider->zOffset() = 2.0f;
            if (RglMesh* mTop = CreateSolidRectMesh(divW, 0.0011f, kColorIncomingDivDark)) {
                TranslateAndUpdateMesh(mTop, 0.0f, 0.0011f, 0.0f);
                pane.incomingDivider->setMesh(0, mTop);
                pane.incomingDivider->meshesInUse()[0] = true;
            }
            if (RglMesh* mBot = CreateSolidRectMesh(divW, 0.0011f, kColorIncomingDivGold)) {
                pane.incomingDivider->setMesh(1, mBot);
                pane.incomingDivider->meshesInUse()[1] = true;
            }
            pane.incomingDivider->hide();
        }
    }

    // 5. O(1) 8-Row Viewport Pool
    const float tierBorderH = kRarityBorderH;
    const float tierBorderW = tierBorderH * aspect;

    for (int i = 0; i < kViewportRows; ++i) {
        RowWidgetSlot& s = pane.rows[i];
        s.x      = g.contentX;
        s.y      = kListTopY - static_cast<float>(i + 1) * kRowStep + 0.001f;
        s.w      = g.contentW;
        s.h      = kRowH;
        s.thumbW = g.thumbW;
        s.thumbH = g.thumbH;
        s.nameW  = g.nameW;

        const uint32_t idleFill = (i % 2 == 0) ? kColorRowEvenGlaze : kColorRowOddGlaze;
        s.hitBtn = CreateFlatButton(root, "", s.x, s.y, s.w, s.h, 0.014f,
                                    0x00000000U, 0x00000000U, 0x00000000U, 0x00000000U);
        if (s.hitBtn) {
            SetRowHitBtnMesh(s.hitBtn, 4, g.glazeOffX, g.glazeW, s.h, idleFill);
            SetRowHitBtnMesh(s.hitBtn, 5, g.glazeOffX, g.glazeW, s.h, kColorRowHover);
            SetRowHitBtnMesh(s.hitBtn, 3, g.glazeOffX, g.glazeW, s.h, kColorRowSelected);
        }

        s.dividerLine = CreateSolidBarWidget(root, s.x + 0.002f, s.y - 0.001f, s.w - 0.004f, 0.0011f, 0.0f, kColorRowDivider);
        s.incomingBar = CreateSolidBarWidget(root, s.x, s.y, 0.0028f * aspect, s.h, 1.0f, kColorIncomingAccentBar);
        if (s.incomingBar) s.incomingBar->hide();

        const float thumbY = s.y + (s.h - g.thumbH) * 0.5f;
        s.thumbBg = CreateCleanText(root, "", g.thumbX, thumbY, g.thumbW, g.thumbH, 0.012f, kColorInkDark);
        if (s.thumbBg) {
            if (RglMesh* well = CreateSkinSlotWellQuadMesh(tierBorderW, tierBorderH,
                                                           g.thumbW - 2.0f * tierBorderW,
                                                           g.thumbH - 2.0f * tierBorderH,
                                                           0xFFFFFFFFU)) {
                s.thumbBg->setMesh(0, well);
                s.thumbBg->meshesInUse()[0] = true;
            }
            if (RglMesh* brd = CreateBorderFrameMesh(0.0f, 0.0f, g.thumbW, g.thumbH, tierBorderW, tierBorderH, kColorTierPlain)) {
                s.thumbBg->setMesh(1, brd);
                s.thumbBg->meshesInUse()[1] = true;
            }
        }

        s.thumbIcon = CreateCleanText(root, "", g.thumbX, thumbY, g.thumbW, g.thumbH, 0.012f, kColorInkDark);
        if (s.thumbIcon) {
            s.thumbIcon->zOffset() = kZThumbIcon;
        }

        s.nameText   = CreateCleanText(root, "", g.nameX, s.y, g.nameW, s.h, 0.0148f, kColorInkDark,
                                       kTextFlagLeftAlign | kTextFlagMultiline);
        s.qtyText    = CreateCleanText(root, "", g.colQtyX, s.y, g.colQtyW, s.h, 0.0145f, kColorInkDark,
                                       kTextFlagCenterAlign | kTextFlagSingleLine);
        s.priceText  = CreateCleanText(root, "", g.colPriceX, s.y, g.colPriceW, s.h, 0.0148f, kColorInkDark,
                                       kTextFlagCenterAlign | kTextFlagSingleLine);
        s.weightText = CreateCleanText(root, "", g.colWeightX, s.y, g.colWeightW, s.h, 0.0145f, kColorInkSubtle,
                                       kTextFlagCenterAlign | kTextFlagSingleLine);

        s.arrowW = g.arrowW;
        s.arrowH = kRowH - 0.0160f;
        const auto arrowIcon = pane.isRightPane ? wse2_inv::assets::UiIcon::ArrowLeft
                                                : wse2_inv::assets::UiIcon::ArrowRight;
        s.arrowBtn = CreateInlineRowArrowButton(root, g.arrowX, s.y + (s.h - s.arrowH) * 0.5f,
                                                s.arrowW, s.arrowH, arrowIcon, 0.0245f,
                                                kColorRowArrowIdle, kColorRowArrowHover, kColorRowArrowDown);
        if (s.arrowBtn) {
            s.arrowBtn->zOffset() = kZLockBadge;
            s.arrowBtn->hide();
        }

        if (pane.isRightPane) {
            s.lockW = g.lockW;
            s.lockH = g.lockH;
            s.lockBtn = CreateFlatButton(root, "", g.lockX,
                                         s.y + g.lockYOffset, s.lockW, s.lockH, 0.010f,
                                         0x00000000U, 0x00000000U, 0x00000000U, 0x00000000U);
            if (s.lockBtn) {
                s.lockBtn->zOffset() = kZLockBadge;
                s.lockBtn->hide();
            }
        }
    }

    // Outer-wood-frame embedded bucket-14 vertical scrollbar (auto-hides when <= 1 page)
    pane.vScrollbar = CreateSlimScrollbar(root, pane.sbX, kListBotY, pane.sbW, kListH, kZEdgeScrollbar,
                                          kColorScrollTrack, kColorScrollThumb,
                                          sbHitX, sbHitW,
                                          /*useOverlayBucket=*/true);

    pane.emptyText = CreateCleanText(root, "", ix + 0.016f, 0.340f, iw - 0.032f, 0.032f, 0.017f,
                                     kColorInkMuted, kTextFlagCenterAlign | kTextFlagSingleLine);
    if (pane.emptyText) pane.emptyText->hide();

    // 6. Inline Below-Row Dark Walnut Batch Drawer (- | slider | + | numeric box | confirm)
    const float dx       = ix + 0.002f;
    const float dy       = kListBotY;
    const float dw       = iw - 0.004f;
    const float dh       = kDrawerH;
    const float confirmW = ComputeDrawerConfirmW(dw);
    pane.drawer.bgPanel = CreateDarkWoodPanel(root, dx, dy, dw, dh, kZDrawerBg);

    pane.drawer.minusBtn = CreateBeveledButton(root, "-", dx, dy, kDrawerStepBtnW, kDrawerStepBtnH, 0.0165f,
                                               kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (pane.drawer.minusBtn) {
        CenterWidgetTextInk(pane.drawer.minusBtn, true, true);
    }
    // Native slider_hor track has base width 0.25f (0x33c20c); scale to exact kDrawerSliderW
    // and vertically center track + knob meshes inside kDrawerSliderH for hitbox/visual parity.
    pane.drawer.slider = CreateNativeSlider(root, dx, dy, kDrawerSliderW / 0.25f);
    if (pane.drawer.slider) {
        if (RglMesh* trackMesh = pane.drawer.slider->meshes()[0]) {
            RglVector4 sMin{}, sMax{};
            using StoreBoundsFn = void(*)(RglMesh*, RglVector4*, RglVector4*);
            GamePtr<StoreBoundsFn>(rva::rglMesh_storeBounds)(trackMesh, &sMin, &sMax);
            if (sMin.y <= sMax.y) {
                const float dyCenter = kDrawerSliderH * 0.5f - 0.5f * (sMin.y + sMax.y);
                TranslateAndUpdateMesh(trackMesh, 0.0f, dyCenter, 0.0f);
                TranslateAndUpdateMesh(pane.drawer.slider->meshes()[4], 0.0f, dyCenter, 0.0f);
            }
        }
        pane.drawer.slider->setUpperRight(RglVector2{kDrawerSliderW, kDrawerSliderH});
        pane.drawer.slider->zOffset() = kZDrawerChild;
    }
    pane.drawer.plusBtn = CreateBeveledButton(root, "+", dx, dy, kDrawerStepBtnW, kDrawerStepBtnH, 0.0165f,
                                              kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (pane.drawer.plusBtn) {
        CenterWidgetTextInk(pane.drawer.plusBtn, true, true);
    }
    pane.drawer.numBox = CreateCleanTextBox(root, "1", dx, dy, kDrawerNumW, kDrawerCtrlH,
                                            0.0155f, 0.004f, true);
    if (pane.drawer.numBox) {
        if (RglMesh* bg = CreateSolidRectMesh(kDrawerNumW, kDrawerCtrlH, kColorDrawerNumBg)) {
            pane.drawer.numBox->setMesh(0, bg);
            pane.drawer.numBox->meshesInUse()[0] = true;
        }
        const float bH = 0.0018f;
        if (RglMesh* brd = CreateBorderFrameMesh(0.0f, 0.0f, kDrawerNumW, kDrawerCtrlH, bH * aspect, bH, kColorDrawerNumBorder)) {
            pane.drawer.numBox->setMesh(1, brd);
            pane.drawer.numBox->meshesInUse()[1] = true;
        }
        pane.drawer.numBox->setTextFlags(kTextFlagCenterAlign | kTextFlagSingleLine);
        pane.drawer.numBox->setTextColor(kColorDrawerNumText);
        pane.drawer.numBox->setTextHighlightColor(kColorDrawerNumText);
        pane.drawer.numBox->setTextPosition(RglVector2{0.0f, CalcSingleLineTextY(kDrawerCtrlH, 0.0155f)});
        pane.drawer.numBox->maxLength() = 6;
        pane.drawer.numBox->zOffset()   = kZDrawerChild;
    }
    pane.drawer.confirmBtn = CreateBeveledButton(root, "",
                                                 dx, dy, confirmW, kDrawerCtrlH, 0.0145f,
                                                 kTintDoneGold, kTintDoneHover, kTintDoneDown, kColorDoneInk);
    if (pane.drawer.minusBtn)   pane.drawer.minusBtn->zOffset()   = kZDrawerChild;
    if (pane.drawer.plusBtn)    pane.drawer.plusBtn->zOffset()    = kZDrawerChild;
    if (pane.drawer.confirmBtn) pane.drawer.confirmBtn->zOffset() = kZDrawerChild;
    PositionInlineBatchDrawer(pane, dx, dy, dw);
    pane.drawer.visible = false;

    // 7. Embedded Footer Bar
    constexpr float kFooterPadX = 0.011f;
    pane.footerCapW    = iw * 0.56f - kFooterPadX;
    pane.footerWtW     = iw * 0.50f - kFooterPadX;
    pane.footerBg      = CreateSolidFramedBox(root, ix, kFooterY, iw, kFooterH, 0.0f,
                                              kColorFooterBg, kColorFooterBorder, 0.0016f);
    pane.footerCapText = CreateCleanText(root, "", ix + kFooterPadX, kFooterY, pane.footerCapW, kFooterH, 0.0160f,
                                         kColorFooterInk, kTextFlagLeftAlign | kTextFlagSingleLine);
    pane.footerMidText = CreateCleanText(root, "", ix + kFooterPadX, kFooterY, iw - 2.0f * kFooterPadX, kFooterH, 0.0160f,
                                         kColorFooterInk, kTextFlagCenterAlign | kTextFlagSingleLine);
    if (pane.footerMidText) pane.footerMidText->hide();
    pane.footerWtText  = CreateCleanText(root, "", ix + iw * 0.50f, kFooterY, pane.footerWtW, kFooterH, 0.0160f,
                                         kColorFooterInk, kTextFlagRightAlign | kTextFlagSingleLine);
}

} // namespace

void PositionInlineBatchDrawer(PaneState& pane, float dx, float dy, float dw) {
    auto& d = pane.drawer;
    d.x = dx;
    d.y = dy;
    d.w = dw;
    d.h = kDrawerH;

    const float stepY   = dy + (kDrawerH - kDrawerStepBtnH) * 0.5f;
    const float sliderY = dy + (kDrawerH - kDrawerSliderH) * 0.5f;
    const float ctrlY   = dy + (kDrawerH - kDrawerCtrlH) * 0.5f;

    const float minusX   = dx + kDrawerPadX;
    const float sliderX  = minusX + kDrawerStepBtnW + kDrawerGap;
    const float plusX    = sliderX + kDrawerSliderW + kDrawerGap;
    const float numX     = plusX + kDrawerStepBtnW + kDrawerGap + 0.002f;
    const float confirmX = numX + kDrawerNumW + kDrawerGap + 0.002f;
    const float confirmW = ComputeDrawerConfirmW(dw);

    if (d.bgPanel) {
        d.bgPanel->setPosition(RglVector2{dx, dy});
        d.bgPanel->setUpperRight(RglVector2{dw, kDrawerH});
    }
    if (d.minusBtn) {
        d.minusBtn->setPosition(RglVector2{minusX, stepY});
        d.minusBtn->setUpperRight(RglVector2{kDrawerStepBtnW, kDrawerStepBtnH});
    }
    if (d.slider) {
        d.slider->setPosition(RglVector2{sliderX, sliderY});
        d.slider->setUpperRight(RglVector2{kDrawerSliderW, kDrawerSliderH});
    }
    if (d.plusBtn) {
        d.plusBtn->setPosition(RglVector2{plusX, stepY});
        d.plusBtn->setUpperRight(RglVector2{kDrawerStepBtnW, kDrawerStepBtnH});
    }
    if (d.numBox) {
        d.numBox->setPosition(RglVector2{numX, ctrlY});
        d.numBox->setUpperRight(RglVector2{kDrawerNumW, kDrawerCtrlH});
    }
    if (d.confirmBtn) {
        d.confirmBtn->setPosition(RglVector2{confirmX, ctrlY});
        d.confirmBtn->setUpperRight(RglVector2{confirmW, kDrawerCtrlH});
    }
}

void SyncDrawerSlider(BatchDrawerWidgets& d) {
    if (!d.slider) return;
    const int32_t safeMax = std::max(1, d.maxQty);
    const int32_t safeCur = ClampDrawerQuantity(d.curQty, safeMax);
    d.slider->intValueMin()   = 1;
    d.slider->intValueMax()   = safeMax;
    d.slider->setIntValue(safeCur);
    d.slider->floatValueMin() = 1.0f;
    d.slider->floatValueMax() = (safeMax > 1) ? static_cast<float>(safeMax) : 2.0f;
    d.slider->setFloatValue(static_cast<float>(safeCur));
}

void SyncDrawerNumBoxText(BatchDrawerWidgets& d) {
    if (!d.numBox) return;
    char b[32]{};
    std::snprintf(b, sizeof(b), "%d", d.curQty);
    SetWidgetTextSafe(d.numBox, b);
}

void SyncDrawerNumBoxAndSlider(BatchDrawerWidgets& d) {
    SyncDrawerNumBoxText(d);
    SyncDrawerSlider(d);
}

void HideVanillaChromeAndLabels(MbInventoryWindow* win) {
    if (!win) return;

    if (RglWidget* epBg = win->equipPanelBgWidget()) epBg->hide();
    for (int h = 0; h < 4; ++h) {
        if (RglWidget* hw = win->hingeWidget(h)) hw->hide();
    }
    for (int g = 0; g < 2; ++g) {
        if (RglWidget* nw = win->nameWidget(g)) nw->hide();
        if (RglWidget* gw = win->goldWidget(g)) gw->hide();
        for (int k = 0; k < 4; ++k) {
            if (RglWidget* aw = win->armorRatingWidget(g, k)) aw->hide();
        }
    }
    if (RglWidget* lb = win->leaveButton())     lb->hide();
    if (RglWidget* tc = win->totalCostWidget()) tc->hide();

    // Hide the 3 anonymous vanilla labels (ui_outfit, ui_arms, ui_horse) inside equipGridWidget(0).
    if (RglContainerWidget* eq = win->equipGridWidget(0)) {
        RglWidget** begin = eq->childrenBegin();
        RglWidget** end   = eq->childrenEnd();
        if (begin && end > begin) {
            for (RglWidget** it = begin; it < end; ++it) {
                RglWidget* child = *it;
                if (!child) continue;
                bool isSlot = false;
                for (int s = 0; s < kNumEquipSlots; ++s) {
                    if (child == win->equipSlotWidget(0, s)) {
                        isSlot = true;
                        break;
                    }
                }
                if (!isSlot) child->hide();
            }
        }
    }
}

void HideVanillaInventoryGrids(MbInventoryWindow* win) {
    if (!win) return;
    const RglVector2 offscreen{-2.0f, -2.0f};
    const RglVector2 tiny{0.001f, 0.001f};
    for (int g = 0; g < 2; ++g) {
        if (RglScrollableWidget* sw = win->scrollableWidget(g)) {
            sw->hide();
            sw->disable();
            sw->setPosition(offscreen);
            sw->setUpperRight(tiny);
            if (RglScrollbarWidget* sb = sw->vScrollbar()) {
                sb->hide();
                sb->disable();
                sb->setPosition(offscreen);
            }
        }
        if (RglContainerWidget* ig = win->invGridWidget(g)) {
            ig->hide();
            ig->disable();
            ig->setPosition(offscreen);
            ig->setUpperRight(tiny);
        }
    }
}

void BlurAllCustomTextBoxes(ListWindowState& st) {
    // Explicitly blur any focused custom textbox first so loseFocus() clears the global focused textbox pointer (0x140661648).
    auto blurIfFocused = [](RglTextBoxWidget* box) {
        if (box && box->focused()) {
            box->loseFocus();
        }
    };
    blurIfFocused(st.leftPane.searchBox);
    blurIfFocused(st.rightPane.searchBox);
    blurIfFocused(st.leftPane.drawer.numBox);
    blurIfFocused(st.rightPane.drawer.numBox);

    // Clear g_windowManager.m_focusedWidget (+0x18) if any other custom widget still holds focus.
    if (auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager)) {
        RglWidget*& focused = wm->field<RglWidget*>(0x18);
        if (focused) {
            for (RglWidget* child : st.customRootChildren) {
                if (child == focused) {
                    focused->loseFocus();
                    focused = nullptr;
                    break;
                }
            }
        }
    }
}

void DestroyCustomListUiWidgets(ListWindowState& st, MbInventoryWindow* win) {
    BlurAllCustomTextBoxes(st);
    CancelCustomDrag(st);
    ClearNativeTooltip();
    ClearHoverTooltipContext();

    if (win) {
        if (RglContainerWidget* root = win->popupWidget()) {
            for (auto it = st.customRootChildren.rbegin(); it != st.customRootChildren.rend(); ++it) {
                if (*it) {
                    root->removeChild(*it, true);
                }
            }
        }
    }
    st.clearWidgetsOnly();
}

void EnsureListUiConstructed(ListWindowState& st, MbInventoryWindow* win) {
    if (st.uiBuilt || !win || !win->popupWidget()) return;
    RglContainerWidget* root = win->popupWidget();

    RglWidget** beginBefore = root->childrenBegin();
    RglWidget** endBefore   = root->childrenEnd();
    const size_t beforeCount = (beginBefore && endBefore > beginBefore)
        ? static_cast<size_t>(endBefore - beginBefore)
        : 0U;

    EnsureIconAtlasReady();
    EnsureSkinAtlasReady();

    HideVanillaInventoryGrids(win);
    HideVanillaChromeAndLabels(win);

    // Replace vanilla inventory_window_b backdrop on m_popupWidget slot 0 with fullscreen dark walnut wood (ro=12).
    const float aspect = GetAspectComp();
    root->setMesh(0, nullptr);
    root->meshesInUse()[0] = false;
    if (RglMesh* fullWood = CreateSkinTiledMesh(wse2_inv::assets::kSkinDarkWoodTile,
                                                0.0f, 0.0f, 1.00002f, 0.75002f,
                                                0.16f * aspect, 0.16f, 0xFFFFFFFFU, /*isBackdrop=*/true)) {
        root->setMesh(0, fullWood);
        root->meshesInUse()[0] = true;
    }

    ArrangePaperdollEquipmentSlots(st, win);

    // Build all 3 backdrop parchment frames + center charAlcove FIRST (ro=12, lowest curZ)
    // so foreground widgets, 3D thumbnails, 3D equipment slots (+45 Z), and 3D character (+50 Z) sit cleanly in front.
    st.leftPane.isRightPane  = false;
    st.leftPane.paneX        = kLeftPaneX;
    st.leftPane.paneW        = kSidePaneW;

    st.rightPane.isRightPane = true;
    st.rightPane.paneX       = kRightPaneX;
    st.rightPane.paneW       = kSidePaneW;

    (void)CreateParchmentFramedPanel(root, kLeftPaneX,  kWinBotY, kSidePaneW, kWinH, 0.0f, /*isBackdrop=*/true, 0.011f);
    (void)CreateParchmentFramedPanel(root, kRightPaneX, kWinBotY, kSidePaneW, kWinH, 0.0f, /*isBackdrop=*/true, 0.011f);
    (void)CreateParchmentFramedPanel(root, kCenterX,    kWinBotY, kCenterW,   kWinH, 0.0f, /*isBackdrop=*/true, 0.011f);

    st.charAlcove = CreateCleanText(root, "", st.alcoveX, st.alcoveY, st.alcoveW, st.alcoveH, 0.012f, kColorInkLight);
    if (st.charAlcove) {
        if (RglMesh* alc = CreateSkinQuadMesh(wse2_inv::assets::kSkinCharAlcove,
                                              0.0f, 0.0f, st.alcoveW, st.alcoveH, 0xFFFFFFFFU, /*isBackdrop=*/true)) {
            st.charAlcove->setMesh(0, alc);
            st.charAlcove->meshesInUse()[0] = true;
        }
        const float bH = 0.0020f;
        if (RglMesh* brd = CreateBorderFrameMesh(0.0f, 0.0f, st.alcoveW, st.alcoveH, bH * aspect, bH, kColorPaneBorder)) {
            st.charAlcove->setMesh(1, brd);
            st.charAlcove->meshesInUse()[1] = true;
        }
        st.charAlcove->zOffset() = 2.0f;
    }

    BuildPaneUi(st, st.leftPane, root);
    BuildPaneUi(st, st.rightPane, root);
    BuildCenterAndChromeUi(st, root, win);

    st.customRootChildren.clear();
    RglWidget** beginAfter = root->childrenBegin();
    RglWidget** endAfter   = root->childrenEnd();
    const size_t afterCount = (beginAfter && endAfter > beginAfter)
        ? static_cast<size_t>(endAfter - beginAfter)
        : 0U;
    if (afterCount > beforeCount) {
        st.customRootChildren.reserve(afterCount - beforeCount);
        for (size_t i = beforeCount; i < afterCount; ++i) {
            if (beginAfter[i]) {
                st.customRootChildren.push_back(beginAfter[i]);
            }
        }
    }

    st.prevScreenW    = *GamePtr<const int32_t*>(rva::g_screenWidth);
    st.prevScreenH    = *GamePtr<const int32_t*>(rva::g_screenHeight);
    st.prevAspectComp = aspect;

    PositionCenterCharacterPreview(st, win);

    st.uiBuilt = true;
    RefreshAllListUi(st, win);
}

} // namespace wse2inv::list_ui
