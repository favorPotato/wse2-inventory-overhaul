#include "ui/list_window.hpp"
#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/hook.hpp"
#include "ui/atlas_dx9.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace wse2inv {

namespace {

using namespace list_ui;

using FrameMoveFn          = void(*)(MbInventoryWindow*, float);
using CreateInvGridFn      = RglContainerWidget*(*)(MbInventoryWindow*, int32_t);
using CreateEquipGridFn    = void(*)(MbInventoryWindow*, int32_t);
using UpdateGridsFn        = void(*)(MbInventoryWindow*);
using UpdateGridIdxFn      = void(*)(MbInventoryWindow*, int32_t);
using UpdateGridActionsFn  = void(*)(MbInventoryWindow*);
using UpdateItemActionFn   = void(*)(MbInventoryWindow*, MbItem*, int32_t, int32_t);
using MbSlotsSetFn         = void(*)(void*, int32_t, const int64_t*);
using MsgProcFn            = LRESULT(*)(void*, HWND, UINT, WPARAM, LPARAM);
using WindowManagerClearFn = void(*)(RglWindowManager*);
using LuaSaveEventFn       = void(*)(void*, int32_t);
using LoadSaveFrameMoveFn  = void(*)(void*, float);

FrameMoveFn          g_origFrameMove         = nullptr;
CreateInvGridFn      g_origCreateInvGrid     = nullptr;
CreateEquipGridFn    g_origCreateEquipGrid   = nullptr;
UpdateGridsFn        g_origUpdateGrids       = nullptr;
UpdateGridIdxFn      g_origUpdateInvGrid     = nullptr;
UpdateGridIdxFn      g_origUpdateEquipGrid   = nullptr;
UpdateGridIdxFn      g_origUpdateArmor       = nullptr;
UpdateGridIdxFn      g_origUpdateGold        = nullptr;
UpdateGridActionsFn  g_origUpdateGridActions = nullptr;
UpdateItemActionFn   g_origUpdateItemAction  = nullptr;
MbSlotsSetFn         g_origMbSlotsSet        = nullptr;
MsgProcFn            g_origMsgProc           = nullptr;
WindowManagerClearFn g_origWmClear           = nullptr;
LuaSaveEventFn       g_origLuaOnSave         = nullptr;
LuaSaveEventFn       g_origLuaOnLoadSave     = nullptr;
LoadSaveFrameMoveFn  g_origLoadSaveFrameMove = nullptr;

bool                             g_listHooksInstalled       = false;
int32_t                          g_recordTradeSlotUndoDepth = 0;
std::unique_ptr<ListWindowState> g_ui;

// ===========================================================================
// Hook Trampoline Detours
// ===========================================================================

RglContainerWidget* HookCreateInventoryGridWidget(MbInventoryWindow* win, int32_t gridIdx) {
    if (!g_config.use_list_inventory) {
        return g_origCreateInvGrid ? g_origCreateInvGrid(win, gridIdx) : nullptr;
    }
    void* raw = EngineNew(0x2f0);
    if (!raw) {
        return g_origCreateInvGrid ? g_origCreateInvGrid(win, gridIdx) : nullptr;
    }
    ScopedRglString name(gridIdx == 0 ? "wse2_inv_placeholder_r" : "wse2_inv_placeholder_l");
    using CtorFn = RglContainerWidget*(*)(void*, const RglString*);
    RglContainerWidget* placeholder = GamePtr<CtorFn>(rva::rglContainerWidget_ctor)(raw, &name.get());
    if (placeholder) {
        placeholder->hide();
        placeholder->disable();
        placeholder->setPosition(RglVector2{-2.0f, -2.0f});
        placeholder->setUpperRight(RglVector2{0.001f, 0.001f});
    }
    return placeholder;
}

void HookCreateEquipmentGrid(MbInventoryWindow* win, int32_t equipGridIdx) {
    if (!g_config.use_list_inventory) {
        if (g_origCreateEquipGrid) g_origCreateEquipGrid(win, equipGridIdx);
        return;
    }
    if (equipGridIdx > 0) return;
    if (g_origCreateEquipGrid) g_origCreateEquipGrid(win, equipGridIdx);
}

void HookUpdateGrids(MbInventoryWindow* win) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateGrids) g_origUpdateGrids(win);
        return;
    }
    if (ListWindowState* st = TryGetUi(); st && st->windowOpen && st->uiBuilt) {
        RefreshAllListUi(*st, win);
    }
}

void HookUpdateInventoryGrid(MbInventoryWindow* win, int32_t gridIdx) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateInvGrid) g_origUpdateInvGrid(win, gridIdx);
        return;
    }
    if (ListWindowState* st = TryGetUi(); st && st->windowOpen && st->uiBuilt) {
        st->dirtyRefresh = true;
    }
}

