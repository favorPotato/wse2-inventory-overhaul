#include "ui/list_internal.hpp"
#include "core/dyn_hooks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wse2inv::list_ui {

// ===========================================================================
// Center Paperdoll, Character Preview, Switcher, Stats & Equipment Visuals
// ===========================================================================

namespace {

void UpdateHelpBtnVisual(ListWindowState& st, bool active) {
    if (!st.helpBtn) return;
    const bool hasExtra = (st.leftOrderedSlots || st.isBattleMode);
    const int32_t stateCode = (active ? 2 : 0) | (hasExtra ? 1 : 0);
    if (st.lastHelpBtnVisual == stateCode) return;
    st.lastHelpBtnVisual = stateCode;
    const RglVector2 ur = st.helpBtn->upperRight();
    if (active) {
        ApplyButtonStateTints(st.helpBtn, kTintHelpActive, kTintHelpActiveHover, kTintHelpActive);
        SetButtonIconOverlay(st.helpBtn, wse2_inv::assets::UiIcon::HelpQuestion,
                             ur.x, ur.y, 0.0155f, kColorInkLight);
    } else if (hasExtra) {
        ApplyButtonStateTints(st.helpBtn, kTintDoneGold, kTintDoneHover, kTintDoneDown);
        SetButtonIconOverlay(st.helpBtn, wse2_inv::assets::UiIcon::HelpQuestion,
                             ur.x, ur.y, 0.0155f, kColorDoneInk);
    } else {
        ApplyButtonStateTints(st.helpBtn, kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown);
        SetButtonIconOverlay(st.helpBtn, wse2_inv::assets::UiIcon::HelpQuestion,
                             ur.x, ur.y, 0.0155f, kColorBtnInk);
    }
    if (st.helpBadge) {
        if (hasExtra && !active) st.helpBadge->show();
        else st.helpBadge->hide();
    }
}

void SyncDropdownPaperdollExclusion(ListWindowState& st, MbInventoryWindow* win) {
    if (!win) return;
    if (st.dropdownOpen) {
        if (st.charAlcove)                            st.charAlcove->hide();
        if (RglWidget* cb = win->charButtonWidget(0)) cb->hide();
        if (RglWidget* sh = win->charShadowWidget(0)) sh->hide();
        for (int s = 0; s < 8; ++s) {
            if (RglWidget* ew = win->equipSlotWidget(0, s)) ew->hide();
            if (st.equipBorderFrames[s]) st.equipBorderFrames[s]->hide();
        }
        if (RglWidget* horse = win->equipSlotWidget(0, 8)) horse->show();
        if (st.equipBorderFrames[8]) st.equipBorderFrames[8]->show();
        if (st.equipSelectFrame)     st.equipSelectFrame->hide();
    } else {
        if (RglContainerWidget* eq = win->equipGridWidget(0)) eq->show();
        if (st.charAlcove)                            st.charAlcove->show();
        if (RglWidget* cb = win->charButtonWidget(0)) cb->show();
        if (RglWidget* sh = win->charShadowWidget(0)) sh->hide();
        for (int s = 0; s < 9; ++s) {
            if (RglWidget* ew = win->equipSlotWidget(0, s)) ew->show();
            if (st.equipBorderFrames[s]) st.equipBorderFrames[s]->show();
        }
        SyncEquipSelectHighlight(st, win);
    }
}

std::string FormatStatTooltipLine(const std::string& rawLabel, int32_t val) {
    const std::string clean = TrimTrailingSpaces(rawLabel);
    const char* sep = (EndsWithCjkIdeograph(clean) || UsesSpaceBeforeColon()) ? " : " : ": ";
    char buf[160]{};
    std::snprintf(buf, sizeof(buf), "%s%s%d", clean.c_str(), sep, val);
    return std::string(buf);
}

float CalcEquippedEncumbrance(const MbTroop* troop) {
    if (!troop) return 0.0f;
    float totalW = 0.0f;
    using GetMaxAmmoFn = int32_t(*)(const MbItem*);
    const auto getMaxAmmo = GamePtr<GetMaxAmmoFn>(rva::mbItem_getMaxAmmo);

    // Match vanilla mbInventoryWindow::updateArmor (0x10f830): slots 0..7 (excludes horse slot 8)
    for (int s = 0; s <= 7; ++s) {
        const MbItem& eq = troop->equipment().m_items[s];
        if (!eq.isValid()) continue;
        const MbItemKind* k = GetItemKindSafe(eq.m_itemKindNo);
        if (!k) continue;
        const uint8_t t = k->itemType();
        const float w = k->weight();
        if (t == kItemTypeArrows || t == kItemTypeBolts || t == kItemTypeThrown || t == kItemTypeBullets) {
            const int32_t maxAmmo = getMaxAmmo(&eq);
            if (maxAmmo > 0) {
                const int32_t rem = std::max(0, maxAmmo - static_cast<int32_t>(eq.getConsumedAmmo()));
                totalW += w * (static_cast<float>(rem) / static_cast<float>(maxAmmo));
            } else {
                totalW += w;
            }
        } else if (t == kItemTypeShield) {
            if (eq.getHitPointsRaw() > 0) {
                totalW += w;
            }
        } else {
            totalW += w;
        }
    }
    return totalW;
}

} // namespace

