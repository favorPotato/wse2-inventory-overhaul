#include "core/dyn_hooks.hpp"
#include "core/dyn_hooks_internal.hpp"
#include "core/common.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"
#include "core/vm_opcodes.hpp"

#include <cstring>
#include <memory>
#include <string>

namespace wse2inv {

bool    g_nextLootIsChest  = false;
int32_t g_nextChestTroopNo = -1;

namespace {

StatusBarOverride g_statusBarOverride{};
LeftTitleOverride g_leftTitleOverride{};

} // namespace

namespace dyn_internal {

void ResetTransientSessionState() {
    g_statusBarOverride = {};
    g_leftTitleOverride.active = false;
    g_leftTitleOverride.text.clear();
    ++g_leftTitleOverride.generation;
    g_nextLootIsChest  = false;
    g_nextChestTroopNo = -1;
}

} // namespace dyn_internal

// ===========================================================================
// Public Phase 2 / Phase 3 Bridge Functions
// ===========================================================================

void SetInventoryStatusBarOverride(const char* text, uint32_t colorArgb) {
    if (!text || text[0] == '\0') {
        g_statusBarOverride.active = false;
        g_statusBarOverride.colorArgb = 0;
        g_statusBarOverride.text.clear();
    } else {
        g_statusBarOverride.active = true;
        g_statusBarOverride.colorArgb = colorArgb;
        g_statusBarOverride.text = text;
    }
}

StatusBarOverride GetInventoryStatusBarOverride() {
    return g_statusBarOverride;
}

void SetInventoryLeftTitleOverride(const char* text) {
    if (!text || text[0] == '\0') {
        g_leftTitleOverride.active = false;
        g_leftTitleOverride.text.clear();
    } else {
        g_leftTitleOverride.active = true;
        g_leftTitleOverride.text = text;
    }
    ++g_leftTitleOverride.generation;
}

LeftTitleOverride GetInventoryLeftTitleOverride() {
    return g_leftTitleOverride;
}

void RequestOpenInventoryChest(int32_t chestTroopNo) {
    MbGame* game = GetGame();
    if (!game) return;
    g_nextLootIsChest  = true;
    g_nextChestTroopNo = chestTroopNo;
    // Enqueue loot window (windowNo = 2, param = chestTroopNo); mbInventoryWindow::open flips m_mode = 3.
    CallGameEnqueueWindow(game, 2, chestTroopNo);
}

int32_t FindModScriptByName(const char* scriptName) {
    if (!g_gameBase || !scriptName || scriptName[0] == '\0') return -1;
    const auto* sm = GamePtr<const MbScriptManager*>(rva::g_scriptManager);
    if (!sm || !sm->m_scripts || sm->m_numScripts <= 0) return -1;
    for (int32_t i = 0; i < sm->m_numScripts; ++i) {
        const char* id = sm->m_scripts[i].m_id.c_str();
        if (std::strcmp(id, scriptName) == 0) {
            return i;
        }
    }
    return -1;
}

bool CallModScriptPreservingState(int32_t scriptNo, int32_t param1, int32_t param2, int64_t* outReg0) {
    if (!g_gameBase || scriptNo < 0) return false;
    MbGame* game = GetGame();
    if (!game) return false;

    // Heap-allocate saved state to keep stack frame tiny (0 __chkstk).
    struct SavedScriptState {
        int64_t     regs[128];
        int64_t     triggerParams[16];
        int64_t     triggerResult;
        uint8_t     scriptError;
        int32_t     skipStatement;
        std::string sregs[128];
    };
    auto saved = std::make_unique<SavedScriptState>();

    auto* regsPtr    = GamePtr<int64_t*>(rva::g_registers);
    auto* trigPtr    = GamePtr<int64_t*>(rva::g_triggerParams);
    auto* trigRes    = GamePtr<int64_t*>(rva::g_triggerResult);
    auto* scriptErr  = GamePtr<uint8_t*>(rva::g_scriptError);
    auto* skipStmt   = GamePtr<int32_t*>(rva::g_skipStatement);
    auto* sregsPtr   = GamePtr<RglString*>(rva::g_stringRegisters);

    std::memcpy(saved->regs, regsPtr, sizeof(saved->regs));
    std::memcpy(saved->triggerParams, trigPtr, sizeof(saved->triggerParams));
    saved->triggerResult = *trigRes;
    saved->scriptError   = *scriptErr;
    saved->skipStatement = *skipStmt;
    for (int i = 0; i < 128; ++i) {
        saved->sregs[i] = sregsPtr[i].c_str();
    }

    using ExecScriptFn = bool(*)(MbGame*, int32_t, int32_t, int32_t);
    const bool ok = GamePtr<ExecScriptFn>(rva::mbGame_executeScript)(game, scriptNo, param1, param2);
    if (outReg0) {
        *outReg0 = regsPtr[0];
    }

    std::memcpy(regsPtr, saved->regs, sizeof(saved->regs));
    std::memcpy(trigPtr, saved->triggerParams, sizeof(saved->triggerParams));
    *trigRes   = saved->triggerResult;
    *scriptErr = saved->scriptError;
    *skipStmt  = saved->skipStatement;
    using RglStrAssignCstrFn = RglString*(*)(RglString*, const char*);
    auto assignCstr = GamePtr<RglStrAssignCstrFn>(rva::rglString_assignCstr);
    for (int i = 0; i < 128; ++i) {
        assignCstr(&sregsPtr[i], saved->sregs[i].c_str());
    }
    return ok;
}

bool TakeOneFromDynSlot(int32_t troopNo, int32_t invIdx, MbItem& outItem) {
    TroopDynInv* dyn = GetTroopDynInv(troopNo);
    if (!dyn || invIdx < 0 || static_cast<size_t>(invIdx) >= dyn->entries.size()) return false;
    InvEntry& e = dyn->entries[static_cast<size_t>(invIdx)];
    if (e.isEmpty()) return false;
    outItem = e.toMbItem();
    e.quantity -= 1;
    if (e.quantity <= 0) {
        dyn->clearSlotInPlace(invIdx);
    }
    return true;
}

// ===========================================================================
// Feature Hook Installation (Strictly On-Demand per g_config)
// ===========================================================================

void InstallConfiguredFeatureHooks() {
    dyn_internal::HookInstallStats stats{};

    // 1. Independent switch: can_stash_horses
    if (g_config.can_stash_horses) {
        static const uint8_t kPatched[11] = { 0x83, 0xfe, 0x01, 0xeb, 0x36, 0x83, 0x79, 0x08, 0x03, 0x75, 0x30 };
        const bool ok = PatchExactBytes("mbInventoryWindow::chestHorseCheck",
                                        rva::mbInvWindow_chestHorseCheck,
                                        prolog::mbInvWindow_chestHorseCheck,
                                        kPatched, sizeof(kPatched));
        stats.track("can_stash_horses", ok);
        if (ok) LogInfo("[OK] can_stash_horses enabled");
    }

    // 2. Independent switch: disable_inventory_speed_penalty (OR dynamic speed scan)
    if (g_config.disable_inventory_speed_penalty) {
        const bool ok = InstallMidPatchJump("mbParty::calculateSpeed(skip)",
                                            rva::mbParty_calculateSpeed_invLoop,
                                            prolog::mbParty_calculateSpeed_invLoop,
                                            sizeof(prolog::mbParty_calculateSpeed_invLoop),
                                            19,
                                            g_gameBase + rva::mbParty_calculateSpeed_invResume);
        stats.track("disable_inventory_speed_penalty", ok);
        if (ok) LogInfo("[OK] disable_inventory_speed_penalty enabled (skipping tf_hero inventory scan)");
    } else if (g_config.use_dynamic_inventory) {
        dyn_internal::InstallDynamicCalcSpeedMidHook(stats);
    }

    // 3. Independent Phase 2 & 3 List UI Takeover (runs on BOTH vanilla96 and dynamic modes)
    bool invOpenHooked = false;
    bool wseExecHooked = false;
    bool unloadHooked  = false;
    if (g_config.use_list_inventory) {
        invOpenHooked = dyn_internal::InstallInvWindowOpenHook(stats);
        unloadHooked  = dyn_internal::InstallGameUnloadHook(stats);
        stats.track("Phase 2/3 List UI Hooks", InstallListUiHooks());
        wseExecHooked = InstallWseOpcodeDispatchHook();
        stats.track("mbStatement::executeWSE (4008)", wseExecHooked);
    }

    // 4. Strictly gated: when use_dynamic_inventory == 0, install ZERO dynamic storage/save/VM hooks.
    if (!g_config.use_dynamic_inventory) {
        LogInfo("use_dynamic_inventory=0: bypassing all 34 dynamic storage/save/VM hooks (100%% vanilla m_items[96] & .sav). "
                "Installed %d feature hook group(s), %d failed.", stats.ok, stats.fail);
        return;
    }

    // Categories 1..4: Save/Load, Troop/Inventory, mbGame, Mission, Refill/Discharge
    dyn_internal::InstallDynamicTroopAndGameHooks(stats, invOpenHooked, unloadHooked);

    // Category 5: Script VM Pre-Dispatch & Extended WSE Opcodes 4000..4008
    stats.track("mbStatement::execute (dynamic inv)", InstallDynamicVmExecuteHook());
    if (!wseExecHooked) {
        stats.track("mbStatement::executeWSE (4000..4008)", InstallWseOpcodeDispatchHook());
    }

    LogInfo("Dynamic inventory hooks installed: %d OK, %d FAILED", stats.ok, stats.fail);
}

} // namespace wse2inv
