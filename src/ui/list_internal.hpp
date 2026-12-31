#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/common.hpp"
#include "core/storage_adapter.hpp"
#include "ui/rgl_utils.hpp"
#include "ui/atlas_dx9.hpp"
#include "ui/session_model.hpp"
#include "ui/trade_ledger.hpp"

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

// Fullscreen 3-column prototype layout (33% / 31% / 33%, y=0.007..0.743)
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
inline constexpr float kZDragGhost           = 75.0f;

// Warm medieval parchment & dark walnut prototype palette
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

// Prototype surface glazes, headers, footers, scrollbars & popups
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

// ===========================================================================
// Internal Heap-Allocated UI Session State (0 Stack Bloat -> 0 __chkstk)
// ===========================================================================

struct SlimScrollbar {
    RglWidget* track            = nullptr;
    RglWidget* thumb            = nullptr;
    float      x                = 0.0f;
    float      y                = 0.0f;
    float      w                = 0.0046f;
    float      h                = 0.0f;
    float      hitX             = 0.0f;
    float      hitW             = 0.0f;
    float      thumbY           = 0.0f;
    float      thumbH           = 0.0f;
    float      lastTrackH       = -1.0f;
    float      lastThumbH       = -1.0f;
    bool       visible          = false;
    bool       dragging         = false;
    bool       useOverlayBucket = false;
    uint32_t   lastThumbColor   = 0U;
    float      dragGrabOffsetY  = 0.0f;

    void reset() {
        *this = SlimScrollbar{};
    }
};

struct RowWidgetSlot {
    RglSimpleButtonWidget* hitBtn        = nullptr;
    RglWidget*             dividerLine   = nullptr;
    RglWidget*             incomingBar   = nullptr;
    RglWidget*             thumbBg       = nullptr;
    RglWidget*             thumbIcon     = nullptr;
    RglWidget*             nameText      = nullptr;
    RglWidget*             qtyText       = nullptr;
    RglWidget*             priceText     = nullptr;
    RglWidget*             weightText    = nullptr;
    RglSimpleButtonWidget* arrowBtn      = nullptr;
    RglSimpleButtonWidget* lockBtn       = nullptr;
    float                  x = 0, y = 0, w = 0, h = 0;
    float                  thumbW = 0, thumbH = 0;
    float                  nameW = 0;
    float                  arrowW = 0, arrowH = 0;
    float                  lockW = 0, lockH = 0;
    bool                   boundValid    = false;
    bool                   boundLocked   = false;
    bool                   boundSelected = false;
    bool                   boundIncoming = false;
    ModifierTier           boundTier     = ModifierTier::Plain;
    uint64_t               boundKey64    = 0;
    int32_t                boundSlotIdx  = -1;
};

struct BatchDrawerWidgets {
    RglWidget*             bgPanel             = nullptr;
    RglSimpleButtonWidget* minusBtn            = nullptr;
    RglSliderWidget*       slider              = nullptr;
    RglSimpleButtonWidget* plusBtn             = nullptr;
    RglTextBoxWidget*      numBox              = nullptr;
    RglSimpleButtonWidget* confirmBtn          = nullptr;
    bool                   visible             = false;
    bool                   prevNumFocus        = false;
    bool                   lmbDownInside       = false;
    uint64_t               targetKey64         = 0;
    bool                   targetIsIncoming    = false;
    int32_t                targetSlotIdx       = -1;
    int32_t                insertBeforeSlotIdx = -1;
    int32_t                curQty              = 1;
    int32_t                maxQty              = 1;
    int32_t                wheelAccum          = 0;
    float                  x = 0.0f, y = 0.0f, w = 0.0f, h = kDrawerH;
};