void SetHelpPopoverVisible(ListWindowState& st, bool vis) {
    st.helpOpen = vis;
    if (vis) {
        st.rightPane.vScrollbar.dragging = false;
        st.dropScrollbar.dragging        = false;
    }
    if (st.helpBg) {
        if (vis) st.helpBg->show();
        else st.helpBg->hide();
    }
    for (int i = 0; i < kMaxHelpDividers; ++i) {
        if (st.helpDividers[i]) {
            if (vis) st.helpDividers[i]->show();
            else st.helpDividers[i]->hide();
        }
    }
    for (int i = 0; i < kMaxHelpLines; ++i) {
        if (st.helpLines[i]) {
            if (vis) st.helpLines[i]->show();
            else st.helpLines[i]->hide();
        }
    }
    UpdateHelpBtnVisual(st, vis);
}

void PositionCenterCharacterPreview(ListWindowState& st, MbInventoryWindow* win) {
    if (!win) return;

    if (RglWidget* cb = win->charButtonWidget(0)) {
        cb->setPosition(RglVector2{st.alcoveX, st.alcoveY});
        cb->setUpperRight(RglVector2{st.alcoveW, st.alcoveH});
        cb->zOffset() = kZCharPreview;
        RglMesh* mesh = cb->meshes()[0];
        if (mesh && mesh != st.lastScaledCharMesh) {
            using StoreBoundsFn = void(*)(RglMesh*, RglVector4*, RglVector4*);
            using BBoxFn        = void(*)(RglMesh*);
            auto storeBounds = GamePtr<StoreBoundsFn>(rva::rglMesh_storeBounds);
            auto bboxFn      = GamePtr<BBoxFn>(rva::rglMesh_updateBoundingBox);

            RglVector4 bMin{}, bMax{};
            storeBounds(mesh, &bMin, &bMax);
            const float rawH = bMax.y - bMin.y;
            const float charScale = (rawH > 0.01f)
                ? std::clamp(st.alcoveH * 0.72f / rawH, 1.26f, 1.38f)
                : 1.30f;

            ScaleMeshVerticesXY(mesh, charScale, charScale);
            bboxFn(mesh);
            storeBounds(mesh, &bMin, &bMax);
            const float shiftX = st.alcoveW * 0.5f - 0.5f * (bMin.x + bMax.x) + 0.0056f * charScale;
            const float shiftY = st.alcoveH * 0.5f - 0.5f * (bMin.y + bMax.y) + 0.0085f * charScale;
            TranslateAndUpdateMesh(mesh, shiftX, shiftY, 0.0f);

            const float padY = 0.0020f;
            const float padX = padY * GetAspectComp();
            ClipTexturedQuadMeshToRect(mesh, padX, padY, st.alcoveW - padX, st.alcoveH - padY);
            st.lastScaledCharMesh = mesh;
        }
        if (st.dropdownOpen) cb->hide();
        else cb->show();
    }
    if (RglWidget* sh = win->charShadowWidget(0)) {
        sh->hide();
    }
}

void RefreshCenterCharacterImage(ListWindowState& st, MbInventoryWindow* win, int32_t troopNo) {
    if (!g_gameBase || !win || !win->charButtonWidget(0) || !win->charShadowWidget(0)) return;
    win->charRotation(0) &= 3;
    ScopedRglString prop("inv_i_character");
    ScopedRglString sprop("inv_i_character_shadow");
    using UpdateCharFn = void(*)(MbInventoryWindow*, RglWidget**, RglWidget**,
                                 const RglString*, const RglString*, int32_t, int32_t);
    GamePtr<UpdateCharFn>(rva::mbInventoryWindow_updateCharImg)(
        win, &win->charButtonWidget(0), &win->charShadowWidget(0),
        &prop.get(), &sprop.get(), troopNo, win->charRotation(0));
    st.lastScaledCharMesh = nullptr;
    PositionCenterCharacterPreview(st, win);
}