void HookUpdateEquipmentGrid(MbInventoryWindow* win, int32_t equipGridIdx) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateEquipGrid) g_origUpdateEquipGrid(win, equipGridIdx);
        return;
    }
    if (equipGridIdx > 0 || !win) return;
    if (ListWindowState* st = TryGetUi(); st && st->windowOpen && st->uiBuilt) {
        RefreshEquipmentGridVisuals(*st, win);
    }
}

void HookUpdateArmor(MbInventoryWindow* win, int32_t equipGridIdx) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateArmor) g_origUpdateArmor(win, equipGridIdx);
        return;
    }
    if (equipGridIdx == 0) {
        if (ListWindowState* st = TryGetUi(); st && st->windowOpen && st->uiBuilt) {
            UpdateEightStatIcons(*st, nullptr);
        }
    }
}

void HookUpdateGold(MbInventoryWindow* win, int32_t gridIdx) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateGold) g_origUpdateGold(win, gridIdx);
        return;
    }
    if (win) {
        if (ListWindowState* st = TryGetUi(); st && st->windowOpen && st->uiBuilt) {
            UpdatePaneHeaderTitlesAndGold(*st, win);
        }
    }
}

void HookUpdateGridActions(MbInventoryWindow* win) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateGridActions) g_origUpdateGridActions(win);
        return;
    }
}

void HookUpdateItemAction(MbInventoryWindow* win, MbItem* item, int32_t gridType, int32_t slotNo) {
    if (!g_config.use_list_inventory) {
        if (g_origUpdateItemAction) g_origUpdateItemAction(win, item, gridType, slotNo);
        return;
    }
}

void HandleViewportResize(ListWindowState& st, MbInventoryWindow* win) {
    const int32_t curW = *GamePtr<const int32_t*>(rva::g_screenWidth);
    const int32_t curH = *GamePtr<const int32_t*>(rva::g_screenHeight);
    const float curAspect = GetAspectComp();
    const bool sizeChanged   = (st.prevScreenW != 0 && (st.prevScreenW != curW || st.prevScreenH != curH));
    const bool aspectChanged = (st.prevAspectComp > 0.0f && std::fabs(curAspect - st.prevAspectComp) > 0.0005f);
    if (!sizeChanged && !aspectChanged) return;

    auto resizeCharPreview = [&]() {
        const int32_t matNo = *GamePtr<const int32_t*>(rva::g_tableauCharMatNo);
        using ResizeCharFn = void(*)(MbInventoryWindow*, RglWidget**, int32_t);
        auto resizeFn = GamePtr<ResizeCharFn>(rva::mbInventoryWindow_resizeCharImg);
        if (win->charButtonWidget(0)) {
            resizeFn(win, &win->charButtonWidget(0), matNo);
        }
        if (win->charButtonWidget(1)) {
            resizeFn(win, &win->charButtonWidget(1), matNo);
        }
    };

    if (aspectChanged) {
        struct SavedDrawerState {
            bool     visible             = false;
            uint64_t key64               = 0;
            bool     isIncoming          = false;
            int32_t  slotIdx             = -1;
            int32_t  insertBeforeSlotIdx = -1;
            int32_t  curQty              = 1;
        };
        const bool savedDropOpen = st.dropdownOpen;
        const bool savedHelpOpen = st.helpOpen;
        const SavedDrawerState savedLeftDrawer{
            st.leftPane.drawer.visible, st.leftPane.drawer.targetKey64,
            st.leftPane.drawer.targetIsIncoming, st.leftPane.drawer.targetSlotIdx,
            st.leftPane.drawer.insertBeforeSlotIdx, st.leftPane.drawer.curQty};
        const SavedDrawerState savedRightDrawer{
            st.rightPane.drawer.visible, st.rightPane.drawer.targetKey64,
            st.rightPane.drawer.targetIsIncoming, st.rightPane.drawer.targetSlotIdx,
            st.rightPane.drawer.insertBeforeSlotIdx, st.rightPane.drawer.curQty};

        DestroyCustomListUiWidgets(st, win);
        if (sizeChanged) {
            resizeCharPreview();
        }
        EnsureListUiConstructed(st, win);

        if (!st.leftPane.searchText.empty() && st.leftPane.searchBox) {
            SetWidgetTextSafe(st.leftPane.searchBox, st.leftPane.searchText);
        }
        if (!st.rightPane.searchText.empty() && st.rightPane.searchBox) {
            SetWidgetTextSafe(st.rightPane.searchBox, st.rightPane.searchText);
        }
        auto restoreDrawer = [&](PaneState& pane, const SavedDrawerState& sd) {
            if (!sd.visible) return;
            if (const VisualItemRow* r = FindRowByKey(pane, sd.key64, sd.isIncoming, sd.slotIdx)) {
                OpenStackedBatchDrawer(st, win, pane, *r, sd.insertBeforeSlotIdx);
                if (pane.drawer.visible) {
                    pane.drawer.curQty = ClampDrawerQuantity(sd.curQty, pane.drawer.maxQty);
                    SyncDrawerNumBoxAndSlider(pane.drawer);
                }
            }
        };
        restoreDrawer(st.leftPane, savedLeftDrawer);
        restoreDrawer(st.rightPane, savedRightDrawer);
        if (savedDropOpen && !st.isBattleMode) {
            st.dropdownOpen = true;
        }
        if (savedHelpOpen) {
            SetHelpPopoverVisible(st, true);
        }
        RefreshAllListUi(st, win);
        RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    } else {
        resizeCharPreview();
        st.lastScaledCharMesh = nullptr;
        PositionCenterCharacterPreview(st, win);
    }
    st.prevScreenW    = curW;
    st.prevScreenH    = curH;
    st.prevAspectComp = curAspect;
}

