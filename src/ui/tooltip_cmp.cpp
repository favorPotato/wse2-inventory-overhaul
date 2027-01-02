#include "ui/tooltip_cmp.hpp"
#include "ui/tooltip_internal.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/storage_adapter.hpp"
#include "ui/rgl_utils.hpp"
#include "ui/text_format.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace wse2inv {

namespace {

using namespace tooltip_detail;

using ShowItemTooltipFn = void(*)(MbInventoryWindow*, const MbItem*, const RglVector2*, int32_t, int32_t, int32_t);
ShowItemTooltipFn g_origShowItemTooltip = nullptr;

HoverTooltipContext g_hoverCtx{};
int32_t             g_activeTroopOverride = -1;
int32_t             g_anchorSideOverride  = 0;
float               g_anchorEdgeXOverride = 0.0f;

struct ScopedPlayerTroopSwap {
    MbGame* game      = nullptr;
    int32_t savedNo   = -1;
    bool    swapped   = false;

    explicit ScopedPlayerTroopSwap(int32_t targetTroopNo) {
        game = GetGame();
        if (!game || targetTroopNo < 0 || targetTroopNo >= game->numTroops()) return;
        const int32_t cur = game->playerTroopNo();
        if (targetTroopNo != cur) {
            savedNo = cur;
            game->playerTroopNo() = targetTroopNo;
            swapped = true;
        }
    }

    ~ScopedPlayerTroopSwap() {
        if (swapped && game) {
            game->playerTroopNo() = savedNo;
        }
    }

    ScopedPlayerTroopSwap(const ScopedPlayerTroopSwap&) = delete;
    ScopedPlayerTroopSwap& operator=(const ScopedPlayerTroopSwap&) = delete;
};

bool IsSameItemAndModifier(const ItemCompareSpec& a, const ItemCompareSpec& b) {
    if (a.itemId != b.itemId) return false;
    const uint8_t modA = static_cast<uint8_t>((a.itemFlags >> 24) & 0xFFU);
    const uint8_t modB = static_cast<uint8_t>((b.itemFlags >> 24) & 0xFFU);
    return modA == modB;
}

int32_t CallItemGetHeadArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getHeadArmor)(item);
}

int32_t CallItemGetBodyArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getBodyArmor)(item);
}

int32_t CallItemGetLegArmor(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getLegArmor)(item);
}

int32_t CallItemGetDamage(const MbItem* item, bool isThrust) {
    using Fn = int32_t(*)(const MbItem*, bool);
    return GamePtr<Fn>(rva::mbItem_getDamage)(item, isThrust);
}

ItemCompareSpec BuildLiveItemCompareSpec(const MbItem& item) {
    ItemCompareSpec spec{};
    if (!item.isValid()) return spec;
    const MbItemKind* kind = GetItemKindSafe(item.m_itemKindNo);
    if (!kind) return spec;

    spec.itemId       = item.m_itemKindNo;
    spec.itemFlags    = item.m_itemFlags;
    spec.itemType     = kind->itemType();
    spec.properties   = kind->properties();
    spec.capabilities = kind->capabilities();
    spec.headArmor    = CallItemGetHeadArmor(&item);
    spec.bodyArmor    = CallItemGetBodyArmor(&item);
    spec.legArmor     = CallItemGetLegArmor(&item);
    spec.hitPoints    = CallItemGetMaxHitPoints(&item);
    spec.speedRating  = kind->speedRating();
    spec.missileSpeed = kind->missileSpeed();
    spec.weaponLength = kind->weaponLength();
    spec.maxAmmo      = CallItemGetMaxAmmo(&item);
    spec.weight       = kind->weight();

    const int32_t swRaw = kind->swingDamageRaw();
    const int32_t thRaw = kind->thrustDamageRaw();
    spec.swingDamageType  = MbItemKind::decodeDamageType(swRaw);
    spec.thrustDamageType = MbItemKind::decodeDamageType(thRaw);
    spec.swingDamage      = (MbItemKind::decodeDamageVal(swRaw) > 0) ? CallItemGetDamage(&item, false) : 0;
    spec.thrustDamage     = (MbItemKind::decodeDamageVal(thRaw) > 0) ? CallItemGetDamage(&item, true)  : 0;
    spec.displayName      = GetItemDisplayName(item);
    return spec;
}