struct PaneColumnGeom {
    float contentX    = 0.0f;
    float contentW    = 0.0f;
    float arrowX      = 0.0f;
    float arrowW      = 0.0f;
    float hoverMinX   = 0.0f;
    float hoverMaxX   = 0.0f;
    float thumbX      = 0.0f;
    float thumbW      = 0.0f;
    float thumbH      = kThumbH;
    float glazeOffX   = 0.0f;
    float glazeW      = 0.0f;
    float colTypeX    = 0.0f;
    float colTypeW    = 0.0f;
    float nameX       = 0.0f;
    float nameW       = 0.0f;
    float colItemX    = 0.0f;
    float colItemW    = 0.0f;
    float colQtyX     = 0.0f;
    float colQtyW     = 0.0f;
    float colPriceX   = 0.0f;
    float colPriceW   = 0.0f;
    float colWeightX  = 0.0f;
    float colWeightW  = 0.0f;
    float lockX       = 0.0f;
    float lockW       = 0.0f;
    float lockH       = 0.0f;
    float lockYOffset = 0.0f;
};

struct PaneState {
    bool                       isRightPane           = false;
    bool                       orderedSlotMode       = false;
    int32_t                    troopNo               = -1;
    float                      paneX                 = 0.0f;
    float                      paneW                 = kSidePaneW;
    float                      innerX                = 0.0f;
    float                      innerW                = 0.314f;
    float                      tabW                  = 0.060f;
    float                      tabH                  = kTabH;
    float                      sbW                   = 0.0046f;
    float                      sbX                   = 0.0f;
    float                      titleX                = 0.0f;
    float                      titleMaxW             = 0.130f;
    float                      goldRight             = 0.0f;
    float                      goldMaxW              = 0.168f;
    float                      searchInputStartX     = 0.0f;
    float                      footerCapW            = 0.0f;
    float                      footerWtW             = 0.0f;
    PaneColumnGeom             colGeom{};
    bool                       batchBtnEnabled       = true;
    int32_t                    lastFooterState       = -1;
    bool                       subControlLmbDown     = false;
    int32_t                    catItemTotals[kNumCategories]{};

    UiCategory                 category              = UiCategory::All;
    UiSortKey                  sortKey               = UiSortKey::Type;
    bool                       sortAsc               = true;
    std::string                searchText;
    bool                       prevSearchFocus       = false;
    int32_t                    scrollTop             = 0;
    int32_t                    wheelAccum            = 0;
    int32_t                    hoveredRowIdx         = -1;
    uint64_t                   selectedKey64         = 0;
    bool                       selectedIsIncoming    = false;
    int32_t                    selectedSlotIdx       = -1;
    bool                       pendingScrollToBottom = false;

    std::vector<VisualItemRow> allRows;
    std::vector<VisualItemRow> filteredRows;

    RglWidget*                 titleText       = nullptr;
    RglWidget*                 goldText        = nullptr;
    RglSimpleButtonWidget*     batchBtn        = nullptr;
    RglSimpleButtonWidget*     catBtns[kNumCategories]{};
    RglTextBoxWidget*          searchBox       = nullptr;
    RglWidget*                 searchHint      = nullptr;
    RglSimpleButtonWidget*     searchClearBtn  = nullptr;
    RglSimpleButtonWidget*     colTypeBtn      = nullptr;
    RglSimpleButtonWidget*     colItemBtn      = nullptr;
    RglSimpleButtonWidget*     colQtyBtn       = nullptr;
    RglSimpleButtonWidget*     colPriceBtn     = nullptr;
    RglSimpleButtonWidget*     colWeightBtn    = nullptr;
    RglWidget*                 incomingDivider = nullptr;
    SlimScrollbar              vScrollbar{};
    RglWidget*                 emptyText       = nullptr;
    RglWidget*                 footerBg        = nullptr;
    RglWidget*                 footerCapText   = nullptr;
    RglWidget*                 footerMidText   = nullptr;
    RglWidget*                 footerWtText    = nullptr;
    RowWidgetSlot              rows[kViewportRows]{};
    BatchDrawerWidgets         drawer{};
};

struct CompanionEntry {
    int32_t     troopNo       = -1;
    int32_t     level         = 1;
    bool        modRestricted = false;
    std::string name;
};