void HookFrameMove(MbInventoryWindow* win, float dt) {
    if (!g_config.use_list_inventory || !win) {
        if (g_origFrameMove) g_origFrameMove(win, dt);
        return;
    }

    ListWindowState& st = Ui();
    if (!st.windowOpen) return;

    EnsureListUiConstructed(st, win);
    if (!st.uiBuilt) return;

    // 1. Resolution / aspect-ratio change check -> resize 3D preview and rebuild custom UI on aspect change
    HandleViewportResize(st, win);

    // 2. Clear previous frame item tooltip BEFORE rglWindowManager::update
    if (st.hadItemTooltip) {
        ClearNativeTooltip();
        st.hadItemTooltip = false;
    }

    *GamePtr<uint8_t*>(rva::g_showCursorFlag) = 1;
    auto* wm = GamePtr<RglWindowManager*>(rva::g_windowManager);
    if (wm) {
        using WmUpdateFn = void(*)(RglWindowManager*);
        GamePtr<WmUpdateFn>(rva::rglWindowManager_update)(wm);
    }

    // 3. Poll native mbMessageWindow confirmation results (merchant insufficient gold & discard confirm)
    if (win->notEnoughMoneyResult() == 0) {
        win->notEnoughMoneyResult() = -1;
        MbGame* game = GetGame();
        if (game && st.originalMode == kInvModeTrade) {
            MbTroop* merchant = game->getTroopSafe(st.leftPane.troopNo);
            if (merchant && merchant->gold() > 0) {
                using AddGoldFn = void(*)(MbGame*, int32_t, int32_t);
                GamePtr<AddGoldFn>(rva::mbGame_addGold)(game, merchant->gold(), game->playerTroopNo());
                merchant->gold() = 0;
            }
        }
        win->totalCost() = 0;
        CloseInventoryWindowCleanly(st, win, true);
        return;
    } else if (win->notEnoughMoneyResult() == 1) {
        win->notEnoughMoneyResult() = -1;
    }
    if (win->dumpQuestionResult() == 0) {
        win->dumpQuestionResult() = -1;
        win->totalCost() = 0;
        CloseInventoryWindowCleanly(st, win, true);
        return;
    } else if (win->dumpQuestionResult() == 1) {
        win->dumpQuestionResult() = -1;
    }

    const auto* input = GamePtr<const RglInputManager*>(rva::g_inputManager);
    const RglVector2 cursor = wm ? wm->cursorPos() : RglVector2{-1.0f, -1.0f};
    const int32_t scrollDelta = wm ? wm->scrollAmount() : 0;

    if (IsCursorOverHelp(st, cursor)) {
        ClearNativeTooltip();
    }

    bool boxConsumedEsc = false;
    bool anySbConsumed =
        st.leftPane.vScrollbar.dragging ||
        st.rightPane.vScrollbar.dragging ||
        st.dropScrollbar.dragging;
    bool drawerInteracted = false;
    bool drawerSubmitted  = false;

    if (st.toastTimerSec > 0.0f) {
        st.toastTimerSec -= std::clamp(dt, 0.0f, 0.1f);
        if (st.toastTimerSec <= 0.0f) {
            HideCapacityFullToast(st);
        }
    }

    UpdateDragActivationAndVisuals(st, win, input, cursor, dt);
    ProcessPaneInput(st, st.leftPane, st.rightPane, win, input, cursor, scrollDelta,
                     boxConsumedEsc, anySbConsumed, drawerInteracted, drawerSubmitted);
    ProcessPaneInput(st, st.rightPane, st.leftPane, win, input, cursor, scrollDelta,
                     boxConsumedEsc, anySbConsumed, drawerInteracted, drawerSubmitted);
    ProcessCenterAndDragInput(st, win, input, cursor, scrollDelta,
                              boxConsumedEsc, anySbConsumed, drawerInteracted);

    const bool anyRowHovered = (st.leftPane.hoveredRowIdx >= 0 || st.rightPane.hoveredRowIdx >= 0);
    if (!anyRowHovered && st.hadHoveredItem) {
        UpdateEightStatIcons(st, nullptr);
    }
    st.hadHoveredItem = anyRowHovered;

    if (st.windowOpen) {
        const LeftOrderedSlotsOverride ordOv = GetInventoryLeftOrderedSlotsOverride();
        if (ordOv.generation != st.lastLeftOrderedGen) {
            st.leftOrderedSlots         = ordOv.active;
            st.lastLeftOrderedGen       = ordOv.generation;
            st.leftPane.orderedSlotMode = ordOv.active;
            CloseBatchDrawer(st.leftPane);
            st.leftPane.scrollTop = 0;
            st.dirtyRefresh       = true;
        }
        if (st.dirtyRefresh) {
            RefreshAllListUi(st, win);
            if (st.customDragging && st.leftOrderedSlots) {
                SyncLeftOrderedDragInsertBar(st, cursor);
            }
        } else if (GetInventoryLeftTitleOverride().generation != st.lastLeftTitleGen) {
            UpdatePaneHeaderTitlesAndGold(st, win);
        }
    }
}