const char* DeltaStatLabelKey(CompareDeltaRow::StatKind kind, const char*& outFallback) {
    switch (kind) {
        case CompareDeltaRow::StatKind::HeadArmor:        outFallback = "Head Armor";    return "ui_head_armor";
        case CompareDeltaRow::StatKind::BodyArmor:        outFallback = "Body Armor";    return "ui_body_armor";
        case CompareDeltaRow::StatKind::LegArmor:         outFallback = "Leg Armor";     return "ui_leg_armor";
        case CompareDeltaRow::StatKind::SwingDamage:      outFallback = "Swing";         return "ui_swing";
        case CompareDeltaRow::StatKind::ThrustDamage:     outFallback = "Thrust";        return "ui_thrust";
        case CompareDeltaRow::StatKind::RangedDamage:     outFallback = "Damage";        return "ui_damage";
        case CompareDeltaRow::StatKind::ThrowDamage:      outFallback = "Ranged";        return "ui_ranged_damage";
        case CompareDeltaRow::StatKind::SpeedRating:      outFallback = "Speed";         return "ui_speed_rating";
        case CompareDeltaRow::StatKind::WeaponLength:     outFallback = "Reach";         return "ui_weapon_reach";
        case CompareDeltaRow::StatKind::MissileSpeed:     outFallback = "Shot Speed";    return "ui_inv_stat_shot_speed";
        case CompareDeltaRow::StatKind::HitPoints:        outFallback = "Hit Points";    return "ui_hit_points";
        case CompareDeltaRow::StatKind::MaxAmmo:          outFallback = "Ammo";          return "ui_inv_stat_ammo";
        case CompareDeltaRow::StatKind::HorseArmor:       outFallback = "Armor";         return "ui_armor";
        case CompareDeltaRow::StatKind::HorseSpeed:       outFallback = "Speed";         return "ui_speed";
        case CompareDeltaRow::StatKind::HorseManeuver:    outFallback = "Maneuver";      return "ui_maneuver";
        case CompareDeltaRow::StatKind::HorseCharge:      outFallback = "Charge";        return "ui_charge";
        case CompareDeltaRow::StatKind::ShieldResistance: outFallback = "Resistance";    return "ui_resistance";
        case CompareDeltaRow::StatKind::ShieldSize:       outFallback = "Size";          return "ui_size";
        case CompareDeltaRow::StatKind::Weight:           outFallback = "Weight";        return "ui_weight";
    }
    outFallback = "";
    return "";
}

std::string StripFormatSpecifiers(std::string s) {
    const size_t colonAscii = s.find(':');
    const size_t colonFull  = s.find("\xEF\xBC\x9A");
    size_t cut = std::string::npos;
    if (colonAscii != std::string::npos) cut = colonAscii;
    if (colonFull != std::string::npos && (cut == std::string::npos || colonFull < cut)) cut = colonFull;
    if (cut != std::string::npos) {
        s.resize(cut);
    }
    return TrimTrailingSpaces(std::move(s));
}

std::string LocalizedStatLabel(CompareDeltaRow::StatKind kind) {
    const char* fb = "";
    const char* key = DeltaStatLabelKey(kind, fb);
    std::string label = StripFormatSpecifiers(LocText(key, fb));
    if (label.empty() || label.find('%') != std::string::npos) {
        label = fb;
    }
    return label;
}

