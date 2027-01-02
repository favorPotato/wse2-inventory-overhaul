#pragma once

#include <cassert>

#include "core/common.hpp"
#include "core/dyn_hooks.hpp"

namespace wse2inv::dyn_internal {

struct HookInstallStats {
    int ok   = 0;
    int fail = 0;

    void track(const char* label, bool installed) {
        if (installed) {
            ++ok;
        } else {
            ++fail;
            LogWarn("[FAIL] Hook install failed: %s", label);
        }
    }
};

// Enforces Single Source of Truth in dynamic mode (vanilla m_items[96] stays -1).
inline void ClearVanilla96Slots(MbTroopInventory& inv) {
    for (int i = 0; i < kVanillaMaxInvSlots; ++i) {
        inv.m_items[i] = MbItem{-1, 0};
    }
}

#if !defined(NDEBUG)
inline void AssertVanilla96Empty(const MbTroopInventory& inv, const char* context) {
    for (int i = 0; i < kVanillaMaxInvSlots; ++i) {
        if (inv.m_items[i].m_itemKindNo != -1) {
            LogWarn("[SSOT ASSERT] %s: vanilla m_items[%d] = %d (expected -1)",
                    context, i, inv.m_items[i].m_itemKindNo);
            assert(inv.m_items[i].m_itemKindNo == -1);
            break;
        }
    }
}
#else
inline void AssertVanilla96Empty(const MbTroopInventory&, const char*) {}
#endif

// Resets transient session globals (opcodes 4006/4007/4008/4011) on game unload.
void ResetTransientSessionState();

// Mid-function x64 stub installers (src/core/dyn_mid_stubs.cpp)
bool InstallCalcSpeedMidHook(HookInstallStats& stats);
void InstallSaveLoadMidHooks(HookInstallStats& stats);
void InstallUpdateHourMidHook(HookInstallStats& stats);

// Troop & inventory detour installer (src/core/dyn_troop_hooks.cpp)
void InstallDynamicTroopHooks(HookInstallStats& stats);

// Lifecycle, game, mission & refill detour installers (src/core/dyn_game_hooks.cpp)
bool InstallInvWindowOpenHook(HookInstallStats& stats);
bool InstallGameUnloadHook(HookInstallStats& stats);
void InstallDynamicGameHooks(HookInstallStats& stats, bool invOpenHooked, bool unloadHooked);

// Restores vanilla player item gain/loss chat notifications in dynamic mode.
void DisplayPlayerItemMessage(const char* locKey, int32_t itemId, int32_t count, uint32_t colorArgb);
int32_t AddNewItemsToTroopDynamic(int32_t troopNo,
                                  int32_t itemId,
                                  int32_t count,
                                  int32_t imod = 0,
                                  int32_t* outTotalUnits = nullptr);
void AddItemToPlayerDynamic(MbGame* game, int32_t itemId, int32_t imod);

} // namespace wse2inv::dyn_internal