void HookMbSlotsSet(void* slotsObj, int32_t slotNo, const int64_t* value) {
    if (g_recordTradeSlotUndoDepth > 0 && g_ui && slotsObj) {
        using GetSlotFn = int64_t(*)(void*, int32_t);
        const int64_t prevVal = GamePtr<GetSlotFn>(rva::mbSlots_get)(slotsObj, slotNo);
        g_ui->slotUndo.recordBeforeWrite(slotsObj, slotNo, prevVal);
    }
    if (g_origMbSlotsSet) {
        g_origMbSlotsSet(slotsObj, slotNo, value);
    }
}

LRESULT HookD3DAppMsgProc(void* d3dApp, HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (g_ui && g_ui->windowOpen) {
        if (uMsg == WM_SYSCOMMAND && (wParam & 0xFFF0U) == SC_KEYMENU) {
            return 0;
        }
        if (uMsg == WM_KILLFOCUS || (uMsg == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE)) {
            CancelCustomDrag(*g_ui);
            g_ui->dragCancelledWhileHeld        = false;
            g_ui->charDragging                  = false;
            g_ui->charDragRotated               = false;
            g_ui->equipLmbDownSlot              = -1;
            g_ui->leftPane.vScrollbar.dragging  = false;
            g_ui->rightPane.vScrollbar.dragging = false;
            g_ui->dropScrollbar.dragging        = false;
            g_ui->leftPane.subControlLmbDown    = false;
            g_ui->rightPane.subControlLmbDown   = false;
            g_ui->leftPane.drawer.lmbDownInside = false;
            g_ui->rightPane.drawer.lmbDownInside = false;
        }
    }
    return g_origMsgProc ? g_origMsgProc(d3dApp, hWnd, uMsg, wParam, lParam) : 0;
}

void HookWindowManagerClear(RglWindowManager* wm) {
    bool wasOpen = false;
    int32_t centerTroopNo = -1;
    int32_t originalMode = 0;
    int32_t leftTroopNo = -1;
    if (g_ui && (g_ui->windowOpen || g_ui->uiBuilt)) {
        wasOpen       = g_ui->windowOpen;
        centerTroopNo = g_ui->centerTroopNo;
        originalMode  = g_ui->originalMode;
        leftTroopNo   = g_ui->leftPane.troopNo;
        BlurAllCustomTextBoxes(*g_ui);
        g_ui->windowOpen = false;
        g_ui->clearWidgetsOnly();
        g_ui->clearSessionBuffers();
        ClearHoverTooltipContext();
        RestoreNativeTooltipStyle();
        SetInventoryLeftTitleOverride("");
        SetInventoryLeftOrderedSlotsOverride(false);
    }
    if (g_origWmClear) {
        g_origWmClear(wm);
    }
    if (wasOpen && g_ui && !IsGameUnloading()) {
        NotifyModWindowClosed(*g_ui, centerTroopNo, originalMode, false, leftTroopNo);
    }
}

void HookLuaOnSave(void* luaMgr, int32_t slotNo) {
    if (g_origLuaOnSave) {
        g_origLuaOnSave(luaMgr, slotNo);
    }
    if (!g_config.use_list_inventory) return;
    const std::string savPath = QuerySavegamePathAnsi(slotNo);
    if (savPath.empty() || !AnsiPathFileExists(savPath)) return;
    SaveOrDeleteLockSidecarAtPath(MakeSaveLocksPath(savPath), Ui().lockSet);
}