void SyncEquipSelectHighlight(ListWindowState& st, MbInventoryWindow* win) {
    if (!st.equipSelectFrame || !win) return;
    MbGame* game = GetGame();
    const MbTroop* centerTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!st.dropdownOpen && st.selectedEquipSlot >= 0 && st.selectedEquipSlot < 9 &&
        !(st.isBattleMode && st.selectedEquipSlot == 8) &&
        centerTroop && centerTroop->equipment().m_items[st.selectedEquipSlot].isValid()) {
        if (RglWidget* ew = win->equipSlotWidget(0, st.selectedEquipSlot)) {
            st.equipSelectFrame->setPosition(ew->absPos());
            st.equipSelectFrame->show();
            return;
        }
    } else if (!centerTroop || st.selectedEquipSlot < 0 || st.selectedEquipSlot >= 9 ||
               !centerTroop->equipment().m_items[st.selectedEquipSlot].isValid() ||
               (st.isBattleMode && st.selectedEquipSlot == 8)) {
        st.selectedEquipSlot = -1;
    }
    st.equipSelectFrame->hide();
}

void UpdateCenterPaymentAndSwitcher(ListWindowState& st, MbInventoryWindow* win) {
    if (!st.uiBuilt || !win) return;
    if (st.isBattleMode) {
        st.dropdownOpen = false;
    }

    const bool isTradeMode = (st.originalMode == kInvModeTrade);
    const bool playerCanAfford = CanPlayerAffordTrade(st, win);
    const float aspect = GetAspectComp();
    if (st.paymentText) {
        if (!isTradeMode) {
            if (st.paymentBg) st.paymentBg->hide();
            st.paymentText->hide();
        } else {
            const int32_t net = win->totalCost();
            std::string payMsg;
            if (net < 0) {
                const std::string cur = FormatCurrencyNative(-net);
                payMsg = TrimTrailingSpaces(
                    FormatLoc1Str("ui_notification_payment_value", "You must pay %s.", cur.c_str()));
                st.paymentText->setTextColor(kColorPayCrimson);
            } else if (net > 0) {
                const std::string cur = FormatCurrencyNative(net);
                payMsg = TrimTrailingSpaces(
                    FormatLoc1Str("ui_notification_payment_receive_value", "You will receive %s.", cur.c_str()));
                st.paymentText->setTextColor(kColorRecvForest);
            } else {
                payMsg = FormatCurrencyNative(0);
                st.paymentText->setTextColor(kColorInkDark);
            }
            const float payMaxW = std::max(0.080f, st.paymentText->upperRight().x - 0.004f);
            FitSingleLineTextToWidget(st.paymentText, payMsg, payMaxW, 0.0156f, 0.76f, aspect);
            CenterWidgetTextInk(st.paymentText, true, true);
            const int32_t payState = playerCanAfford ? 0 : 1;
            if (st.paymentBg && st.lastPaymentBarState != payState) {
                st.lastPaymentBarState = payState;
                if (RglMesh* m0 = st.paymentBg->meshes()[0]) {
                    SetMeshMaterialColor(m0, payState == 1 ? kColorTradeBarWarnBg : kColorTradeBarBg);
                }
                if (RglMesh* m1 = st.paymentBg->meshes()[1]) {
                    SetMeshMaterialColor(m1, payState == 1 ? kColorTradeBarWarnBrd : kColorTradeBarBorder);
                }
            }
            if (st.paymentBg) st.paymentBg->show();
            st.paymentText->show();
        }
    }

    if (st.doneBtn && st.doneBtnEnabled != playerCanAfford) {
        st.doneBtnEnabled = playerCanAfford;
        if (playerCanAfford) {
            st.doneBtn->enable();
            ApplyButtonStateTints(st.doneBtn, kTintDoneGold, kTintDoneHover, kTintDoneDown);
            st.doneBtn->setTextColor(kColorDoneInk);
            st.doneBtn->setTextHighlightColor(kColorDoneInk);
        } else {
            st.doneBtn->disable();
            st.doneBtn->clearStates();
            ApplyButtonStateTints(st.doneBtn, kTintBtnDisabled, kTintBtnDisabled, kTintBtnDisabled);
            st.doneBtn->setTextColor(kColorBtnDisabledText);
            st.doneBtn->setTextHighlightColor(kColorBtnDisabledText);
        }
    }

    MbGame* game = GetGame();
    const MbTroop* curTroop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    const int32_t totalComp = static_cast<int32_t>(st.companions.size());

    if (st.charDropBtn && curTroop) {
        constexpr float kBtnFontH = 0.0168f;
        constexpr float kTriH     = 0.0120f;
        const float triW          = kTriH * aspect;
        const RglVector2 btnSize{kBtnFontH * aspect, kBtnFontH};
        const std::string curName = TrimSpaces(GetTroopDisplayName(curTroop));
        const std::string lvlStr  = PadTrailingCjk(TrimSpaces(FormatLoc1Int("ui_inv_level_value", "Level %d", curTroop->level())));
        std::string fullHdr = PadTrailingCjk(curName) + " (" + lvlStr;
        if (IsCjkUi() && !fullHdr.empty() && fullHdr.back() != ' ') fullHdr.push_back(' ');
        fullHdr.push_back(')');
        const RglVector2 ur = st.charDropBtn->upperRight();
        const float triLeftX = ur.x - triW - 0.008f;
        const float rightLimit = st.isBattleMode ? (ur.x - 0.006f) : (triLeftX - 0.004f);
        const float availW = std::max(0.060f, rightLimit - 0.008f);
        const std::string trimmedName = TruncateSingleLineWithEllipsis(fullHdr, availW, btnSize);
        SetWidgetTextSafe(st.charDropBtn, trimmedName);
        RglVector4 bMin{}, bMax{};
        if (GetWidgetTextInkBounds(st.charDropBtn, bMin, bMax)) {
            const float dx = (!st.isBattleMode && bMax.x > rightLimit) ? (rightLimit - bMax.x) : 0.0f;
            const float dy = ur.y * 0.5f - 0.5f * (bMin.y + bMax.y);
            TranslateWidgetTextMesh(st.charDropBtn, dx, dy);
        }

        const int32_t dropBtnState = st.isBattleMode ? 2 : (st.dropdownOpen ? 1 : 0);
        if (st.isBattleMode) {
            st.charDropBtn->disable();
            st.charDropBtn->setTextColor(kColorDisabledGray);
            st.charDropBtn->setTextHighlightColor(kColorDisabledGray);
        } else {
            st.charDropBtn->enable();
            st.charDropBtn->setTextColor(kColorBtnInk);
            st.charDropBtn->setTextHighlightColor(kColorBtnInk);
        }

        if (st.lastDropBtnState != dropBtnState) {
            st.lastDropBtnState = dropBtnState;
            if (dropBtnState == 2) {
                ApplyButtonStateTints(st.charDropBtn, kTintBtnDisabled, kTintBtnDisabled, kTintBtnDisabled);
                SetSortButtonDirectionIcon(st.charDropBtn, false, false, kColorDisabledGray);
            } else if (dropBtnState == 1) {
                ApplyButtonStateTints(st.charDropBtn, kTintDropBtnOpen, kTintDropBtnOpenHover, kTintBtnWarmDown);
                SetSortButtonDirectionIcon(st.charDropBtn, true, true, kColorBtnInk, kTriH, triLeftX);
            } else {
                ApplyButtonStateTints(st.charDropBtn, kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown);
                SetSortButtonDirectionIcon(st.charDropBtn, true, false, kColorBtnInk, kTriH, triLeftX);
            }
        }
    }
    {
        const bool navEnabled = (!st.isBattleMode && totalComp > 1);
        const int32_t navState = navEnabled ? 1 : 0;
        if (st.lastNavBtnsState != navState) {
            st.lastNavBtnsState = navState;
            auto syncNavBtn = [&](RglSimpleButtonWidget* btn, wse2_inv::assets::UiIcon ic) {
                if (!btn) return;
                const RglVector2 ur = btn->upperRight();
                if (navEnabled) {
                    btn->enable();
                    ApplyButtonStateTints(btn, kTintBtnWarm, kTintBtnWarmHover, kTintBtnWarmDown);
                    SetButtonIconOverlay(btn, ic, ur.x, ur.y, 0.015f, kColorBtnInk);
                } else {
                    btn->disable();
                    ApplyButtonStateTints(btn, kTintBtnDisabled, kTintBtnDisabled, kTintBtnDisabled);
                    SetButtonIconOverlay(btn, ic, ur.x, ur.y, 0.015f, kColorBtnDisabledInk);
                }
            };
            syncNavBtn(st.prevCharBtn, wse2_inv::assets::UiIcon::NavPrev);
            syncNavBtn(st.nextCharBtn, wse2_inv::assets::UiIcon::NavNext);
        }
    }

    const int32_t maxVis        = GetDropdownMaxVisible(st);
    const int32_t maxDropScroll = std::max(0, totalComp - maxVis);
    st.dropdownScroll = std::clamp(st.dropdownScroll, 0, maxDropScroll);
    const bool needsDropScroll = (totalComp > maxVis);

    const auto* wm = GamePtr<const RglWindowManager*>(rva::g_windowManager);
    const RglVector2 cursor = wm ? wm->cursorPos() : RglVector2{-1.0f, -1.0f};
    int visibleDropCount = 0;
    const float itemW = needsDropScroll ? (st.dropW - st.dropSbW - 0.014f) : (st.dropW - 0.012f);
    const float dropTopY = kHeaderY - 0.004f;

    for (int i = 0; i < kDropdownMaxVisible; ++i) {
        if (!st.dropItems[i]) continue;
        const int idx = st.dropdownScroll + i;
        if (i >= maxVis || !st.dropdownOpen || st.isBattleMode || idx >= totalComp) {
            st.dropItems[i]->hide();
            continue;
        }
        const CompanionEntry& ce = st.companions[static_cast<size_t>(idx)];
        const std::string cleanName = TrimSpaces(ce.name);
        const std::string lvlStr = PadTrailingCjk(TrimSpaces(FormatLoc1Int("ui_inv_level_value", "Level %d", ce.level)));
        std::string label = PadTrailingCjk(cleanName) + " (" + lvlStr;
        if (ce.modRestricted) {
            const std::string restr = PadTrailingCjk(TrimSpaces(LocText("ui_inv_mod_restricted", "Mod Restricted")));
            label += ", " + restr;
        }
        if (IsCjkUi() && !label.empty() && label.back() != ' ') label.push_back(' ');
        label.push_back(')');

        const float iy = dropTopY - kDropTopPad - static_cast<float>(i + 1) * kDropRowStep + 0.001f;
        st.dropItems[i]->setPosition(RglVector2{st.dropX + 0.006f, iy});
        st.dropItems[i]->setUpperRight(RglVector2{itemW, kDropRowH});

        const bool widthChanged = (std::fabs(st.lastDropItemW - itemW) > 0.0005f);
        if (widthChanged) {
            RglMesh* downMesh = CreateSolidRectMesh(itemW, kDropRowH, kColorDropRowActiveHov);
            st.dropItems[i]->setMesh(3, downMesh);
            st.dropItems[i]->meshesInUse()[3] = (downMesh != nullptr);
            st.dropItems[i]->setMesh(4, nullptr);
            st.dropItems[i]->meshesInUse()[4] = false;
            st.dropItems[i]->setMesh(5, nullptr);
            st.dropItems[i]->meshesInUse()[5] = false;
        }

        if (ce.modRestricted) {
            st.dropItems[i]->disable();
            st.dropItems[i]->setTextColor(kColorDisabledGray);
            st.dropItems[i]->setTextHighlightColor(kColorDisabledGray);
            UpdateButtonSlotTintOrSolid(st.dropItems[i], 4, itemW, kDropRowH, kColorDropRowIdle);
            UpdateButtonSlotTintOrSolid(st.dropItems[i], 5, itemW, kDropRowH, kColorDropRowIdle);
        } else {
            st.dropItems[i]->enable();
            const bool isCur = (ce.troopNo == st.centerTroopNo);
            const uint32_t textCol = isCur ? kColorHelpTitle : kColorDropText;
            st.dropItems[i]->setTextColor(textCol);
            st.dropItems[i]->setTextHighlightColor(textCol);
            UpdateButtonSlotTintOrSolid(st.dropItems[i], 4, itemW, kDropRowH,
                                        isCur ? kColorDropRowActive : kColorDropRowIdle);
            UpdateButtonSlotTintOrSolid(st.dropItems[i], 5, itemW, kDropRowH,
                                        isCur ? kColorDropRowActiveHov : kColorDropRowHover);
        }
        constexpr float kDropFontH = 0.0155f;
        const RglVector2 dropTextSize{kDropFontH * aspect, kDropFontH};
        const float maxDropLabelW = std::max(0.060f, itemW - 0.012f);
        SetWidgetTextSafe(st.dropItems[i], TruncateSingleLineWithEllipsis(label, maxDropLabelW, dropTextSize));
        CenterWidgetTextInk(st.dropItems[i], false, true);
        st.dropItems[i]->show();
        ++visibleDropCount;
    }
    if (visibleDropCount > 0) {
        st.lastDropItemW = itemW;
    }

    if (st.dropBg) {
        if (visibleDropCount > 0) {
            const float bgH = kDropTopPad + static_cast<float>(visibleDropCount) * kDropRowStep + kDropBotPad;
            const float bgY = dropTopY - bgH;
            st.dropY = bgY;
            st.dropH = bgH;
            st.dropBg->setPosition(RglVector2{st.dropX, bgY});
            st.dropBg->setUpperRight(RglVector2{st.dropW, bgH});
            if (std::fabs(bgH - st.lastDropBgH) > 0.0005f) {
                RebuildSolidFramedBoxMeshes(st.dropBg, st.dropW, bgH,
                                            kColorPopupBg, kColorPopupBorder, 0.0020f,
                                            kColorPopupOutline, /*opaqueDepthWrite=*/false);
                st.lastDropBgH = bgH;
            }
            st.dropBg->show();

            const float sbH = static_cast<float>(visibleDropCount) * kDropRowStep;
            const float sbY = dropTopY - kDropTopPad - sbH;
            SyncSlimScrollbar(st.dropScrollbar,
                              st.dropX + st.dropW - st.dropSbW - 0.005f, sbY, st.dropSbW, sbH,
                              st.dropdownScroll, maxVis, totalComp,
                              !needsDropScroll,
                              kColorDropScrollTrack, kColorDropScrollThumb, kColorDropScrollThumbHover,
                              cursor);
        } else {
            st.dropBg->hide();
            SyncSlimScrollbar(st.dropScrollbar,
                              st.dropX + st.dropW - st.dropSbW - 0.005f, 0.0f, st.dropSbW, 0.0f,
                              0, maxVis, totalComp,
                              true,
                              kColorDropScrollTrack, kColorDropScrollThumb, kColorDropScrollThumbHover,
                              cursor);
        }
    }

    SyncDropdownPaperdollExclusion(st, win);
}

