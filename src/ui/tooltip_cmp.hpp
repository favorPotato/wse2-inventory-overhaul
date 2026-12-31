#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/common.hpp"
#include "ui/compare_logic.hpp"

namespace wse2inv {

// Context provided by the active list window for hovered item tooltip enrichment.
struct HoverTooltipContext {
    bool     active                 = false;
    bool     isFromEquipmentSlot    = false;
    int32_t  centerTroopNo          = 0;
    int32_t  selectedWeaponSlot     = -1;
    int32_t  hoveredQuantity        = 1;
    float    hoveredUnitWeight      = 0.0f;
    bool     isUnitConsumable       = false;
    int32_t  hoveredMaxAmmo         = 0;
    int32_t  hoveredUnitPrice       = -1;
    bool        hasReturnReclaimPrice  = false;
    bool        isReturnPrice          = false; // true = ui_return_price, false = ui_reclaim_price
    int32_t     returnReclaimPrice     = 0;
    bool        hasExtraModTooltip     = false;
    std::string extraModTooltipText;
    uint32_t    extraModTooltipColor   = 0;
};

void SetHoverTooltipContext(const HoverTooltipContext& ctx);
void ClearHoverTooltipContext();

// Builds an ItemCompareSpec from a live engine MbItem (applying modifier bonuses).
ItemCompareSpec BuildLiveItemCompareSpec(const MbItem& item);

// Installs mbInventoryWindow::showItemTooltip (0x10b570) comparison hook.
bool InstallTooltipCompareHook();

// Clears the global single-instance native tooltip (rglWindowManager::setTooltipMesh(nullptr, true)).
void ClearNativeTooltip();

// Raises m_tooltipFrameMesh vertex alpha and darkens backdrop color to eliminate bleed-through.
void ApplyOpaqueTooltipBackdrop();

// Restores native tooltip frame vertices/colors when leaving the list inventory window.
void RestoreNativeTooltipStyle();

// Invokes enhanced showItemTooltip using the verified native ABI:
// gridType: 0=player bag, 1=other/merchant bag, 2=player equip, 3=other equip, -1=base price*percent.
// activeTroopNo: when >= 0, transiently switches requirement checks to that troop.
// anchorSide: -1=place right edge at anchorEdgeX, +1=place left edge at anchorEdgeX,
//              0=auto cursor-proximity (left of cursor when x>=0.50, right otherwise).
void InvokeEnhancedItemTooltip(MbInventoryWindow* win,
                               const MbItem& item,
                               const RglVector2& pos,
                               int32_t gridType,
                               int32_t slotNo,
                               int32_t pricePercent = 100,
                               int32_t activeTroopNo = -1,
                               int32_t anchorSide = 0,
                               float anchorEdgeX = 0.0f);

// Trims trailing whitespace and adds readable CJK/ASCII boundary spacing.
std::string NormalizeTooltipText(std::string s);

// Helper to append a single tooltip line respecting the 80-line hard cap.
void AppendNativeTooltipLine(const char* text, float scale, uint32_t argbColor, bool centered = true);

// Renders an immediate (0ms) dark-walnut/gold single-line tooltip positioned near cursorPos.
void ShowSingleLineStyledTooltip(const char* text, const RglVector2& cursorPos, uint32_t argbColor = 0U);

// Renders an immediate (0ms) dark-walnut/gold multi-line tooltip with multiple sections
// separated by visual spacer lines (lines inside each section split on '\n' or '^').
void ShowMultiLineStyledTooltip(const std::vector<std::string>& sections,
                                const RglVector2& cursorPos);
void ShowMultiLineStyledTooltip(const std::string& section1,
                                const std::string& section2,
                                const RglVector2& cursorPos);

} // namespace wse2inv