void HookLuaOnLoadSave(void* luaMgr, int32_t slotNo) {
    if (g_origLuaOnLoadSave) {
        g_origLuaOnLoadSave(luaMgr, slotNo);
    }
    if (!g_config.use_list_inventory) return;
    const std::string savPath = QuerySavegamePathAnsi(slotNo);
    if (savPath.empty()) {
        Ui().lockSet.clear();
        return;
    }
    LoadLockSidecarFromPath(MakeSaveLocksPath(savPath), Ui().lockSet);
}

void HookLoadSaveWindowFrameMove(void* win, float dt) {
    std::string deletingSavPath;
    if (g_config.use_list_inventory && win) {
        const auto* raw = reinterpret_cast<const uint8_t*>(win);
        const int32_t deleteConfirm = *reinterpret_cast<const int32_t*>(raw + 0x674);
        const int32_t selectedSlot  = *reinterpret_cast<const int32_t*>(raw + 0x670);
        if (deleteConfirm == 0 && selectedSlot >= 0 && selectedSlot < 100) {
            deletingSavPath = QuerySavegamePathAnsi(selectedSlot);
        }
    }
    if (g_origLoadSaveFrameMove) {
        g_origLoadSaveFrameMove(win, dt);
    }
    if (!deletingSavPath.empty() && !AnsiPathFileExists(deletingSavPath)) {
        DeleteLockSidecarAtPath(MakeSaveLocksPath(deletingSavPath));
    }
}

} // namespace

// ===========================================================================
// Internal State Methods & Hook-Bridge Accessors (namespace wse2inv::list_ui)
// ===========================================================================

namespace list_ui {

void ListWindowState::clearWidgetsOnly() {
    uiBuilt                = false;
    dropdownOpen           = false;
    helpOpen               = false;
    builtHelpOrderedSlots  = false;
    lastHelpBtnVisual      = -1;
    leftFooterHintKind     = 0;
    lastDropBtnState       = -1;
    doneBtnEnabled         = true;
    lastPaymentBarState    = -1;
    equipLmbDownSlot       = -1;
    dragPending            = false;
    customDragging         = false;
    dragCancelledWhileHeld = false;
    dragAutoScrollAccum    = 0.0f;
    hadHoveredItem         = false;
    hadItemTooltip         = false;
    charDragging           = false;
    charDragRotated        = false;
    lastScaledCharMesh     = nullptr;
    lastDropBgH            = -1.0f;
    lastDropItemW          = -1.0f;
    customRootChildren.clear();

    auto zeroPane = [](PaneState& p) {
        p.batchBtnEnabled   = true;
        p.lastFooterState   = -1;
        p.subControlLmbDown = false;
        p.prevSearchFocus   = false;
        p.titleText = p.goldText = nullptr;
        p.batchBtn = nullptr;
        for (int i = 0; i < kNumCategories; ++i) {
            p.catBtns[i] = nullptr;
            p.catItemTotals[i] = 0;
        }
        p.searchBox = nullptr;
        p.searchHint = nullptr;
        p.searchClearBtn = nullptr;
        p.colTypeBtn = p.colItemBtn = p.colQtyBtn = p.colPriceBtn = p.colWeightBtn = nullptr;
        p.incomingDivider = nullptr;
        p.vScrollbar.reset();
        p.emptyText = p.footerBg = p.footerCapText = p.footerMidText = p.footerWtText = nullptr;
        p.hoveredRowIdx = -1;
        for (int i = 0; i < kViewportRows; ++i) p.rows[i] = RowWidgetSlot{};
        p.drawer = BatchDrawerWidgets{};
    };
    zeroPane(leftPane);
    zeroPane(rightPane);

    charAlcove = nullptr;
    prevCharBtn = charDropBtn = nextCharBtn = nullptr;
    equipSelectFrame = nullptr;
    for (int s = 0; s < 9; ++s) equipBorderFrames[s] = nullptr;
    dropBg = nullptr;
    for (int i = 0; i < kDropdownMaxVisible; ++i) dropItems[i] = nullptr;
    dropScrollbar.reset();
    lastStatTroopNo = -1;
    lastNavBtnsState = -1;
    for (int i = 0; i < kNumStatCells; ++i) {
        statIcons[i] = nullptr;
        statTexts[i] = nullptr;
        statCellX[i] = statCellY[i] = statCellW[i] = statCellH[i] = 0.0f;
        lastStatText[i].clear();
        statTips[i].clear();
        lastStatColor[i] = 0;
    }
    helpBtn = nullptr;
    helpBadge = nullptr;
    helpBg = nullptr;
    for (int i = 0; i < kMaxHelpDividers; ++i) helpDividers[i] = nullptr;
    for (int i = 0; i < kMaxHelpLines; ++i) helpLines[i] = nullptr;
    paymentBg = paymentText = nullptr;
    cancelBtn = resetBtn = doneBtn = nullptr;
    toastBg = toastText = nullptr;
    toastTimerSec = 0.0f;
    dragGhostIcon = dragPaneHiLeft = dragPaneHiRight = dragInsertBar = nullptr;
    for (int s = 0; s < 9; ++s) dragEquipHiFrames[s] = nullptr;
}

void ListWindowState::clearSessionBuffers() {
    leftOrderedSlots         = false;
    leftPane.orderedSlotMode = false;
    leftPane.troopNo         = -1;
    itemTooltipCache         = {};
    tradeLedger.reset();
    slotUndo.clear();
    incomingTracker.clear();
    snapshots.clear();
    companions.clear();
    leftPane.allRows.clear();
    leftPane.filteredRows.clear();
    rightPane.allRows.clear();
    rightPane.filteredRows.clear();
}

ListWindowState& Ui() {
    if (!g_ui) {
        g_ui = std::make_unique<ListWindowState>();
    }
    return *g_ui;
}

ListWindowState* TryGetUi() {
    return g_ui.get();
}

void EnterTradeSlotUndoScope() {
    ++g_recordTradeSlotUndoDepth;
}

void LeaveTradeSlotUndoScope() {
    --g_recordTradeSlotUndoDepth;
}

void RestoreOriginalMbSlot(void* slotsObj, int32_t slotNo, int64_t origVal) {
    if (g_origMbSlotsSet && slotsObj) {
        g_origMbSlotsSet(slotsObj, slotNo, &origVal);
    }
}

} // namespace list_ui