void UpdateEightStatIcons(ListWindowState& st, const MbItem* hoveredItem) {
    if (!st.uiBuilt) return;
    MbGame* game = GetGame();
    const MbTroop* troop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!troop) return;

    int32_t headA = 0, bodyA = 0, legA = 0;
    for (int s = 4; s <= 7; ++s) {
        const MbItem& eq = troop->equipment().m_items[s];
        if (!eq.isValid()) continue;
        using GetArmorFn = int32_t(*)(const MbItem*);
        headA += GamePtr<GetArmorFn>(rva::mbItem_getHeadArmor)(&eq);
        bodyA += GamePtr<GetArmorFn>(rva::mbItem_getBodyArmor)(&eq);
        legA  += GamePtr<GetArmorFn>(rva::mbItem_getLegArmor)(&eq);
    }
    const float encumbrance = CalcEquippedEncumbrance(troop);

    const int32_t vals[kNumStatCells] = {
        headA,
        bodyA,
        legA,
        0, // slot 3 displays float encumbrance
        troop->attribute(0),
        troop->attribute(1),
        troop->skillLevel(kSkillRiding),
        troop->skillLevel(kSkillPowerDraw),
        troop->skillLevel(kSkillPowerThrow),
        troop->skillLevel(kSkillShield)
    };

    bool deficit[kNumStatCells]{};
    if (hoveredItem && hoveredItem->isValid()) {
        if (const MbItemKind* k = GetItemKindSafe(hoveredItem->m_itemKindNo)) {
            using GetDiffFn = int32_t(*)(const MbItem*);
            const int32_t diff = GamePtr<GetDiffFn>(rva::mbItem_getDifficulty)(hoveredItem);
            const uint8_t t = k->itemType();
            if (diff > 0) {
                if (t == kItemTypeHorse) {
                    if (vals[6] < diff) deficit[6] = true;
                } else if (t == kItemTypeBow) {
                    if (vals[7] < diff) deficit[7] = true;
                } else if (t == kItemTypeThrown) {
                    if (vals[8] < diff) deficit[8] = true;
                } else if (t == kItemTypeShield) {
                    if (vals[9] < diff) deficit[9] = true;
                } else if (t == kItemTypeOneHanded || t == kItemTypeTwoHanded || t == kItemTypePolearm ||
                           t == kItemTypeCrossbow || t == kItemTypeHeadArmor || t == kItemTypeBodyArmor ||
                           t == kItemTypeFootArmor || t == kItemTypeHandArmor) {
                    if (vals[4] < diff) deficit[4] = true;
                }
            }
        }
    }

    const float aspect = GetAspectComp();
    const bool troopChanged = (st.lastStatTroopNo != st.centerTroopNo);
    bool topRowDirty = troopChanged;
    bool botRowDirty = troopChanged;

    for (int i = 0; i < kNumStatCells; ++i) {
        const uint32_t col = deficit[i] ? kColorBrightRed : kColorStatInk;
        char buf[32]{};
        if (i == 3) {
            std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(encumbrance));
        } else {
            std::snprintf(buf, sizeof(buf), "%d", vals[i]);
        }
        const std::string textStr(buf);
        const bool textChanged  = (st.lastStatText[i] != textStr);
        const bool colorChanged = (st.lastStatColor[i] != col);
        if (!troopChanged && !textChanged && !colorChanged) {
            continue;
        }

        st.lastStatText[i]  = textStr;
        st.lastStatColor[i] = col;
        if (textChanged) {
            if (i < 4) topRowDirty = true;
            else       botRowDirty = true;
        }

        if (st.statTexts[i]) {
            if (textChanged) {
                SetWidgetTextSafe(st.statTexts[i], textStr);
            }
            st.statTexts[i]->setTextColor(col);
            st.statTexts[i]->setTextHighlightColor(col);
        }
        if (st.statIcons[i] && st.statIcons[i]->meshes()[0]) {
            SetMeshMaterialColor(st.statIcons[i]->meshes()[0], col);
        }

        if (textChanged || troopChanged) {
            std::string tip;
            switch (i) {
                case 0: tip = FormatLoc1Int("ui_head_armor", "Head Armor: %d", vals[0]); break;
                case 1: tip = FormatLoc1Int("ui_body_armor", "Body Armor: %d", vals[1]); break;
                case 2: tip = FormatLoc1Int("ui_leg_armor",  "Leg Armor: %d",  vals[2]); break;
                case 3: tip = FormatLoc1Float("ui_encumbrance", "Encumbrance: %2.1f", encumbrance); break;
                case 4: tip = FormatStatTooltipLine(CapitalizeFirstAscii(LocText("ui_strength", "Strength")), vals[4]); break;
                case 5: tip = FormatStatTooltipLine(CapitalizeFirstAscii(LocText("ui_agility", "Agility")), vals[5]); break;
                case 6: tip = FormatStatTooltipLine(GetDynamicSkillName(kSkillRiding, "Riding"), vals[6]); break;
                case 7: tip = FormatStatTooltipLine(GetDynamicSkillName(kSkillPowerDraw, "Power Draw"), vals[7]); break;
                case 8: tip = FormatStatTooltipLine(GetDynamicSkillName(kSkillPowerThrow, "Power Throw"), vals[8]); break;
                case 9: tip = FormatStatTooltipLine(GetDynamicSkillName(kSkillShield, "Shield"), vals[9]); break;
            }
            st.statTips[i] = std::move(tip);
        }
    }

    auto layoutStatRow = [&](int startIdx, int count, const float* fracs,
                             float rowY, float rowH, float baseFontH, float pairGap) {
        if (count <= 0 || st.statInnerW <= 0.02f) return;
        float slotX = st.statInnerX;

        for (int k = 0; k < count; ++k) {
            const int idx = startIdx + k;
            const float slotW     = st.statInnerW * fracs[k];
            const float cellIconH = GetStatCellIconH(idx);
            const float cellIconW = cellIconH * aspect;
            const float iconY     = rowY + (rowH - cellIconH) * 0.5f;

            // Keep baseFontH / pairGap untouched when the cell fits; only shrink on narrow
            // 4:3 aspects or 3-digit mod values so adjacent stat cells never overlap.
            float effectiveGap = pairGap;
            if (st.statTexts[idx] && !st.lastStatText[idx].empty()) {
                const RglVector2 baseSize{baseFontH * aspect, baseFontH};
                const float rawInkW = MeasureTextWidth(st.lastStatText[idx], baseSize);
                const float availForPair = std::max(0.010f, slotW - 0.0012f);
                float fitFontH = baseFontH;
                if (cellIconW + effectiveGap + rawInkW > availForPair) {
                    effectiveGap = std::min(effectiveGap, 0.0016f);
                    const float availTextW = std::max(0.006f, availForPair - cellIconW - effectiveGap);
                    fitFontH = ComputeFittedFontHeight(rawInkW, availTextW, baseFontH, 0.72f);
                }
                const RglVector2 curSz = st.statTexts[idx]->textSize();
                if (std::fabs(curSz.y - fitFontH) > 1e-4f) {
                    st.statTexts[idx]->setTextSize(RglVector2{fitFontH * aspect, fitFontH});
                    st.statTexts[idx]->setTextPosition(RglVector2{0.0f, CalcSingleLineTextY(rowH, fitFontH)});
                    SetWidgetTextSafe(st.statTexts[idx], st.lastStatText[idx]);
                }
            }

            RglVector4 bMin{}, bMax{};
            bool hasInk = false;
            float inkW = 0.010f;
            if (st.statTexts[idx] && GetWidgetTextInkBounds(st.statTexts[idx], bMin, bMax)) {
                hasInk = true;
                inkW = std::max(0.004f, bMax.x - bMin.x);
            }

            const float groupW = cellIconW + effectiveGap + inkW;
            const float pairX  = slotX + (slotW - groupW) * 0.5f;
            if (st.statIcons[idx]) {
                st.statIcons[idx]->setPosition(RglVector2{pairX, iconY});
            }
            if (st.statTexts[idx]) {
                st.statTexts[idx]->setPosition(RglVector2{pairX + cellIconW + effectiveGap, rowY});
                if (hasInk) {
                    const float dx = -bMin.x;
                    const float dy = rowH * 0.5f - 0.5f * (bMin.y + bMax.y);
                    TranslateWidgetTextMesh(st.statTexts[idx], dx, dy);
                }
            }
            slotX += slotW;
        }
    };

    if (topRowDirty) {
        layoutStatRow(0, 4, kStatTopRowFracs, st.statTopRowY, st.statTopRowH, 0.0156f, 0.0031f);
    }
    if (botRowDirty) {
        layoutStatRow(4, 6, kStatBotRowFracs, st.statBotRowY, st.statBotRowH, 0.0148f, 0.0028f);
    }
    st.lastStatTroopNo = st.centerTroopNo;
}