void AppendCompareBlock(const ItemCompareSpec& hoverSpec,
                        const ItemCompareSpec& eqSpec,
                        bool hasAltWeaponSlot) {
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm || wm->tooltipCurLine() >= kTooltipMaxLines - 2) return;

    const bool isIdentical = IsSameItemAndModifier(hoverSpec, eqSpec);

    if (isIdentical) {
        if (hasAltWeaponSlot && wm->tooltipCurLine() < kTooltipMaxLines) {
            AppendNativeTooltipLine(" ", kLineScaleSpacer, kColorMuted, true);
            const std::string clickWep = NormalizeTooltipText(
                LocText("ui_inv_click_weapon_compare", "Click an equipped weapon to compare"));
            AppendNativeTooltipLine(clickWep.c_str(), kLineScaleHint, kColorMuted, true);
        }
        return;
    }

    AppendNativeTooltipLine(" ", kLineScaleSpacer, kColorMuted, true);

    const std::string cmpHeader = NormalizeTooltipText(
        FormatLoc1Str("ui_inv_comparing", "Comparing: %s", TrimTrailingSpaces(eqSpec.displayName).c_str()));
    AppendNativeTooltipLine(cmpHeader.c_str(), kLineScaleBody, kColorGold, true);

    const bool isCjkUi = IsCjkUi();
    const int32_t reserveLines = hasAltWeaponSlot ? 2 : 1;
    const auto deltas = ComputeCompareDeltas(hoverSpec, eqSpec);
    for (const auto& d : deltas) {
        if (wm->tooltipCurLine() >= kTooltipMaxLines - reserveLines) break;
        const std::string label = LocalizedStatLabel(d.kind);
        const uint32_t color = d.isImprovement() ? kColorGreen
                             : (d.isRegression() ? kColorRed : kColorNormal);
        const char* sep = ContainsCjkIdeograph(label) ? "  " : " ";
        char lineBuf[192]{};
        if (d.isFloat) {
            std::snprintf(lineBuf, sizeof(lineBuf), isCjkUi ? "%s%s(%+.1f )" : "%s%s(%+.1f)",
                          label.c_str(), sep, static_cast<double>(d.floatDelta));
        } else {
            std::snprintf(lineBuf, sizeof(lineBuf), isCjkUi ? "%s%s(%+d )" : "%s%s(%+d)",
                          label.c_str(), sep, d.intDelta);
        }
        AppendNativeTooltipLine(lineBuf, kLineScaleBody, color, true);
    }

    if (hasAltWeaponSlot && wm->tooltipCurLine() < kTooltipMaxLines) {
        const std::string clickWep = NormalizeTooltipText(
            LocText("ui_inv_click_weapon_compare", "Click an equipped weapon to compare"));
        AppendNativeTooltipLine(clickWep.c_str(), kLineScaleHint, kColorMuted, true);
    }
}

void SanitizeShowTooltipArgs(int32_t& gridType, int32_t& slotNo) {
    if (gridType < -1 || gridType > 3) {
        gridType = -1;
        slotNo = 0;
        return;
    }
    if (gridType == 0 || gridType == 1) {
        if (slotNo < 0 || slotNo >= kVanillaMaxInvSlots) slotNo = 0;
    } else if (gridType == 2 || gridType == 3) {
        if (slotNo < 0 || slotNo >= kNumEquipSlots) slotNo = 0;
    }
}

void RewriteUnitConsumableTooltipLines(const MbItem& item, const HoverTooltipContext& ctx) {
    if (!g_gameBase || !g_config.stack_consumables_by_unit || !ctx.active ||
        ctx.isFromEquipmentSlot || !ctx.isUnitConsumable || ctx.hoveredMaxAmmo <= 0) {
        return;
    }
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (!wm) return;

    const int32_t lineCount = std::min(wm->tooltipCurLine(), kTooltipMaxLines);
    if (lineCount <= 0) return;

    const int32_t rem = std::max(0, ctx.hoveredMaxAmmo - static_cast<int32_t>(item.getConsumedAmmo()));
    const std::string ammoLine = "(" + std::to_string(rem) + " / " + std::to_string(ctx.hoveredMaxAmmo) + ")";
    const std::string buyTmpl  = LocText("ui_buying_price", "Buying price: %d");
    const std::string sellTmpl = LocText("ui_sell_price", "Sell price: %d");
    const std::string wtTmpl   = LocText("ui_weight", "Weight: %2.1f");
    const std::string unitPriceStr =
        (ctx.hoveredUnitPrice >= 0) ? std::to_string(ctx.hoveredUnitPrice) : std::string{};
    const std::string unitWeightStr =
        (ctx.hoveredUnitWeight > 0.0f) ? FormatUnitConsumableWeight(ctx.hoveredUnitWeight) : std::string{};

    struct CapturedLine {
        std::string text;
        float       scale    = kLineScaleBody;
        uint32_t    color    = kColorNormal;
        bool        centered = true;
    };
    std::vector<CapturedLine> kept;
    kept.reserve(static_cast<size_t>(lineCount));

    RglString* lines    = wm->tooltipLines();
    float*     sizes    = wm->tooltipFontSizes();
    uint32_t*  colors   = wm->tooltipColors();
    bool*      centered = wm->tooltipCentered();

    bool changed       = false;
    bool strippedAmmo  = false;
    bool rewrotePrice  = false;
    bool rewroteWeight = false;

    for (int32_t i = 0; i < lineCount; ++i) {
        std::string text(lines[i].c_str());
        if (!strippedAmmo && TrimTrailingSpaces(text) == ammoLine) {
            strippedAmmo = true;
            changed      = true;
            continue;
        }
        std::string rewritten;
        if (!rewrotePrice && !unitPriceStr.empty() &&
            (RewriteLocSingleNumberLine(text, buyTmpl, unitPriceStr, rewritten) ||
             RewriteLocSingleNumberLine(text, sellTmpl, unitPriceStr, rewritten))) {
            text         = std::move(rewritten);
            rewrotePrice = true;
            changed      = true;
        } else if (!rewroteWeight && !unitWeightStr.empty() &&
                   RewriteLocSingleNumberLine(text, wtTmpl, unitWeightStr, rewritten)) {
            text          = std::move(rewritten);
            rewroteWeight = true;
            changed       = true;
        }
        kept.push_back(CapturedLine{std::move(text), sizes[i], colors[i], centered[i]});
    }

    if (!changed) return;

    wm->tooltipCurLine() = 0;
    for (const auto& c : kept) {
        AppendNativeTooltipLine(c.text.c_str(), c.scale, c.color, c.centered);
    }
}