struct ListWindowState {
    bool               windowOpen              = false;
    bool               uiBuilt                 = false;
    bool               isBattleMode            = false;
    bool               wasEquipOtherMode       = false;
    int32_t            originalMode            = 0;
    int32_t            originalOtherTroopNo    = -1;
    int32_t            centerTroopNo           = 0;
    int32_t            selectedEquipSlot       = -1; // 0..8 selected non-empty slot (0..3 acts as weapon compare anchor)
    bool               dropdownOpen            = false;
    int32_t            dropdownScroll          = 0;
    int32_t            dropdownWheelAccum      = 0;
    bool               helpOpen                = false;
    int32_t            lastHelpBtnVisual       = -1;
    int32_t            leftFooterHintKind      = 0;
    int32_t            lastDropBtnState        = -1;
    bool               doneBtnEnabled          = true;
    int32_t            lastPaymentBarState     = -1;
    int32_t            equipLmbDownSlot        = -1;
    bool               anySearchFocusedThisFrame = false;
    bool               dirtyRefresh            = false;
    bool               hadHoveredItem          = false;
    uint32_t           lastLeftTitleGen        = 0;
    bool               leftOrderedSlots        = false;
    uint32_t           lastLeftOrderedGen      = 0;
    bool               hadItemTooltip          = false;
    bool               charDragging            = false;
    bool               charDragRotated         = false;
    float              charDragStartX          = 0.0f;
    int32_t            prevScreenW             = 0;
    int32_t            prevScreenH             = 0;
    float              prevAspectComp          = 0.0f;
    RglMesh*           lastScaledCharMesh      = nullptr;
    std::vector<RglWidget*> customRootChildren;

    // Computed center paperdoll geometry (mode-aware & responsive to aspectComp)
    float              equipSlotW              = 0.072f;
    float              equipSlotH              = kEquipSlotHNormal;
    float              statBandY               = kStatBandYNormal;
    float              statBandH               = kEquipSlotHNormal;
    float              alcoveX                 = 0.435f;
    float              alcoveY                 = kPaperBotYNormal;
    float              alcoveW                 = 0.130f;
    float              alcoveH                 = kPaperTopY - kPaperBotYNormal;
    float              dropX                   = 0.357f;
    float              dropY                   = 0.391f;
    float              dropW                   = 0.286f;
    float              dropH                   = 0.297f;
    float              dropSbW                 = 0.0042f;
    float              lastDropBgH             = -1.0f;
    float              lastDropItemW           = -1.0f;
    float              helpX                   = 0.670f;
    float              helpY                   = 0.376f;
    float              helpW                   = 0.314f;
    float              helpH                   = 0.312f;

    bool               dragPending             = false;
    bool               customDragging          = false;
    bool               dragCancelledWhileHeld  = false;
    bool               dragFromRightPane       = false;
    bool               dragFromEquipSlot       = false;
    bool               dragIsIncoming          = false;
    int32_t            dragSourceSlotIdx       = -1;
    int32_t            dragEquipSlot           = -1;
    int32_t            dragOwnerTroopNo        = 0;
    uint64_t           dragExactKey64          = 0;
    MbItem             dragItem{-1, 0};
    RglVector2         dragStartPos{0.0f, 0.0f};
    float              dragAutoScrollAccum     = 0.0f;

    PaneState          leftPane{};
    PaneState          rightPane{};

    ItemLockSet            lockSet;
    TradeSessionLedger     tradeLedger;
    SlotUndoRecorder       slotUndo;
    SessionIncomingTracker incomingTracker;

    std::unordered_map<int32_t, wse2inv::StorageSnapshot> snapshots;
    std::vector<CompanionEntry>                           companions;

    // Center & Chrome Native RGL Widgets
    RglWidget*             charAlcove       = nullptr;
    RglSimpleButtonWidget* prevCharBtn      = nullptr;
    RglSimpleButtonWidget* charDropBtn      = nullptr;
    RglSimpleButtonWidget* nextCharBtn      = nullptr;
    RglWidget*             equipBorderFrames[9]{};
    RglWidget*             equipSelectFrame = nullptr;