void RefreshEquipmentGridVisuals(ListWindowState& st, MbInventoryWindow* win) {
    if (!win || !st.uiBuilt) return;
    MbGame* game = GetGame();
    const MbTroop* troop = game ? game->getTroopSafe(st.centerTroopNo) : nullptr;
    if (!troop) return;

    const float aspect = GetAspectComp();
    for (int32_t s = 0; s < 9; ++s) {
        RglWidget* ew = win->equipSlotWidget(0, s);
        if (!ew) continue;
        BindEquipmentSlotVisual(ew, st.equipBorderFrames[s], troop->equipment().m_items[s],
                                st.centerTroopNo, st.equipSlotW, st.equipSlotH, aspect);
        if (s == 8 && st.isBattleMode) {
            ew->disable();
            if (st.equipBorderFrames[s] && st.equipBorderFrames[s]->meshes()[0]) {
                SetMeshMaterialColor(st.equipBorderFrames[s]->meshes()[0], kColorDisabledGray);
            }
            for (int m = 0; m < 10; ++m) {
                if (ew->meshesInUse()[m] && ew->meshes()[m]) {
                    SetMeshMaterialColor(ew->meshes()[m], 0xAA8E8882U);
                }
            }
        } else {
            ew->enable();
        }
        win->equipFlags(0, s) &= ~2U;
    }
    SyncEquipSelectHighlight(st, win);
}