// ===========================================================================
// Public Lifecycle & Hook Registration
// ===========================================================================

void OnListGameUnloaded() {
    if (g_ui) {
        g_ui->windowOpen = false;
        g_ui->clearWidgetsOnly();
        g_ui->clearSessionBuffers();
        g_ui->lockSet.clear();
        g_ui->scriptCanSwitch    = -2;
        g_ui->scriptStatusBar    = -2;
        g_ui->scriptWindowClosed = -2;
        g_ui->scriptItemTooltip  = -2;
    }
}

void OnListWindowBeforeOpen(MbInventoryWindow* win) {
    if (!g_config.use_list_inventory || !win) return;
    ListWindowState& st = Ui();
    st.clearWidgetsOnly();
    st.clearSessionBuffers();
    st.selectedEquipSlot  = -1;
    st.dropdownScroll     = 0;
    st.dropdownWheelAccum = 0;

    auto resetPaneSessionState = [](PaneState& p) {
        p.category              = UiCategory::All;
        p.sortKey               = UiSortKey::Type;
        p.sortAsc               = true;
        p.searchText.clear();
        p.prevSearchFocus       = false;
        p.scrollTop             = 0;
        p.wheelAccum            = 0;
        p.hoveredRowIdx         = -1;
        p.selectedKey64         = 0;
        p.selectedIsIncoming    = false;
        p.selectedSlotIdx       = -1;
        p.pendingScrollToBottom = false;
        p.drawer.visible        = false;
        p.drawer.targetSlotIdx  = -1;
        p.drawer.insertBeforeSlotIdx = -1;
    };
    resetPaneSessionState(st.leftPane);
    resetPaneSessionState(st.rightPane);

    const LeftOrderedSlotsOverride ordOv = GetInventoryLeftOrderedSlotsOverride();
    st.leftOrderedSlots          = ordOv.active;
    st.lastLeftOrderedGen        = ordOv.generation;
    st.leftPane.orderedSlotMode  = ordOv.active;
    st.rightPane.orderedSlotMode = false;

    MbGame* game = GetGame();
    if (!game) return;

    st.originalMode         = win->mode();
    st.originalOtherTroopNo = win->otherTroopNo();
    st.wasEquipOtherMode    = (st.originalMode == kInvModeEquipOther);
    win->notEnoughMoneyResult() = -1;
    win->dumpQuestionResult()   = -1;

    for (int g = 0; g < 2; ++g) {
        win->invGridWidget(g)    = nullptr;
        win->scrollableWidget(g) = nullptr;
        win->equipGridWidget(g)  = nullptr;
        win->goldWidget(g)       = nullptr;
        win->nameWidget(g)       = nullptr;
        win->charButtonWidget(g) = nullptr;
        win->charShadowWidget(g) = nullptr;
        for (int s = 0; s < 10; ++s) {
            win->equipSlotWidget(g, s) = nullptr;
        }
        for (int k = 0; k < 4; ++k) {
            win->armorRatingWidget(g, k) = nullptr;
        }
    }
    for (int h = 0; h < 4; ++h) {
        win->hingeWidget(h) = nullptr;
    }
    win->popupWidget()        = nullptr;
    win->totalCostWidget()    = nullptr;
    win->leaveButton()        = nullptr;
    win->equipPanelBgWidget() = nullptr;

    MbMission* mission = GetMission();
    st.isBattleMode = (win->sourceWindowNo() == 0x0a) &&
                      (mission != nullptr) &&
                      ((mission->flags() & (kMtfBattleMode | kMtfSynchInventory)) != 0U);

    if (st.wasEquipOtherMode) {
        st.centerTroopNo = (st.originalOtherTroopNo >= 0) ? st.originalOtherTroopNo : game->playerTroopNo();
        win->mode() = kInvModeView;
        win->otherTroopNo() = game->tempTroopNo();
    } else {
        st.centerTroopNo = game->playerTroopNo();
    }

    st.rightPane.troopNo = game->playerTroopNo();
    st.leftPane.troopNo  = (win->mode() == kInvModeView) ? game->tempTroopNo()
                         : (win->mode() == kInvModeLoot ? game->lootTroopNo() : win->otherTroopNo());

    RebuildCompanionList(st);
    EnsureIconAtlasReady();
    EnsureSkinAtlasReady();
}

