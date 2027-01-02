#include "core/dyn_hooks.hpp"
#include "core/dyn_hooks_internal.hpp"
#include "core/common.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/lua_bridge.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"
#include "core/vm_opcodes.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>

namespace wse2inv {

bool    g_nextLootIsChest  = false;
int32_t g_nextChestTroopNo = -1;

namespace {

StatusBarOverride        g_statusBarOverride{};
StatusBarTooltipOverride g_statusBarTooltipOverride{};
LeftTitleOverride        g_leftTitleOverride{};
LeftOrderedSlotsOverride g_leftOrderedSlotsOverride{};

} // namespace

namespace dyn_internal {

void ResetTransientSessionState() {
    g_statusBarOverride        = {};
    g_statusBarTooltipOverride = {};
    g_leftTitleOverride.active = false;
    g_leftTitleOverride.text.clear();
    ++g_leftTitleOverride.generation;
    g_leftOrderedSlotsOverride.active        = false;
    g_leftOrderedSlotsOverride.targetTroopNo = -1;
    ++g_leftOrderedSlotsOverride.generation;
    g_nextLootIsChest  = false;
    g_nextChestTroopNo = -1;
}

} // namespace dyn_internal

// ===========================================================================
// Public Phase 2 / Phase 3 Bridge Functions
// ===========================================================================

void SetInventoryStatusBarOverride(const char* text,
                                   uint32_t colorArgb,
                                   const char* rightText,
                                   uint32_t rightColorArgb,
                                   const char* centerText,
                                   uint32_t centerColorArgb) {
    const bool hasLeft   = (text && text[0] != '\0');
    const bool hasRight  = (rightText && rightText[0] != '\0');
    const bool hasCenter = (centerText && centerText[0] != '\0');
    if (!hasLeft && !hasRight && !hasCenter) {
        g_statusBarOverride = {};
    } else {
        g_statusBarOverride.active          = true;
        g_statusBarOverride.colorArgb       = colorArgb;
        g_statusBarOverride.text            = hasLeft ? text : "";
        g_statusBarOverride.rightColorArgb  = rightColorArgb;
        g_statusBarOverride.rightText       = hasRight ? rightText : "";
        g_statusBarOverride.centerColorArgb = centerColorArgb;
        g_statusBarOverride.centerText      = hasCenter ? centerText : "";
    }
}

StatusBarOverride GetInventoryStatusBarOverride() {
    return g_statusBarOverride;
}

void SetInventoryStatusBarTooltipOverride(const char* section1,
                                          const char* section2,
                                          const char* section3,
                                          const char* section4) {
    g_statusBarTooltipOverride = {};
    const char* inputs[4] = { section1, section2, section3, section4 };
    for (const char* s : inputs) {
        if (s && s[0] != '\0') {
            g_statusBarTooltipOverride.sections.emplace_back(s);
        }
    }
    g_statusBarTooltipOverride.active = !g_statusBarTooltipOverride.sections.empty();
}

StatusBarTooltipOverride GetInventoryStatusBarTooltipOverride() {
    return g_statusBarTooltipOverride;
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

void SetInventoryLeftOrderedSlotsOverride(bool enabled, int32_t targetTroopNo) {
    g_leftOrderedSlotsOverride.active        = enabled;
    g_leftOrderedSlotsOverride.targetTroopNo = enabled ? targetTroopNo : -1;
    ++g_leftOrderedSlotsOverride.generation;
}

LeftOrderedSlotsOverride GetInventoryLeftOrderedSlotsOverride() {
    return g_leftOrderedSlotsOverride;
}

bool IsPreOpenOrderedNoMergeTroop(int32_t troopNo) {
    return troopNo >= 0 &&
           g_leftOrderedSlotsOverride.active &&
           g_leftOrderedSlotsOverride.targetTroopNo == troopNo;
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

struct ScopedModVmStateGuard::SavedState {
    int64_t     regs[128];
    int64_t     triggerParams[16];
    int64_t     triggerResult;
    uint8_t     scriptError;
    int32_t     skipStatement;
    std::string sregs[128];
};

ScopedModVmStateGuard::ScopedModVmStateGuard() {
    if (!g_gameBase) return;

    saved_ = std::make_unique<SavedState>();
    auto* regsPtr   = GamePtr<int64_t*>(rva::g_registers);
    auto* trigPtr   = GamePtr<int64_t*>(rva::g_triggerParams);
    auto* trigRes   = GamePtr<int64_t*>(rva::g_triggerResult);
    auto* scriptErr = GamePtr<uint8_t*>(rva::g_scriptError);
    auto* skipStmt  = GamePtr<int32_t*>(rva::g_skipStatement);
    auto* sregsPtr  = GamePtr<RglString*>(rva::g_stringRegisters);

    std::memcpy(saved_->regs, regsPtr, sizeof(saved_->regs));
    std::memcpy(saved_->triggerParams, trigPtr, sizeof(saved_->triggerParams));
    saved_->triggerResult = *trigRes;
    saved_->scriptError   = *scriptErr;
    saved_->skipStatement = *skipStmt;
    for (int i = 0; i < 128; ++i) {
        saved_->sregs[i] = sregsPtr[i].c_str();
    }
    *scriptErr = 0;
    *skipStmt  = 0;
}

ScopedModVmStateGuard::~ScopedModVmStateGuard() {
    if (!saved_ || !g_gameBase) return;

    auto* regsPtr   = GamePtr<int64_t*>(rva::g_registers);
    auto* trigPtr   = GamePtr<int64_t*>(rva::g_triggerParams);
    auto* trigRes   = GamePtr<int64_t*>(rva::g_triggerResult);
    auto* scriptErr = GamePtr<uint8_t*>(rva::g_scriptError);
    auto* skipStmt  = GamePtr<int32_t*>(rva::g_skipStatement);
    auto* sregsPtr  = GamePtr<RglString*>(rva::g_stringRegisters);

    std::memcpy(regsPtr, saved_->regs, sizeof(saved_->regs));
    std::memcpy(trigPtr, saved_->triggerParams, sizeof(saved_->triggerParams));
    *trigRes   = saved_->triggerResult;
    *scriptErr = saved_->scriptError;
    *skipStmt  = saved_->skipStatement;
    using RglStrAssignCstrFn = RglString*(*)(RglString*, const char*);
    auto assignCstr = GamePtr<RglStrAssignCstrFn>(rva::rglString_assignCstr);
    for (int i = 0; i < 128; ++i) {
        if (std::strcmp(sregsPtr[i].c_str(), saved_->sregs[i].c_str()) != 0) {
            assignCstr(&sregsPtr[i], saved_->sregs[i].c_str());
        }
    }
}

bool CallModScriptPreservingState(int32_t scriptNo,
                                  const int64_t* params,
                                  int32_t numParams,
                                  int64_t* outReg0,
                                  std::string* outS0) {
    if (!g_gameBase || scriptNo < 0) return false;
    if (!GetGame()) return false;
    auto* sm = GamePtr<MbScriptManager*>(rva::g_scriptManager);
    if (!sm || !sm->m_scripts || scriptNo >= sm->m_numScripts) return false;

    constexpr int32_t kMaxScriptParams = 32;
    int64_t localParams[kMaxScriptParams]{};
    int32_t clampedNumParams = 0;
    if (params && numParams > 0) {
        clampedNumParams = std::min(numParams, kMaxScriptParams);
        std::memcpy(localParams, params, static_cast<size_t>(clampedNumParams) * sizeof(int64_t));
    }

    ScopedModVmStateGuard vmGuard;
    auto* regsPtr  = GamePtr<int64_t*>(rva::g_registers);
    auto* sregsPtr = GamePtr<RglString*>(rva::g_stringRegisters);

    using ExecStmtBlockFn = bool(*)(void*, int32_t, int32_t, int32_t, int64_t*, void*);
    const bool ok = GamePtr<ExecStmtBlockFn>(rva::mbStatementBlock_execute)(
        sm->m_scripts[scriptNo].statementBlock(),
        0x200000,
        0,
        clampedNumParams,
        localParams,
        nullptr);
    if (outReg0) {
        *outReg0 = regsPtr[0];
    }
    if (outS0) {
        *outS0 = sregsPtr[0].c_str();
    }
    return ok;
}

bool CallModScriptPreservingState(int32_t scriptNo, int32_t param1, int32_t param2, int64_t* outReg0) {
    const int64_t params[2] = { static_cast<int64_t>(param1), static_cast<int64_t>(param2) };
    return CallModScriptPreservingState(scriptNo, params, 2, outReg0);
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

    // 0. Unconditional thin executeWSE dispatch (4009/4013 always active; 4008/4010/4011 gated on
    //    use_list_inventory; 4000..4007/4012 gated on use_dynamic_inventory) and Lua bridge hooks.
    stats.track("mbStatement::executeWSE", InstallWseOpcodeDispatchHook());
    stats.track("WSELuaManager (lua_bridge)", InstallLuaBridgeHooks());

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

    // 2. Independent switch: disable_inventory_speed_penalty (0=vanilla, 1=bypass all, 2=bypass main party)
    if (g_config.disable_inventory_speed_penalty == 1) {
        const bool ok = InstallMidPatchJump("mbParty::calculateSpeed(skip)",
                                            rva::mbParty_calculateSpeed_invLoop,
                                            prolog::mbParty_calculateSpeed_invLoop,
                                            sizeof(prolog::mbParty_calculateSpeed_invLoop),
                                            19,
                                            g_gameBase + rva::mbParty_calculateSpeed_invResume);
        stats.track("disable_inventory_speed_penalty", ok);
        if (ok) LogInfo("[OK] disable_inventory_speed_penalty=1 enabled (skipping all parties)");
    } else if (g_config.disable_inventory_speed_penalty == 2 || g_config.use_dynamic_inventory) {
        dyn_internal::InstallCalcSpeedMidHook(stats);
        if (g_config.disable_inventory_speed_penalty == 2) {
            LogInfo("[OK] disable_inventory_speed_penalty=2 enabled (skipping player main party only)");
        }
    }

    // 3. Independent Phase 2 & 3 List UI Takeover (runs on BOTH vanilla96 and dynamic modes)
    bool invOpenHooked = false;
    bool unloadHooked  = false;
    if (g_config.use_list_inventory) {
        invOpenHooked = dyn_internal::InstallInvWindowOpenHook(stats);
        unloadHooked  = dyn_internal::InstallGameUnloadHook(stats);
        stats.track("Phase 2/3 List UI Hooks", InstallListUiHooks());
    }

    // 4. Strictly gated: when use_dynamic_inventory == 0, install ZERO dynamic storage/save/VM hooks.
    if (!g_config.use_dynamic_inventory) {
        LogInfo("use_dynamic_inventory=0: bypassing all dynamic storage/save/vanilla-VM hooks (100%% vanilla m_items[96] & .sav). "
                "Installed %d feature hook group(s), %d failed.", stats.ok, stats.fail);
        return;
    }

    // Categories 1..4: Save/Load, Troop/Inventory, mbGame, Mission, Refill/Discharge
    dyn_internal::InstallDynamicTroopAndGameHooks(stats, invOpenHooked, unloadHooked);

    // Category 5: Script VM Pre-Dispatch for vanilla inventory opcodes
    stats.track("mbStatement::execute (dynamic inv)", InstallDynamicVmExecuteHook());

    LogInfo("Dynamic inventory hooks installed: %d OK, %d FAILED", stats.ok, stats.fail);
}

} // namespace wse2inv
