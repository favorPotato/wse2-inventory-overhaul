#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/common.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_theme.hpp"
#include "ui/rgl_utils.hpp"
#include "ui/atlas_dx9.hpp"
#include "ui/session_model.hpp"
#include "ui/trade_ledger.hpp"

namespace wse2inv::list_ui {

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
    bool               builtHelpOrderedSlots   = false;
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

    // Transient full-capacity toast (vanilla96 mode)
    RglWidget*             toastBg          = nullptr;
    RglWidget*             toastText        = nullptr;
    float                  toastTimerSec    = 0.0f;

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
// list_text_mesh.cpp — Text Layout, Safe Text Mesh & 3D Mesh Binding
// ===========================================================================

bool        UsesSpaceBeforeColon();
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
inline bool IsPointInWidget(const RglVector2& p, const RglWidget* wgt) {
    return wgt != nullptr &&
           IsPointInRect(p, wgt->absPos().x, wgt->absPos().y, wgt->upperRight().x, wgt->upperRight().y);
}
inline void DrainWidgetStates(RglWidget* wgt) {
    if (wgt) wgt->clearStates();
}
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
// list_actions.cpp — Pricing, Transfers, Equip & Batch Drawer
// ===========================================================================

int32_t CalcFreshUnitPrice(MbInventoryWindow* win, const MbItem& item, bool isRightPane,
                           bool isUnitConsumable, int32_t maxAmmo);
bool    LeftContainerHasFiniteCapacity(const ListWindowState& st, MbInventoryWindow* win);
bool    IsItemTransferBlocked(const ListWindowState& st, bool srcIsRightPane, bool dstIsRightPane,
                              int32_t itemId, uint8_t imod, uint8_t itemType);
bool    IsRowTransferBlocked(const ListWindowState& st, const PaneState& srcPane,
                             const PaneState& dstPane, const VisualItemRow& row);
bool    CanPlayerAffordTrade(const ListWindowState& st, MbInventoryWindow* win);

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

// ===========================================================================
// list_session.cpp — Companions, Mod Callbacks, Snapshots, Rollback & Locks
// ===========================================================================

void NotifyModStatusBarRefresh(ListWindowState& st, int32_t mode);
void NotifyModWindowClosed(ListWindowState& st,
                           int32_t centerTroopNo,
                           int32_t originalMode,
                           bool committed,
                           int32_t leftTroopNo);
void RebuildCompanionList(ListWindowState& st);
void CaptureSessionSnapshots(ListWindowState& st);
void RollbackAllSessionChanges(ListWindowState& st, MbInventoryWindow* win);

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
// list_build.cpp / list_build_center.cpp — One-Time RGL Widget Construction
// ===========================================================================

void PositionInlineBatchDrawer(PaneState& pane, float dx, float dy, float dw);
void SyncDrawerSlider(BatchDrawerWidgets& d);
void SyncDrawerNumBoxText(BatchDrawerWidgets& d);
void SyncDrawerNumBoxAndSlider(BatchDrawerWidgets& d);
void HideVanillaChromeAndLabels(MbInventoryWindow* win);
void HideVanillaInventoryGrids(MbInventoryWindow* win);
void BlurAllCustomTextBoxes(ListWindowState& st);
void ArrangePaperdollEquipmentSlots(ListWindowState& st, MbInventoryWindow* win);
void BuildCenterAndChromeUi(ListWindowState& st, RglContainerWidget* root, MbInventoryWindow* win);
void RebuildHelpPopoverUi(ListWindowState& st, MbInventoryWindow* win);
void ShowCapacityFullToast(ListWindowState& st, MbInventoryWindow* win, CapacityLimitReason reason);
void HideCapacityFullToast(ListWindowState& st);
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
// list_input.cpp / list_input_center.cpp — Per-Frame Input, Search, Drawer & Drag
// ===========================================================================

inline int32_t ResolveModifierBatchQty(bool ctrlDown, bool shiftDown, bool altDown,
                                       int32_t stackQty, int32_t defaultQty) {
    if (ctrlDown) return stackQty;
    if (shiftDown) return std::min(10, stackQty);
    if (altDown) return 1;
    return defaultQty;
}

OrderedDropBandResult ComputeLeftOrderedDropTarget(const ListWindowState& st,
                                                   const RglVector2& cursor);
void ProcessPaneInput(ListWindowState& st, PaneState& pane, PaneState& oppPane,
                      MbInventoryWindow* win, const RglInputManager* input,
                      const RglVector2& cursor, int32_t scrollDelta,
                      bool& ioEscConsumed, bool& ioAnySbConsumed,
                      bool& ioDrawerInteracted, bool& ioDrawerSubmitted);
void UpdateDragActivationAndVisuals(ListWindowState& st, MbInventoryWindow* win,
                                    const RglInputManager* input, const RglVector2& cursor,
                                    float dt);
void SyncLeftOrderedDragInsertBar(ListWindowState& st, const RglVector2& cursor);
void ProcessCenterAndDragInput(ListWindowState& st, MbInventoryWindow* win,
                               const RglInputManager* input, const RglVector2& cursor,
                               int32_t scrollDelta, bool boxConsumedEsc,
                               bool anySbConsumed, bool& ioDrawerInteracted);

} // namespace wse2inv::list_ui