void OnListWindowAfterOpen(MbInventoryWindow* win) {
    if (!g_config.use_list_inventory || !win) return;
    ListWindowState& st = Ui();
    if (st.originalMode == kInvModeLoot && win->otherTroopNo() >= 0) {
        st.leftPane.troopNo = win->otherTroopNo();
    }
    // Capture snapshots AFTER g_origInvWindowOpen completes open-time clears (e.g. tempTroopNo).
    CaptureSessionSnapshots(st);
    st.windowOpen = true;
    HideVanillaInventoryGrids(win);
    const bool wasBuilt = st.uiBuilt;
    EnsureListUiConstructed(st, win);

    MbGame* game = GetGame();
    if (game && st.centerTroopNo != game->playerTroopNo()) {
        RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    } else {
        PositionCenterCharacterPreview(st, win);
    }
    HideVanillaChromeAndLabels(win);
    if (wasBuilt || !st.uiBuilt) {
        RefreshAllListUi(st, win);
    }
}

bool IsListInventoryWindowOpen() {
    return g_ui && g_ui->windowOpen;
}

bool IsListItemLocked(int32_t itemId, int32_t imod) {
    if (!g_config.use_list_inventory) return false;
    if (itemId < 0 || imod < 0 || imod >= kImodMaxCount) return false;
    const ListWindowState* ui = TryGetUi();
    if (!ui) return false;
    return ui->lockSet.isLocked(itemId, static_cast<uint8_t>(imod));
}

bool IsListOrderedLeftTroop(int32_t troopNo) {
    if (!g_config.use_list_inventory || troopNo < 0) return false;
    const ListWindowState* ui = TryGetUi();
    if (!ui || !ui->leftOrderedSlots) return false;
    return ui->leftPane.troopNo == troopNo;
}

