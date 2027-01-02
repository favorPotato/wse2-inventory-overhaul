#include "ui/list_internal.hpp"
#include "core/config.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace wse2inv::list_ui {

namespace {

// Solid Dark-Walnut Depth-Writing Help Popover Overlay (bucket 9, zOffset +28/+30).
// Built without large stack arrays to preserve 0 __chkstk across all DLL TUs.
void BuildHelpPopoverUi(ListWindowState& st, RglContainerWidget* root, float aspect) {
    static constexpr HelpEntryDef kBaseHelpEntries[] = {
        {"ui_inv_help_shortcuts",    "Shortcuts",                                      true},
        {"ui_inv_help_click_stack",  "Click stacked item - Adjust transfer amount",    false},
        {"ui_inv_help_alt_click",    "Alt + Click - Transfer 1",                       false},
        {"ui_inv_help_shift_click",  "Shift + Click - Transfer 10",                    false},
        {"ui_inv_help_ctrl_click",   "Ctrl + Click - Transfer stack",                  false},
        {"ui_inv_help_equip",        "Right-click / Drag gear - Equip or unequip",     false},
        {"ui_inv_help_click_weapon", "Click equipped weapon - Switch comparison target", false},
        {"ui_inv_help_switch_comp",  "Q / E - Switch companion",                       false},
    };

    struct PreparedHelpLine {
        std::string text;
        bool        isHeader  = false;
        bool        isTwoLine = false;
        float       height    = 0.0f;
    };

    constexpr float helpPadX    = 0.014f;
    constexpr float helpPadY    = 0.013f;
    constexpr float kHelpIndent = 0.0065f;
    constexpr float kHdrFontH   = 0.0155f;
    constexpr float kBodyFontH  = 0.0142f;
    constexpr float kHdrH       = 0.0210f;
    constexpr float kDivGap     = 0.0075f;
    constexpr float kLineH1     = 0.0205f;
    constexpr float kLineH2     = 0.0345f;
    constexpr float kSecGap     = 0.0130f;
    const RglVector2 hdrSize{kHdrFontH * aspect, kHdrFontH};
    const RglVector2 bodySize{kBodyFontH * aspect, kBodyFontH};

    std::vector<PreparedHelpLine> lines;
    lines.reserve(kMaxHelpLines);
    float maxMeasuredW = 0.0f;

    auto appendEntries = [&](const HelpEntryDef* defs, size_t count) {
        for (size_t i = 0; i < count; ++i) {
            if (lines.size() >= static_cast<size_t>(kMaxHelpLines)) break;
            const bool isHdr = defs[i].isHeader;
            const std::string raw = TrimTrailingSpaces(LocText(defs[i].key, defs[i].fallback));
            const char* bullet = ContainsCjkIdeograph(raw) ? "\xC2\xB7   " : "\xC2\xB7  ";
            std::string lineText = isHdr ? raw : (std::string(bullet) + raw);
            const float w = MeasureTextWidth(lineText, isHdr ? hdrSize : bodySize) + (isHdr ? 0.0f : kHelpIndent);
            if (w > maxMeasuredW) maxMeasuredW = w;
            lines.push_back(PreparedHelpLine{std::move(lineText), isHdr, false, 0.0f});
        }
    };

    appendEntries(kBaseHelpEntries, sizeof(kBaseHelpEntries) / sizeof(kBaseHelpEntries[0]));
    if (st.leftOrderedSlots) {
        appendEntries(kQueueHelpEntries, sizeof(kQueueHelpEntries) / sizeof(kQueueHelpEntries[0]));
    }
    if (st.isBattleMode) {
        appendEntries(kBattleHelpEntries, sizeof(kBattleHelpEntries) / sizeof(kBattleHelpEntries[0]));
    }

    const float maxAllowedHelpW = kSidePaneW - 0.016f;
    const float helpW     = std::clamp(maxMeasuredW + 2.0f * helpPadX + 0.008f, 0.185f, maxAllowedHelpW);
    const float helpTextW = helpW - 2.0f * helpPadX;

    float totalContentH = helpPadY;
    for (size_t i = 0; i < lines.size(); ++i) {
        auto& l = lines[i];
        if (l.isHeader && i > 0U) totalContentH += kSecGap;
        if (l.isHeader) {
            l.height = kHdrH;
            totalContentH += kHdrH + 0.0014f + kDivGap;
        } else {
            l.text = WrapTextTwoLinesWithEllipsis(l.text, helpTextW - kHelpIndent - 0.002f, bodySize, l.isTwoLine);
            l.height = l.isTwoLine ? kLineH2 : kLineH1;
            totalContentH += l.height;
        }
    }
    totalContentH += helpPadY;

    const float helpTopY      = kHeaderY - 0.004f;
    const float helpRightEdge = kRightPaneX + kSidePaneW - 0.008f - 0.001f;
    st.builtHelpOrderedSlots = st.leftOrderedSlots;
    st.helpW = helpW;
    st.helpH = totalContentH;
    st.helpX = helpRightEdge - st.helpW;
    st.helpY = helpTopY - st.helpH;

    st.helpBg = CreateSolidFramedBox(root, st.helpX, st.helpY, st.helpW, st.helpH, kZHelpBg,
                                     kColorPopupBg, kColorPopupBorder, 0.0022f, kColorPopupOutline,
                                     /*opaqueDepthWrite=*/true);
    if (st.helpBg) st.helpBg->hide();

    float curTop = helpTopY - helpPadY;
    int divIdx = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto& l = lines[i];
        if (l.isHeader && i > 0U) curTop -= kSecGap;
        const float h = l.height;
        const float y = curTop - h;
        const float indent = l.isHeader ? 0.0f : kHelpIndent;
        const uint32_t flags = l.isTwoLine
            ? (kTextFlagLeftAlign | kTextFlagMultiline)
            : (kTextFlagLeftAlign | kTextFlagSingleLine);
        st.helpLines[i] = CreateCleanText(
            root, l.text.c_str(),
            st.helpX + helpPadX + indent, y, helpTextW - indent, h,
            l.isHeader ? kHdrFontH : kBodyFontH,
            l.isHeader ? kColorHelpTitle : kColorHelpBody,
            flags);
        if (st.helpLines[i]) {
            if (l.isTwoLine) {
                st.helpLines[i]->setTextPosition(RglVector2{0.0f, CalcTwoLineTextY(h, kBodyFontH)});
                SetWidgetTextSafe(st.helpLines[i], l.text);
            } else {
                CenterWidgetTextInk(st.helpLines[i], false, true);
            }
            st.helpLines[i]->zOffset() = kZHelpChild;
            st.helpLines[i]->hide();
        }
        curTop = y;
        if (l.isHeader && divIdx < kMaxHelpDividers) {
            curTop -= 0.0014f;
            st.helpDividers[divIdx] = CreateSolidBarWidget(
                root, st.helpX + helpPadX, curTop, helpTextW, 0.0014f, kZHelpChild, kColorHelpDivider);
            if (st.helpDividers[divIdx]) st.helpDividers[divIdx]->hide();
            ++divIdx;
            curTop -= kDivGap;
        }
    }
}

} // namespace

