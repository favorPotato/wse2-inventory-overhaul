#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "core/game_types.hpp"

namespace wse2inv {

// Zero-register-pollution RAII guard for Warband VM global state:
// Saves/restores reg0..reg127, s0..s127, m_triggerParams[16], g_triggerResult,
// g_scriptError, and g_skipStatement across synchronous script/Lua callbacks.
// Saved buffer is heap-allocated to keep stack frames tiny (0 __chkstk).
class ScopedModVmStateGuard {
public:
    ScopedModVmStateGuard();
    ~ScopedModVmStateGuard();

    ScopedModVmStateGuard(const ScopedModVmStateGuard&)            = delete;
    ScopedModVmStateGuard& operator=(const ScopedModVmStateGuard&) = delete;
    ScopedModVmStateGuard(ScopedModVmStateGuard&&)                 = delete;
    ScopedModVmStateGuard& operator=(ScopedModVmStateGuard&&)      = delete;

private:
    struct SavedState;
    std::unique_ptr<SavedState> saved_;
};

// ---------------------------------------------------------------------------
// Phase 2 / Phase 3 Extension & UI Bridge APIs
// ---------------------------------------------------------------------------

// Status bar custom text state (driven by opcode 4007 set_inventory_status_bar_text)
struct StatusBarOverride {
    bool        active    = false;
    uint32_t    colorArgb = 0; // 0 = engine default parchment text color
    std::string text;
};

void SetInventoryStatusBarOverride(const char* text, uint32_t colorArgb);
StatusBarOverride GetInventoryStatusBarOverride();

// Left-pane title override (driven by opcode 4008 set_inventory_left_title; active whenever use_list_inventory == 1)
struct LeftTitleOverride {
    bool        active     = false;
    uint32_t    generation = 0;
    std::string text;
};

void SetInventoryLeftTitleOverride(const char* text);
LeftTitleOverride GetInventoryLeftTitleOverride();

// One-shot flag consumed in mbInventoryWindow::open for opcode 4006 (change_screen_inventory_chest)
extern bool    g_nextLootIsChest;
extern int32_t g_nextChestTroopNo;

void RequestOpenInventoryChest(int32_t chestTroopNo);

// Looks up a script index in g_scriptManager by exact name (returns -1 if not defined).
int32_t FindModScriptByName(const char* scriptName);

// Zero-register-pollution callback invokers:
// Save and restore reg0..reg127, s0..s127, m_triggerParams[16], g_triggerResult,
// g_scriptError, and g_skipStatement across synchronous script execution.
bool CallModScriptPreservingState(int32_t scriptNo,
                                  int32_t param1,
                                  int32_t param2,
                                  int64_t* outReg0 = nullptr);
bool CallModScriptPreservingState(int32_t scriptNo,
                                  const int64_t* params,
                                  int32_t numParams,
                                  int64_t* outReg0 = nullptr);

// Helper: take 1 item from a dynamic inventory slot (decrements quantity; clears in-place at 0).
bool TakeOneFromDynSlot(int32_t troopNo, int32_t invIdx, MbItem& outItem);

// ---------------------------------------------------------------------------
// Feature Hook Installation (strictly gated by g_config!)
// ---------------------------------------------------------------------------

// Installs independent rule hooks (can_stash_horses, disable_inventory_speed_penalty),
// list UI hooks (including thin executeWSE 4008 dispatch when use_list_inventory == 1),
// and ONLY installs the 34 dynamic inventory + .sav + VM opcode hooks when
// g_config.use_dynamic_inventory == true.
void InstallConfiguredFeatureHooks();

} // namespace wse2inv