bool InstallListUiHooks() {
    if (g_listHooksInstalled) return true;
    int okCount = 0;
    int failCount = 0;
    auto track = [&](const char* name, bool ok) {
        if (ok) ++okCount;
        else {
            ++failCount;
            LogWarn("[FAIL] List UI hook failed: %s", name);
        }
    };

    track("DX9 Atlas Device Hooks", InstallAtlasDeviceHooks());
    track("Tooltip Comparison Hook", InstallTooltipCompareHook());
    track("mbInventoryWindow::frameMove",
          InstallHookT("mbInventoryWindow::frameMove", rva::mbInventoryWindow_frameMove,
                       prolog::mbInventoryWindow_frameMove, sizeof(prolog::mbInventoryWindow_frameMove),
                       &HookFrameMove, &g_origFrameMove));
    track("mbInventoryWindow::createInvGrid",
          InstallHookT("mbInventoryWindow::createInvGrid", rva::mbInventoryWindow_createInvGrid,
                       prolog::mbInventoryWindow_createInvGrid, sizeof(prolog::mbInventoryWindow_createInvGrid),
                       &HookCreateInventoryGridWidget, &g_origCreateInvGrid));
    track("mbInventoryWindow::createEquipGrid",
          InstallHookT("mbInventoryWindow::createEquipGrid", rva::mbInventoryWindow_createEquipGrid,
                       prolog::mbInventoryWindow_createEquipGrid, sizeof(prolog::mbInventoryWindow_createEquipGrid),
                       &HookCreateEquipmentGrid, &g_origCreateEquipGrid));
    track("mbInventoryWindow::updateGrids",
          InstallHookT("mbInventoryWindow::updateGrids", rva::mbInventoryWindow_updateGrids,
                       prolog::mbInventoryWindow_updateGrids, sizeof(prolog::mbInventoryWindow_updateGrids),
                       &HookUpdateGrids, &g_origUpdateGrids));
    track("mbInventoryWindow::updateInvGrid",
          InstallHookT("mbInventoryWindow::updateInvGrid", rva::mbInventoryWindow_updateInvGrid,
                       prolog::mbInventoryWindow_updateInvGrid, sizeof(prolog::mbInventoryWindow_updateInvGrid),
                       &HookUpdateInventoryGrid, &g_origUpdateInvGrid));
    track("mbInventoryWindow::updateEquipGrid",
          InstallHookT("mbInventoryWindow::updateEquipGrid", rva::mbInventoryWindow_updateEquipGrid,
                       prolog::mbInventoryWindow_updateEquipGrid, sizeof(prolog::mbInventoryWindow_updateEquipGrid),
                       &HookUpdateEquipmentGrid, &g_origUpdateEquipGrid));
    track("mbInventoryWindow::updateArmor",
          InstallHookT("mbInventoryWindow::updateArmor", rva::mbInventoryWindow_updateArmor,
                       prolog::mbInventoryWindow_updateArmor, sizeof(prolog::mbInventoryWindow_updateArmor),
                       &HookUpdateArmor, &g_origUpdateArmor));
    track("mbInventoryWindow::updateGold",
          InstallHookT("mbInventoryWindow::updateGold", rva::mbInventoryWindow_updateGold,
                       prolog::mbInventoryWindow_updateGold, sizeof(prolog::mbInventoryWindow_updateGold),
                       &HookUpdateGold, &g_origUpdateGold));
    track("mbInventoryWindow::updateGridActions",
          InstallHookT("mbInventoryWindow::updateGridActions", rva::mbInventoryWindow_updateGridActions,
                       prolog::mbInventoryWindow_updateGridActions, sizeof(prolog::mbInventoryWindow_updateGridActions),
                       &HookUpdateGridActions, &g_origUpdateGridActions));
    track("mbInventoryWindow::updateItemAction",
          InstallHookT("mbInventoryWindow::updateItemAction", rva::mbInventoryWindow_updateItemAction,
                       prolog::mbInventoryWindow_updateItemAction, sizeof(prolog::mbInventoryWindow_updateItemAction),
                       &HookUpdateItemAction, &g_origUpdateItemAction));
    track("mbSlots::set(narrow-window undo)",
          InstallHookT("mbSlots::set", rva::mbSlots_set,
                       prolog::mbSlots_set, sizeof(prolog::mbSlots_set),
                       &HookMbSlotsSet, &g_origMbSlotsSet));
    track("CD3DApplication::MsgProc(SC_KEYMENU)",
          InstallHookT("CD3DApplication::MsgProc", rva::CD3DApplication_MsgProc,
                       prolog::CD3DApplication_MsgProc, sizeof(prolog::CD3DApplication_MsgProc),
                       &HookD3DAppMsgProc, &g_origMsgProc));
    track("rglWindowManager::clear",
          InstallHookT("rglWindowManager::clear", rva::rglWindowManager_clear,
                       prolog::rglWindowManager_clear, sizeof(prolog::rglWindowManager_clear),
                       &HookWindowManagerClear, &g_origWmClear));
    track("WSELuaManager::onSave(per-save locks)",
          InstallHookT("WSELuaManager::onSave", rva::WSELuaManager_onSave,
                       prolog::WSELuaManager_onSave, sizeof(prolog::WSELuaManager_onSave),
                       &HookLuaOnSave, &g_origLuaOnSave));
    track("WSELuaManager::onLoadSave(per-save locks)",
          InstallHookT("WSELuaManager::onLoadSave", rva::WSELuaManager_onLoadSave,
                       prolog::WSELuaManager_onLoadSave, sizeof(prolog::WSELuaManager_onLoadSave),
                       &HookLuaOnLoadSave, &g_origLuaOnLoadSave));
    track("mbLoadSaveWindow::frameMove(delete locks)",
          InstallHookT("mbLoadSaveWindow::frameMove", rva::mbLoadSaveWindow_frameMove,
                       prolog::mbLoadSaveWindow_frameMove, sizeof(prolog::mbLoadSaveWindow_frameMove),
                       &HookLoadSaveWindowFrameMove, &g_origLoadSaveFrameMove));

    g_listHooksInstalled = (failCount == 0);
    LogInfo("Phase 2/3 List UI hooks installed: %d OK, %d FAILED", okCount, failCount);
    return g_listHooksInstalled;
}

} // namespace wse2inv