void HookShowItemTooltip(MbInventoryWindow* win,
                         const MbItem* item,
                         const RglVector2* pos,
                         int32_t gridType,
                         int32_t slotNo,
                         int32_t pricePercent) {
    if (!g_origShowItemTooltip || !win || !item || !item->isValid() || !pos) return;
    if (!IsListInventoryWindowOpen()) {
        g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        return;
    }

    SanitizeShowTooltipArgs(gridType, slotNo);

    const int32_t effectiveTroopNo =
        (g_activeTroopOverride >= 0) ? g_activeTroopOverride
                                     : (g_hoverCtx.active ? g_hoverCtx.centerTroopNo : -1);

    ItemCompareSpec equipped[9]{};
    ItemCompareSpec hoverSpec = BuildLiveItemCompareSpec(*item);
    int32_t cmpSlot = -1;

    if (g_hoverCtx.active && !g_hoverCtx.isFromEquipmentSlot) {
        IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
        if (adapter) {
            for (int s = 0; s < 9; ++s) {
                const MbItem eq = adapter->getEquipment(g_hoverCtx.centerTroopNo, s);
                if (eq.isValid()) {
                    equipped[s] = BuildLiveItemCompareSpec(eq);
                }
            }
            cmpSlot = FindCompareTargetSlot(hoverSpec, equipped, g_hoverCtx.selectedWeaponSlot);
        }
    }

    bool nativePrintedReturnReclaim = false;
    if (g_hoverCtx.active && !g_hoverCtx.isFromEquipmentSlot && (gridType == 0 || gridType == 1)) {
        const uint32_t savedFlags = win->invFlags(gridType, slotNo);
        const int32_t  savedPrice = win->invPrices(gridType, slotNo);
        if (g_hoverCtx.hasReturnReclaimPrice && g_hoverCtx.returnReclaimPrice > 0) {
            win->invFlags(gridType, slotNo)  = savedFlags | 1U;
            win->invPrices(gridType, slotNo) = g_hoverCtx.returnReclaimPrice;
            nativePrintedReturnReclaim       = true;
        } else {
            win->invFlags(gridType, slotNo)  = savedFlags & ~1U;
        }
        {
            ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
            g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        }
        win->invFlags(gridType, slotNo)  = savedFlags;
        win->invPrices(gridType, slotNo) = savedPrice;
    } else if (g_hoverCtx.active && g_hoverCtx.isFromEquipmentSlot && (gridType == 2 || gridType == 3)) {
        const int32_t eqGrid = gridType - 2;
        const uint32_t savedEqFlags = win->equipFlags(eqGrid, slotNo);
        win->equipFlags(eqGrid, slotNo) &= ~1U;
        {
            ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
            g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
        }
        win->equipFlags(eqGrid, slotNo) = savedEqFlags;
    } else {
        ScopedPlayerTroopSwap troopGuard(effectiveTroopNo);
        g_origShowItemTooltip(win, item, pos, gridType, slotNo, pricePercent);
    }

    if (g_hoverCtx.active) {
        RewriteUnitConsumableTooltipLines(*item, g_hoverCtx);

        if (!nativePrintedReturnReclaim && g_hoverCtx.hasReturnReclaimPrice && g_hoverCtx.returnReclaimPrice > 0) {
            const char* pKey = g_hoverCtx.isReturnPrice ? "ui_return_price" : "ui_reclaim_price";
            const char* pFb  = g_hoverCtx.isReturnPrice ? "Return price: %d" : "Reclaim price: %d";
            const std::string pLine = FormatLoc1Int(pKey, pFb, g_hoverCtx.returnReclaimPrice);
            AppendNativeTooltipLine(pLine.c_str(), kLineScaleBody, kColorGold, true);
        }

        if (g_hoverCtx.hoveredQuantity > 1 && g_hoverCtx.hoveredUnitWeight > 0.0f) {
            const float totalW = g_hoverCtx.hoveredUnitWeight * static_cast<float>(g_hoverCtx.hoveredQuantity);
            const std::string twLine = FormatLoc1Float("ui_inv_total_weight", "Total weight: %.1f", totalW);
            AppendNativeTooltipLine(twLine.c_str(), kLineScaleBody, kColorNormal, true);
        }

        if (g_hoverCtx.hasExtraModTooltip && !g_hoverCtx.extraModTooltipText.empty()) {
            const auto extraLines = SplitTooltipSectionLines(g_hoverCtx.extraModTooltipText);
            const uint32_t col = (g_hoverCtx.extraModTooltipColor > 1U) ? g_hoverCtx.extraModTooltipColor : kColorGold;
            for (const auto& line : extraLines) {
                AppendNativeTooltipLine(line.c_str(), kLineScaleBody, col, true);
            }
        }

        if (cmpSlot >= 0) {
            bool hasAltWeaponSlot = false;
            if (cmpSlot <= 3) {
                for (int32_t s = 0; s <= 3; ++s) {
                    if (s != cmpSlot && equipped[s].isValid() &&
                        IsBroadWeaponFamilyCompatible(hoverSpec, equipped[s])) {
                        hasAltWeaponSlot = true;
                        break;
                    }
                }
            }
            AppendCompareBlock(hoverSpec,
                               equipped[cmpSlot],
                               hasAltWeaponSlot);
        }
    }

    FinalizeStyledTooltipLayout(*pos, g_anchorSideOverride, g_anchorEdgeXOverride);
}

} // namespace