void ArrangePaperdollEquipmentSlots(ListWindowState& st, MbInventoryWindow* win) {
    if (!win) return;
    RglContainerWidget* eq = win->equipGridWidget(0);
    if (!eq) return;

    const float aspect      = GetAspectComp();
    const bool  isTradeMode = (st.originalMode == kInvModeTrade);

    st.equipSlotH         = isTradeMode ? kEquipSlotHTrade : kEquipSlotHNormal;
    st.statBandY          = isTradeMode ? kStatBandYTrade  : kStatBandYNormal;
    st.statBandH          = st.equipSlotH;
    const float paperBotY = isTradeMode ? kPaperBotYTrade  : kPaperBotYNormal;
    const float paperH    = kPaperTopY - paperBotY;
    st.equipSlotW         = std::min(st.equipSlotH * aspect, isTradeMode ? 0.072f : 0.074f);

    const float leftColX  = kCenterX + kCenterInnerPad;
    const float rightColX = kCenterX + kCenterW - kCenterInnerPad - st.equipSlotW;
    const float gapY      = (paperH - 4.0f * st.equipSlotH) / 3.0f;
    const float stepY     = st.equipSlotH + gapY;

    st.alcoveX = leftColX + st.equipSlotW + 0.006f;
    st.alcoveW = std::max(0.090f, rightColX - 0.006f - st.alcoveX);
    st.alcoveY = paperBotY;
    st.alcoveH = paperH;

    // Expand equipGridWidget(0) to span the entire center column so rglContainerWidget::vfunc_070 never clips slots.
    eq->setPosition(RglVector2{kCenterX, kWinBotY});
    eq->setUpperRight(RglVector2{kCenterW, kWinH});
    eq->zOffset() = 0.0f;

    auto placeSlot = [&](int32_t slotIdx, float absX, float absY) {
        RglWidget* ew = win->equipSlotWidget(0, slotIdx);
        if (!ew) return;
        ew->setPosition(RglVector2{absX - kCenterX, absY - kWinBotY});
        ew->setUpperRight(RglVector2{st.equipSlotW, st.equipSlotH});
        ew->zOffset() = kZEquipSlot;
        ew->setMesh(0, nullptr);
        ew->meshesInUse()[0] = false;
        ew->show();
    };

    // Left column: Head (4), Body (5), Foot (6), Hand (7) from top to bottom
    for (int i = 0; i < 4; ++i) {
        const float y = kPaperTopY - st.equipSlotH - static_cast<float>(i) * stepY;
        placeSlot(4 + i, leftColX, y);
    }
    // Right column: Weapons 0..3 from top to bottom
    for (int i = 0; i < 4; ++i) {
        const float y = kPaperTopY - st.equipSlotH - static_cast<float>(i) * stepY;
        placeSlot(i, rightColX, y);
    }
    // Bottom-left: Horse slot 8 aligned with stat panel height & bottom edge
    placeSlot(8, leftColX, st.statBandY);

    if (RglWidget* s9 = win->equipSlotWidget(0, 9)) {
        s9->hide();
        s9->disable();
    }
}

