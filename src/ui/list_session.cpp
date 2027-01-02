#include "ui/list_internal.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/lua_bridge.hpp"
#include "core/storage_adapter.hpp"
#include "ui/tooltip_cmp.hpp"

#include <algorithm>

namespace wse2inv::list_ui {

namespace {

MbParty* GetMainPartySafe() {
    MbGame* game = GetGame();
    if (!game || !g_gameBase) return nullptr;
    const int32_t mainNo = game->mainPartyNo();
    void* hv = game->partiesHashVector();
    using FindPartyFn = int32_t(*)(void*, int32_t);
    const int32_t idx = GamePtr<FindPartyFn>(rva::rglHashVector_findParty)(hv, mainNo);
    if (idx < 0) return nullptr;
    uint8_t** blocks = *reinterpret_cast<uint8_t***>(reinterpret_cast<uint8_t*>(hv) + 0x138d8);
    if (!blocks) return nullptr;
    uint8_t* block = blocks[idx >> 4];
    if (!block) return nullptr;
    return reinterpret_cast<MbParty*>(block + static_cast<size_t>(idx & 0x0F) * MbParty::kStride);
}

CompanionSwitchPolicy QueryModCompanionSwitchPolicy(ListWindowState& st, int32_t troopNo, int32_t mode) {
    const LuaSwitchDecision luaDec = TryLuaCanSwitchInventoryTroop(troopNo, mode);
    if (luaDec == LuaSwitchDecision::Hidden)     return CompanionSwitchPolicy::Hidden;
    if (luaDec == LuaSwitchDecision::Restricted) return CompanionSwitchPolicy::Restricted;
    if (luaDec == LuaSwitchDecision::Allowed)    return CompanionSwitchPolicy::Allowed;
    if (st.scriptCanSwitch == -2) {
        st.scriptCanSwitch = FindModScriptByName("cf_wse_can_switch_inventory_troop");
    }
    if (st.scriptCanSwitch < 0) return CompanionSwitchPolicy::Allowed;
    int64_t reg0 = 1;
    const bool ok = CallModScriptPreservingState(st.scriptCanSwitch, troopNo, mode, &reg0);
    return ResolveCompanionSwitchPolicy(ok, reg0);
}

int32_t CountDiscardPaneItems(const ListWindowState& st) {
    if (st.originalMode != kInvModeView && st.originalMode != kInvModeEquipOther) {
        return 0;
    }
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (!adapter || st.leftPane.troopNo < 0) return 0;
    int64_t total = 0;
    adapter->forEachEntry(st.leftPane.troopNo, [&](int32_t, int32_t itemId, uint32_t, int32_t qty) {
        if (itemId >= 0 && qty > 0) {
            total += qty;
        }
    });
    return (total > INT32_MAX) ? INT32_MAX : static_cast<int32_t>(total);
}

void HideDragVisuals(ListWindowState& st) {
    if (st.dragGhostIcon)   st.dragGhostIcon->hide();
    if (st.dragPaneHiLeft)  st.dragPaneHiLeft->hide();
    if (st.dragPaneHiRight) st.dragPaneHiRight->hide();
    if (st.dragInsertBar)   st.dragInsertBar->hide();
    for (int s = 0; s < 9; ++s) {
        if (st.dragEquipHiFrames[s]) st.dragEquipHiFrames[s]->hide();
    }
}

std::wstring AnsiToWidePath(const std::string& ansiPath) {
    if (ansiPath.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_ACP, 0, ansiPath.data(), static_cast<int>(ansiPath.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_ACP, 0, ansiPath.data(), static_cast<int>(ansiPath.size()), wide.data(), needed);
    return wide;
}

} // namespace

// ===========================================================================
// Companion Enumeration, Mod Callbacks & Session Snapshots / Rollback
// ===========================================================================

void NotifyModStatusBarRefresh(ListWindowState& st, int32_t mode) {
    if (!g_config.use_dynamic_inventory) return;
    if (TryLuaStatusBarRefresh(st.centerTroopNo, mode, st.isBattleMode)) return;
    if (st.scriptStatusBar == -2) {
        st.scriptStatusBar = FindModScriptByName("wse_inventory_status_bar_refresh");
    }
    if (st.scriptStatusBar >= 0) {
        const int64_t params[3] = {
            static_cast<int64_t>(st.centerTroopNo),
            static_cast<int64_t>(mode),
            st.isBattleMode ? 1LL : 0LL,
        };
        CallModScriptPreservingState(st.scriptStatusBar, params, 3, nullptr);
    }
}

void NotifyModWindowClosed(ListWindowState& st,
                           int32_t centerTroopNo,
                           int32_t originalMode,
                           bool committed,
                           int32_t leftTroopNo) {
    if (!g_config.use_list_inventory || IsGameUnloading()) return;
    static bool s_inWindowClosed = false;
    if (s_inWindowClosed) return;
    struct ScopedClosedGuard {
        bool& flag;
        explicit ScopedClosedGuard(bool& f) : flag(f) { flag = true; }
        ~ScopedClosedGuard() { flag = false; }
    } closedGuard(s_inWindowClosed);

    if (TryLuaWindowClosed(centerTroopNo, originalMode, committed, leftTroopNo)) return;
    if (st.scriptWindowClosed == -2) {
        st.scriptWindowClosed = FindModScriptByName("wse_inventory_window_closed");
    }
    if (st.scriptWindowClosed >= 0) {
        const int64_t params[4] = {
            static_cast<int64_t>(centerTroopNo),
            static_cast<int64_t>(originalMode),
            committed ? 1LL : 0LL,
            static_cast<int64_t>(leftTroopNo),
        };
        CallModScriptPreservingState(st.scriptWindowClosed, params, 4, nullptr);
    }
}

void RebuildCompanionList(ListWindowState& st) {
    st.companions.clear();
    MbGame* game = GetGame();
    if (!game) return;

    auto addTroop = [&](int32_t troopNo, bool forceAllowed) {
        if (troopNo < 0) return;
        for (const auto& c : st.companions) {
            if (c.troopNo == troopNo) return;
        }
        const MbTroop* t = game->getTroopSafe(troopNo);
        if (!t) return;
        bool modRestricted = false;
        if (!forceAllowed && troopNo != game->playerTroopNo()) {
            const CompanionSwitchPolicy policy = QueryModCompanionSwitchPolicy(st, troopNo, st.originalMode);
            if (policy == CompanionSwitchPolicy::Hidden) {
                return;
            }
            modRestricted = (policy == CompanionSwitchPolicy::Restricted);
        }
        CompanionEntry ce{};
        ce.troopNo       = troopNo;
        ce.level         = t->level();
        ce.name          = GetTroopDisplayName(t);
        ce.modRestricted = modRestricted;
        st.companions.push_back(std::move(ce));
    };

    addTroop(game->playerTroopNo(), true);

    if (const MbParty* party = GetMainPartySafe()) {
        const MbPartyStack* stacks = party->stacks();
        const int32_t n = party->numStacks();
        for (int32_t i = 0; i < n && stacks; ++i) {
            if (stacks[i].isPrisoner()) break;
            const int32_t tNo = stacks[i].m_troopNo;
            const MbTroop* t = game->getTroopSafe(tNo);
            if (t && t->isHero()) {
                addTroop(tNo, false);
            }
        }
    }

    if (st.wasEquipOtherMode && st.originalOtherTroopNo >= 0) {
        addTroop(st.originalOtherTroopNo, true);
    }
}

void CaptureSessionSnapshots(ListWindowState& st) {
    st.snapshots.clear();
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    MbGame* game = GetGame();
    if (!adapter || !game) return;

    auto snapTroop = [&](int32_t troopNo) {
        if (troopNo < 0 || st.snapshots.find(troopNo) != st.snapshots.end()) return;
        st.snapshots.emplace(troopNo, adapter->captureSnapshot(troopNo));
    };

    snapTroop(game->playerTroopNo());
    snapTroop(st.leftPane.troopNo);
    snapTroop(st.originalOtherTroopNo);
    for (const auto& c : st.companions) {
        snapTroop(c.troopNo);
    }
}

void RollbackAllSessionChanges(ListWindowState& st, MbInventoryWindow* win) {
    IInventoryStorageAdapter* adapter = GetActiveStorageAdapter();
    if (adapter) {
        for (const auto& kv : st.snapshots) {
            adapter->restoreSnapshot(kv.first, kv.second);
        }
    }
    st.slotUndo.rollbackAll([](void* slotsObj, int32_t slotNo, int64_t origVal) {
        RestoreOriginalMbSlot(slotsObj, slotNo, origVal);
    });
    st.tradeLedger.reset();
    st.incomingTracker.clear();
    if (win) {
        win->totalCost() = 0;
        RefreshCenterCharacterImage(st, win, st.centerTroopNo);
    }
    CloseBatchDrawer(st.leftPane);
    CloseBatchDrawer(st.rightPane);
    CancelCustomDrag(st);
    HideCapacityFullToast(st);
    st.charDragging                  = false;
    st.charDragRotated               = false;
    st.equipLmbDownSlot              = -1;
    st.leftPane.vScrollbar.dragging  = false;
    st.rightPane.vScrollbar.dragging = false;
    st.dropScrollbar.dragging        = false;
    st.dirtyRefresh = true;
}

// ===========================================================================
// Window Close, Settlement, Companion Switch & Drag Cancellation
// ===========================================================================

void CancelCustomDrag(ListWindowState& st) {
    st.dragPending       = false;
    st.customDragging    = false;
    st.dragSourceSlotIdx   = -1;
    st.dragAutoScrollAccum = 0.0f;
    HideDragVisuals(st);
}

void CloseInventoryWindowCleanly(ListWindowState& st, MbInventoryWindow* win, bool committed) {
    if (!win) return;
    const int32_t centerTroopNo = st.centerTroopNo;
    const int32_t originalMode  = st.originalMode;
    const int32_t leftTroopNo   = st.leftPane.troopNo;
    BlurAllCustomTextBoxes(st);
    CancelCustomDrag(st);
    HideCapacityFullToast(st);
    st.dragCancelledWhileHeld = false;
    ClearNativeTooltip();
    ClearHoverTooltipContext();
    RestoreNativeTooltipStyle();
    SetInventoryLeftTitleOverride("");
    SetInventoryLeftOrderedSlotsOverride(false);
    if (st.wasEquipOtherMode) {
        win->otherTroopNo() = st.originalOtherTroopNo;
    }
    const int32_t srcWin = win->sourceWindowNo();
    st.windowOpen = false;
    st.clearWidgetsOnly();
    st.clearSessionBuffers();
    if (!IsGameUnloading()) {
        NotifyModWindowClosed(st, centerTroopNo, originalMode, committed, leftTroopNo);
    }
    if (srcWin == 100) {
        using RetConvFn = void(*)();
        GamePtr<RetConvFn>(rva::mbMeetingRedirector_return)();
    } else {
        using ChangeWinFn = void(*)(void*, int32_t);
        GamePtr<ChangeWinFn>(rva::mbGameScreen_changeWindow)(GamePtr<void*>(rva::g_gameScreen), srcWin);
    }
}

void CommitAndClose(ListWindowState& st, MbInventoryWindow* win) {
    MbGame* game = GetGame();
    if (!game || !win) return;

    const int32_t net = win->totalCost();
    const int32_t playerNo = game->playerTroopNo();
    MbTroop* player = game->getTroopSafe(playerNo);
    MbTroop* merchant = (st.originalMode == kInvModeTrade) ? game->getTroopSafe(st.leftPane.troopNo) : nullptr;

    if (st.originalMode == kInvModeTrade && player && merchant) {
        if (net < 0 && (-net) > player->gold()) {
            const std::string needStr = FormatCurrencyNative(-net);
            const std::string warnMsg = FormatLoc1Str("ui_you_dont_have_value", "You don't have %s.", needStr.c_str());
            if (st.paymentText) {
                const float payMaxW = std::max(0.080f, st.paymentText->upperRight().x - 0.004f);
                FitSingleLineTextToWidget(st.paymentText, warnMsg, payMaxW, 0.0156f, 0.76f, GetAspectComp());
                st.paymentText->setTextColor(kColorPayCrimson);
                CenterWidgetTextInk(st.paymentText, true, true);
                if (st.paymentBg) st.paymentBg->show();
                st.paymentText->show();
            }
            ShowNativeMessageOkDialog(warnMsg);
            return;
        }
        if (net > 0 && net > merchant->gold()) {
            ShowNativeMerchantCantAffordDialog(win, merchant, net);
            return;
        }
        if (net < 0) {
            using RemGoldFn = void(*)(MbGame*, int32_t, int32_t);
            GamePtr<RemGoldFn>(rva::mbGame_removeGold)(game, -net, playerNo);
            merchant->gold() += (-net);
        } else if (net > 0) {
            using AddGoldFn = void(*)(MbGame*, int32_t, int32_t);
            GamePtr<AddGoldFn>(rva::mbGame_addGold)(game, net, playerNo);
            merchant->gold() = std::max(0, merchant->gold() - net);
        }
    } else if (st.originalMode == kInvModeView || st.originalMode == kInvModeEquipOther) {
        const int32_t discardCount = CountDiscardPaneItems(st);
        if (discardCount > 0) {
            ShowNativeDiscardConfirmDialog(win, discardCount);
            return;
        }
    }

    win->totalCost() = 0;
    CloseInventoryWindowCleanly(st, win, true);
}

void SwitchCenterTroop(ListWindowState& st, MbInventoryWindow* win, int32_t newTroopNo) {
    if (st.isBattleMode || newTroopNo == st.centerTroopNo) return;
    for (const auto& c : st.companions) {
        if (c.troopNo == newTroopNo) {
            if (c.modRestricted) return;
            CancelCustomDrag(st);
            st.centerTroopNo          = newTroopNo;
            st.selectedEquipSlot      = -1;
            st.equipLmbDownSlot       = -1;
            st.dropdownOpen           = false;
            st.dropScrollbar.dragging = false;
            RefreshCenterCharacterImage(st, win, st.centerTroopNo);
            st.dirtyRefresh = true;
            return;
        }
    }
}

void AutoScrollDropdownToCurrent(ListWindowState& st) {
    const int32_t totalComp = static_cast<int32_t>(st.companions.size());
    const int32_t maxVis    = GetDropdownMaxVisible(st);
    const int32_t maxScroll = std::max(0, totalComp - maxVis);
    int32_t curIdx = 0;
    for (int32_t i = 0; i < totalComp; ++i) {
        if (st.companions[static_cast<size_t>(i)].troopNo == st.centerTroopNo) {
            curIdx = i;
            break;
        }
    }
    if (curIdx < st.dropdownScroll) {
        st.dropdownScroll = curIdx;
    } else if (curIdx >= st.dropdownScroll + maxVis) {
        st.dropdownScroll = curIdx - maxVis + 1;
    }
    st.dropdownScroll = std::clamp(st.dropdownScroll, 0, maxScroll);
}

// ===========================================================================
// Per-Save Lock Sidecar Persistence (<savegame_path>.locks, e.g. sg00.sav.locks)
// ===========================================================================

std::string QuerySavegamePathAnsi(int32_t slotNo) {
    if (!g_gameBase || slotNo < 0 || slotNo > 99) return {};
    ScopedRglOutString outStr;
    using GetSavePathFn = RglString*(*)(RglString*, int32_t);
    GamePtr<GetSavePathFn>(rva::mbGetSavegamePath)(outStr.out(), slotNo);
    return outStr.toString();
}

bool AnsiPathFileExists(const std::string& ansiPath) {
    const std::wstring wPath = AnsiToWidePath(ansiPath);
    if (wPath.empty()) return false;
    const DWORD attr = GetFileAttributesW(wPath.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void LoadLockSidecarFromPath(const std::string& locksPath, ItemLockSet& lockSet) {
    lockSet.clear();
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (wPath.empty()) return;
    HANDLE h = CreateFileW(
        wPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER fileSize{};
    if (GetFileSizeEx(h, &fileSize) && fileSize.QuadPart > 0 && fileSize.QuadPart < 1024 * 1024) {
        const DWORD sz = static_cast<DWORD>(fileSize.QuadPart);
        std::string buf(sz, '\0');
        DWORD readBytes = 0;
        if (ReadFile(h, buf.data(), sz, &readBytes, nullptr)) {
            buf.resize(readBytes);
            lockSet.deserializeText(buf);
        }
    }
    CloseHandle(h);
}

void DeleteLockSidecarAtPath(const std::string& locksPath) {
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (!wPath.empty()) {
        DeleteFileW(wPath.c_str());
    }
}

void SaveOrDeleteLockSidecarAtPath(const std::string& locksPath, const ItemLockSet& lockSet) {
    const std::wstring wPath = AnsiToWidePath(locksPath);
    if (wPath.empty()) return;
    if (lockSet.empty()) {
        DeleteFileW(wPath.c_str());
        return;
    }
    const std::string data = lockSet.serializeText();
    const std::wstring tmpPath = wPath + L".tmp";
    HANDLE h = CreateFileW(
        tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const BOOL wroteOk = WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
                         written == static_cast<DWORD>(data.size());
    const BOOL flushedOk = wroteOk && FlushFileBuffers(h);
    CloseHandle(h);
    if (!flushedOk ||
        !MoveFileExW(tmpPath.c_str(), wPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
    }
}

} // namespace wse2inv::list_ui
