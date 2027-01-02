#pragma once

#include <cstdint>

namespace wse2inv::list_ui {

// ===========================================================================
// Layout Geometry, Z-Layers, Palette & Shared Tables
// ===========================================================================

inline constexpr int32_t kViewportRows       = 8;
inline constexpr int32_t kNumCategories      = 5;
inline constexpr int32_t kNumStatCells       = 10;
inline constexpr int32_t kMaxHelpLines       = 15;
inline constexpr int32_t kMaxHelpDividers    = 3;
inline constexpr int32_t kDropdownMaxVisible = 15;

inline constexpr float kRarityBorderH        = 0.0028f;
inline constexpr float kDropRowStep          = 0.032f;
inline constexpr float kDropRowH             = 0.030f;
inline constexpr float kDropTopPad           = 0.008f;
inline constexpr float kDropBotPad           = 0.010f;

// Fullscreen 3-column layout (33% / 31% / 33%, y=0.007..0.743)
inline constexpr float kWinTopY              = 0.743f;
inline constexpr float kWinBotY              = 0.007f;
inline constexpr float kWinH                 = kWinTopY - kWinBotY; // 0.736f

inline constexpr float kOuterPad             = 0.008f;
inline constexpr float kSidePaneW            = 0.330f;
inline constexpr float kPaneGap              = 0.007f;
inline constexpr float kLeftPaneX            = kOuterPad;                          // 0.008f
inline constexpr float kCenterX              = kLeftPaneX + kSidePaneW + kPaneGap; // 0.345f
inline constexpr float kCenterW              = 0.310f;
inline constexpr float kRightPaneX           = kCenterX + kCenterW + kPaneGap;     // 0.662f
inline constexpr float kCenterInnerPad       = 0.012f;

inline constexpr float kHeaderY              = 0.702f;
inline constexpr float kHeaderH              = 0.032f;
inline constexpr float kTabY                 = 0.672f;
inline constexpr float kTabH                 = 0.027f;
inline constexpr float kSearchY              = 0.644f;
inline constexpr float kSearchH              = 0.025f;
inline constexpr float kColHeadY             = 0.621f;
inline constexpr float kColHeadH             = 0.020f;
inline constexpr float kListTopY             = 0.619f;
inline constexpr float kListBotY             = 0.049f;
inline constexpr float kListH                = kListTopY - kListBotY; // 0.570f
inline constexpr float kRowStep              = kListH / static_cast<float>(kViewportRows); // 0.07125f
inline constexpr float kRowH                 = 0.0694f;
inline constexpr float kThumbH               = 0.0650f;
inline constexpr float kFooterY              = 0.015f;
inline constexpr float kFooterH              = 0.031f;

inline constexpr float kDrawerH              = 0.044f;
inline constexpr float kDrawerPadX           = 0.006f;
inline constexpr float kDrawerGap            = 0.004f;
inline constexpr float kDrawerStepBtnW       = 0.022f;
inline constexpr float kDrawerStepBtnH       = 0.024f;
inline constexpr float kDrawerSliderW        = 0.094f;
inline constexpr float kDrawerSliderH        = 0.024f;
inline constexpr float kDrawerNumW           = 0.048f;
inline constexpr float kDrawerCtrlH          = 0.026f;
inline constexpr float kIncomingGapH         = 0.016f;
inline constexpr float kDragDeadzonePx       = 6.0f;
inline constexpr float kDragGhostH           = 0.068f;

// Center paperdoll layout (trade vs non-trade vertical allocation)
inline constexpr float kPaperTopY            = 0.692f;
inline constexpr float kActionBtnHTrade      = 0.039f;
inline constexpr float kActionBtnHNormal     = 0.041f;
inline constexpr float kTradeBarY            = 0.060f;
inline constexpr float kTradeBarH            = 0.031f;
inline constexpr float kStatBandYTrade       = 0.100f;
inline constexpr float kStatBandYNormal      = 0.066f;
inline constexpr float kEquipSlotHTrade      = 0.095f;
inline constexpr float kEquipSlotHNormal     = 0.099f;
inline constexpr float kPaperBotYTrade       = 0.205f;
inline constexpr float kPaperBotYNormal      = 0.175f;

inline constexpr float kArmorStatIconH       = 0.0180f;
inline constexpr float kSkillStatIconH       = 0.0155f;

// Positive zOffset layers (UI ortho camera at Z=+400 looking toward -Z; larger Z is closer)
inline constexpr float kZLockBadge           = 4.0f;
inline constexpr float kZThumbIcon           = 8.0f;
inline constexpr float kZEdgeScrollbar       = 10.0f;
inline constexpr float kZEquipSlot           = 45.0f;
inline constexpr float kZCharPreview         = 50.0f;
inline constexpr float kZEquipOverlay        = 55.0f;
inline constexpr float kZDrawerBg            = 20.0f;
inline constexpr float kZDrawerChild         = 22.0f;
inline constexpr float kZDropBg              = 24.0f;
inline constexpr float kZDropChild           = 26.0f;
inline constexpr float kZHelpBg              = 28.0f;
inline constexpr float kZHelpChild           = 30.0f;
inline constexpr float kZDragHighlight       = 65.0f;
inline constexpr float kZToastBg             = 70.0f;
inline constexpr float kZToastChild          = 71.0f;
inline constexpr float kZDragGhost           = 75.0f;

// Warm medieval parchment & dark walnut palette
inline constexpr uint32_t kColorInkDark           = 0xFF23160CU;
inline constexpr uint32_t kColorInkSubtle         = 0xFF42301EU;
inline constexpr uint32_t kColorColHdrIdle        = 0xFF543E29U;
inline constexpr uint32_t kColorInkMuted          = 0xFF634C36U;
inline constexpr uint32_t kColorInkLight          = 0xFFF3DFB5U;
inline constexpr uint32_t kColorLockedDot         = 0xFF9A6B1EU;
inline constexpr uint32_t kColorBtnInk            = 0xFF26170BU;
inline constexpr uint32_t kColorBtnDisabledInk    = 0x886A543AU;
inline constexpr uint32_t kColorBtnDisabledText   = 0xFF6A543AU;
inline constexpr uint32_t kColorDoneInk           = 0xFF1F1207U;
inline constexpr uint32_t kColorCancelInk         = 0xFFFFF2E8U;
inline constexpr uint32_t kColorStatInk           = 0xFF23160CU;
inline constexpr uint32_t kColorBrightRed         = 0xFFB82018U;
inline constexpr uint32_t kColorPayCrimson        = 0xFF9E1F18U;
inline constexpr uint32_t kColorRecvForest        = 0xFF1F6B28U;
inline constexpr uint32_t kColorDisabledGray      = 0xFF8A7A68U;

// Bevel button tint colors (multiplied against neutral white/gray kSkinBevelButton9Slice)
inline constexpr uint32_t kTintTabActive          = 0xFF4B3119U;
inline constexpr uint32_t kTintTabActiveHover     = 0xFF5E3F22U;
inline constexpr uint32_t kTintTabInactive        = 0xFFCBB38AU;
inline constexpr uint32_t kTintTabHover           = 0xFFDCC69FU;
inline constexpr uint32_t kTintTabDown            = 0xFFB49667U;
inline constexpr uint32_t kTintBtnWarm            = 0xFFD4BC92U;
inline constexpr uint32_t kTintBtnWarmHover       = 0xFFE2CCA5U;
inline constexpr uint32_t kTintBtnWarmDown        = 0xFFC0A474U;
inline constexpr uint32_t kTintDropBtnOpen        = 0xFFE3C892U;
inline constexpr uint32_t kTintDropBtnOpenHover   = 0xFFECD5A6U;
inline constexpr uint32_t kTintBtnDisabled        = 0x99B9A582U;
inline constexpr uint32_t kTintHelpActive         = 0xFF4B3119U;
inline constexpr uint32_t kTintHelpActiveHover    = 0xFF5E3F22U;
inline constexpr uint32_t kColorHelpBadgeFill     = 0xFFB83022U;
inline constexpr uint32_t kColorHelpBadgeBorder   = 0xFFF4DCB0U;
inline constexpr uint32_t kTintCancelRed          = 0xFF84241DU;
inline constexpr uint32_t kTintCancelHover        = 0xFF9C2E25U;
inline constexpr uint32_t kTintCancelDown         = 0xFF661A14U;
inline constexpr uint32_t kTintDoneGold           = 0xFFC89B54U;
inline constexpr uint32_t kTintDoneHover          = 0xFFD9AE66U;
inline constexpr uint32_t kTintDoneDown           = 0xFFA87D3AU;

// Surface glazes, headers, footers, scrollbars & popups
inline constexpr uint32_t kColorRowEvenGlaze      = 0x16916C3FU;
inline constexpr uint32_t kColorRowOddGlaze       = 0x00000000U;
inline constexpr uint32_t kColorRowHover          = 0x46B88434U;
inline constexpr uint32_t kColorRowSelected       = 0x52AD782CU;
inline constexpr uint32_t kColorRowDivider        = 0x48694A29U;
inline constexpr uint32_t kColorIncomingRowBg     = 0x26C89232U;
inline constexpr uint32_t kColorIncomingAccentBar = 0xFFD9A441U;
inline constexpr uint32_t kColorIncomingDivDark   = 0xB83D2614U;
inline constexpr uint32_t kColorIncomingDivGold   = 0xCCD8A64AU;
inline constexpr uint32_t kColorDrawerNumBg       = 0xFF14100CU;
inline constexpr uint32_t kColorDrawerNumBorder   = 0xFFC89B48U;
inline constexpr uint32_t kColorDrawerNumText     = 0xFFF7D56AU;
inline constexpr uint32_t kColorHeaderStrip       = 0x2472522EU;
inline constexpr uint32_t kColorHeaderHover       = 0x1E72522EU;
inline constexpr uint32_t kColorHeaderDown        = 0x3072522EU;
inline constexpr uint32_t kColorHeaderDivider     = 0x735C3E21U;
inline constexpr uint32_t kColorGoldHeaderInk     = 0xFF4A3114U;
inline constexpr uint32_t kColorRowArrowIdle      = 0xFF5C4126U;
inline constexpr uint32_t kColorRowArrowHover     = 0xFF23160CU;
inline constexpr uint32_t kColorRowArrowDown      = 0xFF140B04U;
inline constexpr uint32_t kColorLockWellHighlight = 0x52F5E2BEU;
inline constexpr uint32_t kColorLockWellIdle      = 0x78362212U;
inline constexpr uint32_t kColorLockWellHover     = 0xAA4D3219U;
inline constexpr uint32_t kColorLockWellDown      = 0xCC2A190CU;
inline constexpr uint32_t kColorTradeBarBg        = 0xFFD8C299U;
inline constexpr uint32_t kColorTradeBarBorder    = 0xFF593B20U;
inline constexpr uint32_t kColorTradeBarWarnBg    = 0xFFE5B4ACU;
inline constexpr uint32_t kColorTradeBarWarnBrd   = 0xFF9E1F18U;
inline constexpr uint32_t kColorFooterBg          = 0xFFCCB48BU;
inline constexpr uint32_t kColorFooterBorder      = 0xFF593B20U;
inline constexpr uint32_t kColorFooterInk         = 0xFF24160AU;
inline constexpr uint32_t kColorFooterEmptyBg     = 0x6BCCB48BU;
inline constexpr uint32_t kColorFooterEmptyBorder = 0x73593B20U;
inline constexpr uint32_t kColorFooterOverInk     = 0xFF9E221BU;
inline constexpr uint32_t kColorPaneBorder        = 0xFF4A331EU;
inline constexpr uint32_t kColorInputBg           = 0xEAE8D9BCU;
inline constexpr uint32_t kColorInputBorder       = 0xF06B4B2BU;
inline constexpr uint32_t kColorPlaceholder       = 0xFF8C765BU;
inline constexpr uint32_t kColorScrollTrack          = 0xE6181009U;
inline constexpr uint32_t kColorScrollThumb          = 0xE8D8AE54U;
inline constexpr uint32_t kColorScrollThumbHover     = 0xFFF7D67EU;
inline constexpr uint32_t kColorDropScrollTrack      = 0x00000000U;
inline constexpr uint32_t kColorDropScrollThumb      = 0x78C89B4EU;
inline constexpr uint32_t kColorDropScrollThumbHover = 0xFFF5D27CU;
inline constexpr uint32_t kColorEquipSelect       = 0xFFEFC463U;
inline constexpr uint32_t kColorEquipEmptyBrd     = 0xFF6B4E30U;
inline constexpr uint32_t kColorDragTargetIdle    = 0xAAECB84CU;
inline constexpr uint32_t kColorDragTargetHot     = 0xFFFFD868U;
inline constexpr uint32_t kColorPopupBg           = 0xFF1E150EU;
inline constexpr uint32_t kColorPopupBorder       = 0xFF8C6940U;
inline constexpr uint32_t kColorPopupOutline      = 0xFF160E07U;
inline constexpr uint32_t kColorDropRowIdle       = 0x00000000U;
inline constexpr uint32_t kColorDropRowHover      = 0x42A88248U;
inline constexpr uint32_t kColorDropRowActive     = 0xFF56381CU;
inline constexpr uint32_t kColorDropRowActiveHov  = 0xFF6B4724U;
inline constexpr uint32_t kColorDropText          = 0xFFEEDDC0U;
inline constexpr uint32_t kColorHelpTitle         = 0xFFF3D68BU;
inline constexpr uint32_t kColorHelpDivider       = 0x6CA47E4EU;
inline constexpr uint32_t kColorHelpBody          = 0xFFE6D5B4U;
inline constexpr uint32_t kColorStatPanelBg       = 0xD8E8D8B6U;
inline constexpr uint32_t kColorStatPanelBorder   = 0xFF5E3F22U;
inline constexpr uint32_t kColorStatDivider       = 0x58624222U;

// 7-tier modifier border colors (crisp opaque tones over kSkinSlotWell)
inline constexpr uint32_t kColorTierBroken        = 0xFF2E3036U;
inline constexpr uint32_t kColorTierWorn          = 0xFFAEB4BDU;
inline constexpr uint32_t kColorTierPlain         = 0xFF7A6040U;
inline constexpr uint32_t kColorTierGood          = 0xFF438C46U;
inline constexpr uint32_t kColorTierFine          = 0xFF3A72B0U;
inline constexpr uint32_t kColorTierRare          = 0xFF8C4CA8U;
inline constexpr uint32_t kColorTierMasterwork    = 0xFFE4B028U;

// Matches vanilla mbInventoryWindow::updateSlot submesh slot mapping (skips 0=well, 5=hover, 6=text, 8=border).
inline constexpr int32_t kEquipItemMeshSlots[6] = {1, 2, 3, 4, 7, 9};

inline constexpr const char* kCatKeys[kNumCategories] = {
    "ui_inv_cat_all", "ui_inv_cat_weapons", "ui_inv_cat_armor", "ui_inv_cat_mounts", "ui_inv_cat_misc"
};
inline constexpr const char* kCatFallbacks[kNumCategories] = {
    "All", "Weapons", "Armor", "Mounts", "Misc"
};

inline constexpr float kStatTopRowFracs[4] = {0.235f, 0.235f, 0.235f, 0.295f};
inline constexpr float kStatBotRowFracs[6] = {0.180f, 0.180f, 0.160f, 0.160f, 0.160f, 0.160f};

struct HelpEntryDef {
    const char* key;
    const char* fallback;
    bool        isHeader;
};

inline constexpr HelpEntryDef kQueueHelpEntries[4] = {
    {"ui_inv_help_queue_section",      "Queue Sorting",                              true},
    {"ui_inv_help_ordered_drag",       "Drag item - Reorder or insert at position",  false},
    {"ui_inv_help_ordered_keys",       "Up / Down - Move selected item",             false},
    {"ui_inv_help_ordered_keys_shift", "Shift + Up / Down - Move to top or bottom",  false},
};

inline constexpr HelpEntryDef kBattleHelpEntries[3] = {
    {"ui_inv_help_battle_rules",  "Battle Rules",                                                            true},
    {"ui_inv_help_battle_lock",   "Cannot switch companion or mount during battle",                          false},
    {"ui_inv_help_battle_revert", "Battle baggage changes apply to this battle only and revert afterward",   false},
};

} // namespace wse2inv::list_ui