void BuildCenterAndChromeUi(ListWindowState& st, RglContainerWidget* root, MbInventoryWindow* win) {
    const float aspect      = GetAspectComp();
    const bool  isTradeMode = (st.originalMode == kInvModeTrade);
    const float cx          = kCenterX + kCenterInnerPad;
    const float cw          = kCenterW - 2.0f * kCenterInnerPad;

    // 1. Companion Switcher Header
    (void)CreateSolidBarWidget(root, cx, kHeaderY - 0.0014f, cw, 0.0014f, 0.0f, kColorHeaderDivider);

    constexpr float kNavBtnW = 0.028f;
    constexpr float kNavBtnH = 0.026f;
    const float navBtnY  = kHeaderY + (kHeaderH - kNavBtnH) * 0.5f;
    const float dropBtnW = cw - 2.0f * kNavBtnW - 0.010f;

    st.prevCharBtn = CreateBeveledButton(root, "", cx, navBtnY, kNavBtnW, kNavBtnH, 0.015f,
                                         kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (st.prevCharBtn) {
        SetButtonIconOverlay(st.prevCharBtn, wse2_inv::assets::UiIcon::NavPrev, kNavBtnW, kNavBtnH, 0.015f, kColorBtnInk);
    }

    st.charDropBtn = CreateBeveledButton(root, "", cx + kNavBtnW + 0.005f, navBtnY, dropBtnW, kNavBtnH, 0.0168f,
                                         kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (st.charDropBtn) {
        const float triH = 0.0120f;
        const float triW = triH * aspect;
        SetButtonIconOverlay(st.charDropBtn, wse2_inv::assets::UiIcon::DropdownTriangle,
                             dropBtnW, kNavBtnH, triH, kColorBtnInk, dropBtnW - triW - 0.008f);
    }

    st.nextCharBtn = CreateBeveledButton(root, "", cx + cw - kNavBtnW, navBtnY, kNavBtnW, kNavBtnH, 0.015f,
                                         kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (st.nextCharBtn) {
        SetButtonIconOverlay(st.nextCharBtn, wse2_inv::assets::UiIcon::NavNext, kNavBtnW, kNavBtnH, 0.015f, kColorBtnInk);
    }

    // Dedicated crisp 7-tier modifier border frames for equipment slots 0..8
    for (int s = 0; s < 9; ++s) {
        RglWidget* ew = win ? win->equipSlotWidget(0, s) : nullptr;
        const RglVector2 pos = ew ? ew->absPos() : RglVector2{0.0f, 0.0f};
        RglWidget* bf = CreateCleanText(root, "", pos.x, pos.y, st.equipSlotW, st.equipSlotH, 0.012f, kColorEquipEmptyBrd);
        if (bf) {
            const float bH = kRarityBorderH;
            if (RglMesh* bm = CreateBorderFrameMesh(0.0f, 0.0f, st.equipSlotW, st.equipSlotH,
                                                    bH * aspect, bH, kColorEquipEmptyBrd)) {
                bf->setMesh(0, bm);
                bf->meshesInUse()[0] = true;
            }
            bf->zOffset() = kZEquipSlot + 2.0f;
        }
        st.equipBorderFrames[s] = bf;
    }

    // Matte gold highlight border around selected weapon comparison anchor slot (0..3)
    st.equipSelectFrame = CreateCleanText(root, "", 0.0f, 0.0f, st.equipSlotW, st.equipSlotH, 0.012f, kColorEquipSelect);
    if (st.equipSelectFrame) {
        const float bH = 0.0036f;
        if (RglMesh* fm = CreateBorderFrameMesh(0.0f, 0.0f, st.equipSlotW, st.equipSlotH,
                                                bH * aspect, bH, kColorEquipSelect)) {
            st.equipSelectFrame->setMesh(0, fm);
            st.equipSelectFrame->meshesInUse()[0] = true;
        }
        st.equipSelectFrame->zOffset() = kZEquipOverlay;
        st.equipSelectFrame->hide();
    }

    // 2. 2-Row 10-Stat/Skill Panel beside Horse Slot 8
    const float statX = cx + st.equipSlotW + 0.007f;
    const float statW = std::max(0.150f, (cx + cw) - statX);
    const float statY = st.statBandY;
    const float statH = st.statBandH;
    (void)CreateSolidFramedBox(root, statX, statY, statW, statH, 0.0f,
                               kColorStatPanelBg, kColorStatPanelBorder, 0.0018f);
    (void)CreateSolidBarWidget(root, statX + 0.006f, statY + statH * 0.50f,
                               statW - 0.012f, 0.0014f, 0.0f, kColorStatDivider);

    static constexpr wse2_inv::assets::UiIcon kStatIcons[kNumStatCells] = {
        wse2_inv::assets::UiIcon::HeadArmor,
        wse2_inv::assets::UiIcon::BodyArmor,
        wse2_inv::assets::UiIcon::LegArmor,
        wse2_inv::assets::UiIcon::Encumbrance,
        wse2_inv::assets::UiIcon::Strength,
        wse2_inv::assets::UiIcon::Agility,
        wse2_inv::assets::UiIcon::Riding,
        wse2_inv::assets::UiIcon::PowerDraw,
        wse2_inv::assets::UiIcon::PowerThrow,
        wse2_inv::assets::UiIcon::Shield,
    };

    const float statInnerX = statX + 0.006f;
    const float statInnerW = statW - 0.012f;
    const float armorRowY  = statY + statH * 0.51f;
    const float armorRowH  = statH * 0.46f;
    const float skillRowY  = statY + statH * 0.03f;
    const float skillRowH  = statH * 0.46f;

    st.statInnerX  = statInnerX;
    st.statInnerW  = statInnerW;
    st.statTopRowY = armorRowY;
    st.statTopRowH = armorRowH;
    st.statBotRowY = skillRowY;
    st.statBotRowH = skillRowH;

    auto buildStatHitRects = [&](int startIdx, int count, const float* fracs, float hitY, float hitH) {
        float innerCursor = statInnerX;
        for (int k = 0; k < count; ++k) {
            const int idx = startIdx + k;
            const float nextInner = innerCursor + statInnerW * fracs[k];
            const float x0 = (k == 0) ? statX : innerCursor;
            const float x1 = (k == count - 1) ? (statX + statW) : nextInner;
            st.statCellX[idx] = x0;
            st.statCellY[idx] = hitY;
            st.statCellW[idx] = x1 - x0;
            st.statCellH[idx] = hitH;
            innerCursor = nextInner;
        }
    };
    buildStatHitRects(0, 4, kStatTopRowFracs, statY + statH * 0.50f, statH * 0.50f);
    buildStatHitRects(4, 6, kStatBotRowFracs, statY,                 statH * 0.50f);

    for (int i = 0; i < 4; ++i) {
        const float ih = GetStatCellIconH(i);
        const float iw = ih * aspect;
        st.statIcons[i] = CreateIconWidget(root, kStatIcons[i],
                                           statInnerX, armorRowY + (armorRowH - ih) * 0.5f,
                                           iw, ih, kColorStatInk);
        // Center-align during mesh build so cursorX >> minClipX (prevents rglFont::addCharQuad left-clipping preshift < padding digits).
        st.statTexts[i] = CreateCleanText(root, "",
                                          statInnerX, armorRowY,
                                          0.064f, armorRowH,
                                          0.0156f, kColorStatInk, kTextFlagCenterAlign);
    }

    for (int i = 4; i < kNumStatCells; ++i) {
        const float ih = GetStatCellIconH(i);
        const float iw = ih * aspect;
        st.statIcons[i] = CreateIconWidget(root, kStatIcons[i],
                                           statInnerX, skillRowY + (skillRowH - ih) * 0.5f,
                                           iw, ih, kColorStatInk);
        st.statTexts[i] = CreateCleanText(root, "",
                                          statInnerX, skillRowY,
                                          0.044f, skillRowH,
                                          0.0148f, kColorStatInk, kTextFlagCenterAlign);
    }

    // 3. Bottom Settlement Trade Bar (Trade mode only) & 3 Action Buttons
    if (isTradeMode) {
        st.paymentBg   = CreateSolidFramedBox(root, cx, kTradeBarY, cw, kTradeBarH, 0.0f,
                                              kColorTradeBarBg, kColorTradeBarBorder, 0.0016f);
        st.paymentText = CreateCleanText(root, "", cx + 0.006f, kTradeBarY, cw - 0.012f, kTradeBarH, 0.0156f,
                                         kColorInkDark, kTextFlagCenterAlign | kTextFlagSingleLine);
    } else {
        st.paymentBg   = nullptr;
        st.paymentText = nullptr;
    }

    const float btnY        = kFooterY;
    const float btnH        = isTradeMode ? kActionBtnHTrade : kActionBtnHNormal;
    constexpr float kResetW = 0.044f;
    constexpr float kBtnGap = 0.007f;
    const float sideBtnW    = (cw - kResetW - 2.0f * kBtnGap) * 0.5f;

    st.cancelBtn = CreateBeveledButton(root, TrimTrailingSpaces(LocText("ui_cancel", "Cancel")).c_str(),
                                       cx, btnY, sideBtnW, btnH, 0.0175f,
                                       kTintCancelRed, kTintCancelHover, kTintCancelDown, kColorCancelInk);
    if (st.cancelBtn) CenterWidgetTextInk(st.cancelBtn, true, true);
    st.resetBtn  = CreateBeveledButton(root, "",
                                       cx + sideBtnW + kBtnGap, btnY, kResetW, btnH, 0.0160f,
                                       kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown, kColorBtnInk);
    if (st.resetBtn) {
        SetButtonIconOverlay(st.resetBtn, wse2_inv::assets::UiIcon::ResetUndo,
                             kResetW, btnH, 0.0190f, kColorBtnInk);
        SetWidgetTooltipSafe(st.resetBtn, LocText("ui_reset_changes", "Reset Changes"));
    }
    st.doneBtn   = CreateBeveledButton(root, TrimTrailingSpaces(LocText("ui_done", "Done")).c_str(),
                                       cx + sideBtnW + kBtnGap + kResetW + kBtnGap, btnY, sideBtnW, btnH, 0.0175f,
                                       kTintDoneGold, kTintDoneHover, kTintDoneDown, kColorDoneInk);
    if (st.doneBtn) CenterWidgetTextInk(st.doneBtn, true, true);

    // 4. Opaque Dark-Walnut Scrollable Companion Dropdown Overlay
    st.dropX   = cx;
    st.dropW   = cw;
    st.dropSbW = 0.0042f;
    const int32_t initDropVis = GetDropdownMaxVisible(st);
    const float   initDropSbH = static_cast<float>(initDropVis) * kDropRowStep;
    const float   initDropH   = kDropTopPad + initDropSbH + kDropBotPad;
    const float   initDropY   = (kHeaderY - 0.004f) - initDropH;
    st.dropBg  = CreateSolidFramedBox(root, st.dropX, initDropY, st.dropW, initDropH, kZDropBg,
                                      kColorPopupBg, kColorPopupBorder, 0.0020f, kColorPopupOutline);
    if (st.dropBg) st.dropBg->hide();

    for (int i = 0; i < kDropdownMaxVisible; ++i) {
        st.dropItems[i] = CreateFlatButton(
            root, "", st.dropX + 0.006f, (kHeaderY - 0.004f) - kDropTopPad - static_cast<float>(i + 1) * kDropRowStep + 0.001f,
            st.dropW - 0.012f, kDropRowH, 0.0155f,
            kColorDropRowIdle, kColorDropRowHover, kColorDropRowActive, 0x00000000U, kColorDropText,
            kTextFlagLeftAlign | kTextFlagSingleLine);
        if (st.dropItems[i]) {
            st.dropItems[i]->setTextPosition(RglVector2{0.006f, CalcSingleLineTextY(kDropRowH, 0.0155f)});
            st.dropItems[i]->zOffset() = kZDropChild;
            st.dropItems[i]->hide();
        }
    }
    st.dropScrollbar = CreateSlimScrollbar(root, st.dropX + st.dropW - st.dropSbW - 0.005f,
                                           (kHeaderY - 0.004f) - kDropTopPad - initDropSbH,
                                           st.dropSbW, initDropSbH, kZDropChild,
                                           kColorDropScrollTrack, kColorDropScrollThumb);

    // 5. Help Popover Overlay
    BuildHelpPopoverUi(st, root, aspect);

    // 6. Top-layer drag ghost & valid drop target warm-gold border highlights
    const float hiBorderH = 0.0036f;
    const float hiBorderW = hiBorderH * aspect;
    auto makeDragHiFrame = [&](float fx, float fy, float fw, float fh) -> RglWidget* {
        RglWidget* wgt = CreateCleanText(root, "", fx, fy, fw, fh, 0.012f, kColorDragTargetIdle);
        if (wgt) {
            if (RglMesh* fm = CreateBorderFrameMesh(0.0f, 0.0f, fw, fh, hiBorderW, hiBorderH, kColorDragTargetIdle)) {
                wgt->setMesh(0, fm);
                wgt->meshesInUse()[0] = true;
            }
            wgt->zOffset() = kZDragHighlight;
            wgt->hide();
        }
        return wgt;
    };

    st.dragPaneHiLeft  = makeDragHiFrame(kLeftPaneX,  kWinBotY, kSidePaneW, kWinH);
    st.dragPaneHiRight = makeDragHiFrame(kRightPaneX, kWinBotY, kSidePaneW, kWinH);
    st.dragInsertBar   = CreateSolidBarWidget(root, st.leftPane.innerX, kListTopY,
                                              st.leftPane.innerW, 0.0036f, kZDragHighlight, kColorDragTargetHot);
    if (st.dragInsertBar) {
        st.dragInsertBar->hide();
    }
    for (int s = 0; s < 9; ++s) {
        RglWidget* ew = win ? win->equipSlotWidget(0, s) : nullptr;
        const RglVector2 pos = ew ? ew->absPos() : RglVector2{0.0f, 0.0f};
        st.dragEquipHiFrames[s] = makeDragHiFrame(pos.x, pos.y, st.equipSlotW, st.equipSlotH);
    }

    const float ghostW = kDragGhostH * aspect;
    st.dragGhostIcon = CreateCleanText(root, "", 0.0f, 0.0f, ghostW, kDragGhostH, 0.012f, kColorInkLight);
    if (st.dragGhostIcon) {
        st.dragGhostIcon->zOffset() = kZDragGhost;
        st.dragGhostIcon->hide();
    }

    // 7. Lightweight non-blocking transient toast (vanilla96 capacity-full hint)
    const float toastX = kCenterX + 0.014f;
    const float toastW = kCenterW - 0.028f;
    const float toastY = kHeaderY - 0.036f;
    const float toastH = 0.028f;
    st.toastBg = CreateSolidFramedBox(root, toastX, toastY, toastW, toastH, kZToastBg,
                                      kColorPopupBg, kColorPopupBorder, 0.0020f, kColorPopupOutline,
                                      /*opaqueDepthWrite=*/false);
    if (st.toastBg) {
        st.toastBg->disable();
        st.toastBg->hide();
    }
    st.toastText = CreateCleanText(root, "", toastX + 0.008f, toastY, toastW - 0.016f, toastH,
                                   0.0148f, kColorHelpTitle, kTextFlagCenterAlign | kTextFlagSingleLine);
    if (st.toastText) {
        st.toastText->zOffset() = kZToastChild;
        st.toastText->disable();
        st.toastText->hide();
    }
}

void RebuildHelpPopoverUi(ListWindowState& st, MbInventoryWindow* win) {
    if (!win || !win->popupWidget()) return;
    RglContainerWidget* root = win->popupWidget();

    auto detachHelpWidget = [&](RglWidget*& w) {
        if (!w) return;
        st.customRootChildren.erase(
            std::remove(st.customRootChildren.begin(), st.customRootChildren.end(), w),
            st.customRootChildren.end());
        root->removeChild(w, true);
        w = nullptr;
    };

    detachHelpWidget(st.helpBg);
    for (int i = 0; i < kMaxHelpDividers; ++i) {
        detachHelpWidget(st.helpDividers[i]);
    }
    for (int i = 0; i < kMaxHelpLines; ++i) {
        detachHelpWidget(st.helpLines[i]);
    }

    BuildHelpPopoverUi(st, root, GetAspectComp());

    if (st.helpBg) st.customRootChildren.push_back(st.helpBg);
    for (int i = 0; i < kMaxHelpDividers; ++i) {
        if (st.helpDividers[i]) st.customRootChildren.push_back(st.helpDividers[i]);
    }
    for (int i = 0; i < kMaxHelpLines; ++i) {
        if (st.helpLines[i]) st.customRootChildren.push_back(st.helpLines[i]);
    }

    SetHelpPopoverVisible(st, st.helpOpen);
}

void HideCapacityFullToast(ListWindowState& st) {
    st.toastTimerSec = 0.0f;
    if (st.toastBg)   st.toastBg->hide();
    if (st.toastText) st.toastText->hide();
}

void ShowCapacityFullToast(ListWindowState& st, MbInventoryWindow* win, CapacityLimitReason reason) {
    if (!st.uiBuilt || !win || g_config.use_dynamic_inventory) return;
    const char* key = CapacityLimitLocKey(reason);
    const char* fb  = CapacityLimitFallback(reason);
    if (!key || key[0] == '\0') return;
    const std::string msg = TrimTrailingSpaces(LocText(key, fb));
    if (msg.empty()) return;

    if (st.toastText) {
        const float maxW = std::max(0.060f, st.toastText->upperRight().x - 0.004f);
        FitSingleLineTextToWidget(st.toastText, msg, maxW, 0.0148f, 0.70f, GetAspectComp());
        CenterWidgetTextInk(st.toastText, true, true);
        st.toastText->show();
    }
    if (st.toastBg) {
        st.toastBg->show();
    }
    st.toastTimerSec = 1.8f;
}

} // namespace wse2inv::list_ui