    // Scrollable companion dropdown overlay
    RglWidget*             dropBg           = nullptr;
    RglSimpleButtonWidget* dropItems[kDropdownMaxVisible]{};
    SlimScrollbar          dropScrollbar{};

    // 2-row 10-stat/skill panel beside horse slot 8
    RglWidget*             statIcons[kNumStatCells]{};
    RglWidget*             statTexts[kNumStatCells]{};
    float                  statInnerX       = 0.0f;
    float                  statInnerW       = 0.0f;
    float                  statTopRowY      = 0.0f;
    float                  statTopRowH      = 0.0f;
    float                  statBotRowY      = 0.0f;
    float                  statBotRowH      = 0.0f;
    float                  statCellX[kNumStatCells]{};
    float                  statCellY[kNumStatCells]{};
    float                  statCellW[kNumStatCells]{};
    float                  statCellH[kNumStatCells]{};
    int32_t                lastStatTroopNo  = -1;
    std::string            lastStatText[kNumStatCells];
    std::string            statTips[kNumStatCells];
    uint32_t               lastStatColor[kNumStatCells]{};
    int32_t                lastNavBtnsState = -1;

    // Corner ? help button & popover
    RglSimpleButtonWidget* helpBtn          = nullptr;
    RglWidget*             helpBadge        = nullptr;
    RglWidget*             helpBg           = nullptr;
    RglWidget*             helpDividers[kMaxHelpDividers]{};
    RglWidget*             helpLines[kMaxHelpLines]{};

    // Bottom net trade payment strip + 3 beveled buttons
    RglWidget*             paymentBg        = nullptr;
    RglWidget*             paymentText      = nullptr;
    RglSimpleButtonWidget* cancelBtn        = nullptr;
    RglSimpleButtonWidget* resetBtn         = nullptr;
    RglSimpleButtonWidget* doneBtn          = nullptr;

    // Top-layer drag ghost item icon & valid drop target warm-gold border highlights
    RglWidget*             dragGhostIcon    = nullptr;
    RglWidget*             dragPaneHiLeft   = nullptr;
    RglWidget*             dragPaneHiRight  = nullptr;
    RglWidget*             dragInsertBar    = nullptr;
    RglWidget*             dragEquipHiFrames[9]{};

    // Mod script caches (-2 = uncached, -1 = missing, >=0 = valid)
    int32_t                scriptCanSwitch     = -2;
    int32_t                scriptStatusBar     = -2;
    int32_t                scriptWindowClosed  = -2;
    int32_t                scriptItemTooltip   = -2;

    uint32_t               paneDataGeneration  = 0;
    struct ItemExtraTooltipCache {
        bool        valid      = false;
        uint32_t    gen        = 0;
        bool        isLeft     = false;
        int32_t     troopNo    = -1;
        int32_t     scriptSlot = -1;
        uint64_t    exactKey64 = 0;
        int32_t     rank       = 0;
        bool        hasExtra   = false;
        uint32_t    colorArgb  = 0;
        std::string text;
    } itemTooltipCache{};

    void clearWidgetsOnly();
    void clearSessionBuffers();
};

// ===========================================================================
// Singleton & Private Hook-Bridge Accessors (defined in list_window.cpp)
// ===========================================================================

ListWindowState& Ui();
ListWindowState* TryGetUi();

void EnterTradeSlotUndoScope();
void LeaveTradeSlotUndoScope();
void RestoreOriginalMbSlot(void* slotsObj, int32_t slotNo, int64_t origVal);

struct ScopedTradeSlotUndoGate {
    ScopedTradeSlotUndoGate() { EnterTradeSlotUndoScope(); }
    ~ScopedTradeSlotUndoGate() { LeaveTradeSlotUndoScope(); }
    ScopedTradeSlotUndoGate(const ScopedTradeSlotUndoGate&) = delete;
    ScopedTradeSlotUndoGate& operator=(const ScopedTradeSlotUndoGate&) = delete;
};

// ===========================================================================
// list_text_mesh.cpp — UTF-8/CJK Text, Safe Text Mesh & 3D Mesh Binding
// ===========================================================================