void RefreshAllListUi(ListWindowState& st, MbInventoryWindow* win) {
    if (!win) return;
    st.dirtyRefresh = false;
    const LeftOrderedSlotsOverride ordOv = GetInventoryLeftOrderedSlotsOverride();
    st.leftOrderedSlots          = ordOv.active;
    st.lastLeftOrderedGen        = ordOv.generation;
    st.leftPane.orderedSlotMode  = ordOv.active;
    st.rightPane.orderedSlotMode = false;
    if (st.uiBuilt && st.leftOrderedSlots != st.builtHelpOrderedSlots) {
        RebuildHelpPopoverUi(st, win);
    }
    NotifyModStatusBarRefresh(st, st.originalMode);
    RebuildPaneRows(st, st.leftPane, win);
    RebuildPaneRows(st, st.rightPane, win);
    UpdatePaneHeaderTitlesAndGold(st, win);
    UpdatePaneWidgets(st, st.leftPane, win);
    UpdatePaneWidgets(st, st.rightPane, win);
    UpdateCenterPaymentAndSwitcher(st, win);
    UpdateHelpBtnVisual(st, st.helpOpen);
    UpdateEightStatIcons(st, nullptr);
    RefreshEquipmentGridVisuals(st, win);
}

} // namespace wse2inv::list_ui