void SetHoverTooltipContext(const HoverTooltipContext& ctx) {
    g_hoverCtx = ctx;
}

void ClearHoverTooltipContext() {
    g_hoverCtx = HoverTooltipContext{};
}

bool InstallTooltipCompareHook() {
    const bool okTooltip = InstallHookT(
        "mbInventoryWindow::showItemTooltip",
        rva::mbInventoryWindow_showItemTooltip,
        prolog::mbInventoryWindow_showItemTooltip,
        sizeof(prolog::mbInventoryWindow_showItemTooltip),
        &HookShowItemTooltip,
        &g_origShowItemTooltip);
    const bool okFrame = InstallTooltipStyleHook();
    return okTooltip && okFrame;
}

void InvokeEnhancedItemTooltip(MbInventoryWindow* win,
                               const MbItem& item,
                               const RglVector2& pos,
                               int32_t gridType,
                               int32_t slotNo,
                               int32_t pricePercent,
                               int32_t activeTroopNo,
                               int32_t anchorSide,
                               float anchorEdgeX) {
    const int32_t prevTroop = g_activeTroopOverride;
    const int32_t prevSide  = g_anchorSideOverride;
    const float   prevEdge  = g_anchorEdgeXOverride;

    g_activeTroopOverride = activeTroopNo;
    g_anchorSideOverride  = anchorSide;
    g_anchorEdgeXOverride = anchorEdgeX;

    HookShowItemTooltip(win, &item, &pos, gridType, slotNo, pricePercent);

    g_activeTroopOverride = prevTroop;
    g_anchorSideOverride  = prevSide;
    g_anchorEdgeXOverride = prevEdge;
}

} // namespace wse2inv