std::string TrimSpaces(std::string s);
bool        EndsWithCjkIdeograph(const std::string& s);
bool        IsCjkUi();
bool        UsesSpaceBeforeColon();
std::string PadTrailingCjk(std::string s);
std::string NormalizeFooterColon(const std::string& raw);
std::string GetTroopDisplayName(const MbTroop* troop);
float       MeasureTextWidth(const std::string& text, const RglVector2& textSize);
std::string TruncateSingleLineWithEllipsis(const std::string& text, float maxWidth, const RglVector2& textSize);
std::string WrapTextTwoLinesWithEllipsis(const std::string& text, float maxWidth, const RglVector2& textSize, bool& outTwoLines);
uint32_t    GetModifierTierBorderColor(ModifierTier tier);
float       QueryModifierPriceFactor(uint8_t imod);

void  SetWidgetTextSafe(RglWidget* wgt, const std::string& text);
void  FitSingleLineTextToWidget(RglWidget* wgt, const std::string& text,
                                float maxWidth, float baseFontH, float minScale, float aspect);
bool  GetWidgetTextInkBounds(RglWidget* wgt, RglVector4& outMin, RglVector4& outMax);
void  TranslateAndUpdateMesh(RglMesh* mesh, float dx, float dy, float dz = 0.0f);
void  TranslateWidgetTextMesh(RglWidget* wgt, float dx, float dy);
void  CenterWidgetTextInk(RglWidget* wgt, bool centerX, bool centerY);
void  AlignWidgetTextInkLeft(RglWidget* wgt, float targetLeftX, bool centerY);
void  AlignWidgetTextInkRight(RglWidget* wgt, float targetRightX, bool centerY);
float CalcSingleLineTextY(float widgetH, float fontH);
float CalcTwoLineTextY(float widgetH, float fontH);

void ScaleMeshVerticesXY(RglMesh* mesh, float scaleX, float scaleY);
void ClipTexturedQuadMeshToRect(RglMesh* mesh, float clipMinX, float clipMinY,
                                float clipMaxX, float clipMaxY);
void BindItemThumbnailToWidget(RglWidget* iconWidget, const MbItem& item, int32_t ownerTroopNo,
                               float boxW, float boxH, float aspectComp);
void BindEquipmentSlotVisual(RglWidget* ew, RglWidget* borderFrame, const MbItem& eq, int32_t ownerTroopNo,
                             float slotW, float slotH, float aspectComp);

// ===========================================================================
// list_widgets.cpp — RGL Widget Factories, Native Dialogs & SlimScrollbar
// ===========================================================================

float   GetStatCellIconH(int32_t idx);
bool    IsPointInRect(const RglVector2& p, float x, float y, float w, float h);
bool    IsCursorOverHelp(const ListWindowState& st, const RglVector2& cursor);
int32_t GetDropdownMaxVisible(const ListWindowState& st);
void    SetWidgetTooltipSafe(RglWidget* wgt, const std::string& text);

RglWidget* CreateCleanText(RglContainerWidget* parent, const char* text,
                           float x, float y, float w, float h,
                           float fontH,
                           uint32_t colorArgb = kColorInkDark,
                           uint32_t textFlags = kTextFlagLeftAlign | kTextFlagSingleLine | kTextFlagVerticalCenter,
                           float padX = 0.0f);
RglSimpleButtonWidget* CreateFlatButton(RglContainerWidget* parent, const char* text,
                                        float x, float y, float w, float h,
                                        float fontH,
                                        uint32_t normalFill,
                                        uint32_t hoverFill,
                                        uint32_t downFill,
                                        uint32_t borderArgb,
                                        uint32_t textColor = kColorInkDark,
                                        uint32_t textFlags = kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
RglSimpleButtonWidget* CreateInlineRowArrowButton(RglContainerWidget* parent,
                                                  float x, float y, float w, float h,
                                                  wse2_inv::assets::UiIcon icon,
                                                  float iconH,
                                                  uint32_t idleColor,
                                                  uint32_t hoverColor,
                                                  uint32_t downColor);
void ApplyLockBadgeVisual(RglSimpleButtonWidget* btn, float btnW, float btnH, bool locked);
RglSimpleButtonWidget* CreateBeveledButton(RglContainerWidget* parent, const char* text,
                                           float x, float y, float w, float h,
                                           float fontH,
                                           uint32_t normalTint,
                                           uint32_t hoverTint,
                                           uint32_t downTint,
                                           uint32_t textColor = kColorInkDark,
                                           uint32_t textFlags = kTextFlagCenterAlign | kTextFlagSingleLine | kTextFlagVerticalCenter);
void SetButtonIconOverlay(RglSimpleButtonWidget* btn, wse2_inv::assets::UiIcon icon,
                          float btnW, float btnH, float iconH, uint32_t argbColor,
                          float explicitX = -1.0f);
void SetSortButtonDirectionIcon(RglSimpleButtonWidget* btn, bool active, bool asc,
                                uint32_t iconColor,
                                float triH = 0.0100f, float explicitX = -1.0f);
void SetRowHitBtnMesh(RglSimpleButtonWidget* btn, int32_t slotIdx,
                      float glazeOffX, float glazeW, float h, uint32_t fillArgb);
void UpdateButtonSlotTintOrSolid(RglSimpleButtonWidget* btn, int32_t slotIdx, float w, float h, uint32_t fillArgb);
void ApplyButtonStateTints(RglSimpleButtonWidget* btn, uint32_t normalTint, uint32_t hoverTint, uint32_t downTint);
RglWidget* CreateIconWidget(RglContainerWidget* parent, wse2_inv::assets::UiIcon icon,
                            float x, float y, float w, float h, uint32_t argbColor);
RglWidget* CreateParchmentFramedPanel(RglContainerWidget* parent,
                                      float x, float y, float w, float h, float zOffset,
                                      bool isBackdrop, float frameBorderH = 0.011f,
                                      uint32_t parchmentTint = 0xFFFFFFFFU);
RglWidget* CreateDarkWoodPanel(RglContainerWidget* parent,
                               float x, float y, float w, float h, float zOffset);
RglWidget* CreateSolidBarWidget(RglContainerWidget* parent,
                                float x, float y, float w, float h, float zOffset,
                                uint32_t fillArgb, bool useOverlayBucket = false);
void RebuildSolidFramedBoxMeshes(RglWidget* wgt, float w, float h,
                                 uint32_t fillArgb, uint32_t borderArgb,
                                 float borderH = 0.0016f,
                                 uint32_t outerOutlineArgb = 0x00000000U,
                                 bool opaqueDepthWrite = false);
RglWidget* CreateSolidFramedBox(RglContainerWidget* parent,
                                float x, float y, float w, float h, float zOffset,
                                uint32_t fillArgb, uint32_t borderArgb,
                                float borderH = 0.0016f,
                                uint32_t outerOutlineArgb = 0x00000000U,
                                bool opaqueDepthWrite = false);
RglTextBoxWidget* CreateCleanTextBox(RglContainerWidget* parent, const char* initText,
                                     float x, float y, float w, float h,
                                     float fontH, float textPadX = 0.005f,
                                     bool numeric = false);
RglSliderWidget* CreateNativeSlider(RglContainerWidget* parent, float x, float y, float scale);

void ShowNativeMessageOkDialog(const std::string& bodyText);
void ShowNativeMerchantCantAffordDialog(MbInventoryWindow* win, const MbTroop* merchant, int32_t net);
void ShowNativeDiscardConfirmDialog(MbInventoryWindow* win, int32_t itemCount);

bool          IsCursorOnSlimScrollbar(const SlimScrollbar& sb, const RglVector2& cursor);
SlimScrollbar CreateSlimScrollbar(RglContainerWidget* parent,
                                  float x, float y, float w, float h, float zOffset,
                                  uint32_t trackColor, uint32_t thumbIdleColor,
                                  float hitX = 0.0f, float hitW = 0.0f,
                                  bool useOverlayBucket = false);
void SyncSlimScrollbar(SlimScrollbar& sb,
                       float x, float y, float w, float h,
                       int32_t scrollTop, int32_t visibleCount, int32_t totalCount,
                       bool forceHide,
                       uint32_t trackColor, uint32_t thumbIdleColor, uint32_t thumbHiColor,
                       const RglVector2& cursor);
bool ProcessSlimScrollbarInput(SlimScrollbar& sb,
                               const RglInputManager* input,
                               const RglVector2& cursor,
                               int32_t& scrollTop,
                               int32_t maxScroll,
                               uint32_t thumbIdleColor,
                               uint32_t thumbHiColor,
                               bool& outConsumedPointer,
                               bool allowInteract = true);

// ===========================================================================
// list_actions.cpp — Pricing, Transactions, Companions, Rollback & Locks
// ===========================================================================

int32_t QueryVanillaBuySellPrice(const MbItem& item, int32_t merchantTroopNo, bool isSelling,
                                 bool ignoreScripts, bool usePriceRate);
int32_t CalcFreshUnitPrice(MbInventoryWindow* win, const MbItem& item, bool isRightPane,
                           bool isUnitConsumable, int32_t maxAmmo);
bool    LeftContainerHasFiniteCapacity(const ListWindowState& st, MbInventoryWindow* win);
bool    IsRowTransferBlocked(const ListWindowState& st, const PaneState& srcPane,
                             const PaneState& dstPane, const VisualItemRow& row);
bool    CanPlayerAffordTrade(const ListWindowState& st, MbInventoryWindow* win);
int32_t CountDiscardPaneItems(const ListWindowState& st);

void NotifyModStatusBarRefresh(ListWindowState& st, int32_t mode);
void NotifyModWindowClosed(ListWindowState& st,
                           int32_t centerTroopNo,
                           int32_t originalMode,
                           bool committed,
                           int32_t leftTroopNo);
void RebuildCompanionList(ListWindowState& st);
void CaptureSessionSnapshots(ListWindowState& st);
void RollbackAllSessionChanges(ListWindowState& st, MbInventoryWindow* win);

int32_t TransferRowItems(ListWindowState& st, MbInventoryWindow* win,
                         PaneState& srcPane, PaneState& dstPane,
                         const VisualItemRow& row, int32_t requestedQty,
                         int32_t insertBeforeSlotIdx = -1);
bool EquipRowToCenterTroop(ListWindowState& st, MbInventoryWindow* win,
                           PaneState& srcPane, const VisualItemRow& row,
                           int32_t explicitSlot = -1);
bool UnequipCenterSlotToPane(ListWindowState& st, MbInventoryWindow* win,
                             int32_t equipSlot, PaneState& dstPane);
bool CanSwapWeaponSlots(const MbTroop* troop, int32_t slotA, int32_t slotB);
bool SwapCenterWeaponSlots(ListWindowState& st, MbInventoryWindow* win,
                           int32_t slotA, int32_t slotB);
void CloseBatchDrawer(PaneState& pane);
void RefreshBatchDrawerLimits(ListWindowState& st, MbInventoryWindow* win, PaneState& pane);
void OpenStackedBatchDrawer(ListWindowState& st, MbInventoryWindow* win,
                            PaneState& pane, const VisualItemRow& row,
                            int32_t insertBeforeSlotIdx = -1);

void HideDragVisuals(ListWindowState& st);
void CancelCustomDrag(ListWindowState& st);
void CloseInventoryWindowCleanly(ListWindowState& st, MbInventoryWindow* win, bool committed);
void CommitAndClose(ListWindowState& st, MbInventoryWindow* win);
void SwitchCenterTroop(ListWindowState& st, MbInventoryWindow* win, int32_t newTroopNo);
void AutoScrollDropdownToCurrent(ListWindowState& st);

std::string QuerySavegamePathAnsi(int32_t slotNo);
bool        AnsiPathFileExists(const std::string& ansiPath);
void        LoadLockSidecarFromPath(const std::string& locksPath, ItemLockSet& lockSet);
void        DeleteLockSidecarAtPath(const std::string& locksPath);
void        SaveOrDeleteLockSidecarAtPath(const std::string& locksPath, const ItemLockSet& lockSet);

// ===========================================================================
// list_build.cpp — One-Time RGL Widget Tree Construction
// ===========================================================================

void PositionInlineBatchDrawer(PaneState& pane, float dx, float dy, float dw);
void SyncDrawerSlider(BatchDrawerWidgets& d);
void SyncDrawerNumBoxAndSlider(BatchDrawerWidgets& d);
void HideVanillaChromeAndLabels(MbInventoryWindow* win);
void HideVanillaInventoryGrids(MbInventoryWindow* win);
void DestroyCustomListUiWidgets(ListWindowState& st, MbInventoryWindow* win);
void EnsureListUiConstructed(ListWindowState& st, MbInventoryWindow* win);

// ===========================================================================
// list_render_pane.cpp — Side-Pane Data Binding, Viewport & Footer Sync
// ===========================================================================

inline bool IsSameRowIdentity(const PaneState& pane,
                              const VisualItemRow& row,
                              uint64_t key64,
                              bool isIncoming,
                              int32_t slotIdx) {
    if (pane.orderedSlotMode && slotIdx >= 0) {
        return row.exactKey64 == key64 &&
               !row.sourceSlots.empty() && row.sourceSlots[0] == slotIdx;
    }
    return row.exactKey64 == key64 && row.isSessionIncoming == isIncoming;
}

PaneScrollMetrics    GetPaneScrollMetrics(const PaneState& pane);
const VisualItemRow* FindRowByKey(const PaneState& pane, uint64_t exactKey64, bool isIncoming, int32_t slotIdx = -1);
void ApplyRowHoverVisual(PaneState& pane, int32_t rowIdx, bool hovered);
void RebuildPaneRows(ListWindowState& st, PaneState& pane, MbInventoryWindow* win);
void UpdatePaneWidgets(ListWindowState& st, PaneState& pane, MbInventoryWindow* win);
void UpdatePaneHeaderTitlesAndGold(ListWindowState& st, MbInventoryWindow* win);

// ===========================================================================
// list_render.cpp — Center Paperdoll, Switcher, Stats & Equipment Sync
// ===========================================================================

void SetHelpPopoverVisible(ListWindowState& st, bool vis);
void PositionCenterCharacterPreview(ListWindowState& st, MbInventoryWindow* win);
void RefreshCenterCharacterImage(ListWindowState& st, MbInventoryWindow* win, int32_t troopNo);
void SyncEquipSelectHighlight(ListWindowState& st, MbInventoryWindow* win);
void UpdateCenterPaymentAndSwitcher(ListWindowState& st, MbInventoryWindow* win);
void UpdateEightStatIcons(ListWindowState& st, const MbItem* hoveredItem);
void RefreshEquipmentGridVisuals(ListWindowState& st, MbInventoryWindow* win);
void RefreshAllListUi(ListWindowState& st, MbInventoryWindow* win);

// ===========================================================================
// list_input.cpp — Per-Frame Input, Search, Drawer & Drag Dispatch
// ===========================================================================

void ProcessPaneInput(ListWindowState& st, PaneState& pane, PaneState& oppPane,
                      MbInventoryWindow* win, const RglInputManager* input,
                      const RglVector2& cursor, int32_t scrollDelta,
                      bool& ioEscConsumed, bool& ioAnySbConsumed,
                      bool& ioDrawerInteracted);
void UpdateDragActivationAndVisuals(ListWindowState& st, MbInventoryWindow* win,
                                    const RglInputManager* input, const RglVector2& cursor,
                                    float dt);
void SyncLeftOrderedDragInsertBar(ListWindowState& st, const RglVector2& cursor);
void ProcessCenterAndDragInput(ListWindowState& st, MbInventoryWindow* win,
                               const RglInputManager* input, const RglVector2& cursor,
                               int32_t scrollDelta, bool boxConsumedEsc,
                               bool anySbConsumed, bool& ioDrawerInteracted);

} // namespace wse2inv::list_ui
