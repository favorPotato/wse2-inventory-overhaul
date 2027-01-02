#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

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
    bool        active          = false;
    uint32_t    colorArgb       = 0; // 0 = engine default parchment text color
    std::string text;
    uint32_t    rightColorArgb  = 0; // 0 = engine default parchment text color
    std::string rightText;
    uint32_t    centerColorArgb = 0; // 0 = engine default parchment text color
    std::string centerText;
};

void SetInventoryStatusBarOverride(const char* text,
                                   uint32_t colorArgb,
                                   const char* rightText = nullptr,
                                   uint32_t rightColorArgb = 0,
                                   const char* centerText = nullptr,
                                   uint32_t centerColorArgb = 0);
StatusBarOverride GetInventoryStatusBarOverride();

// Status bar custom tooltip state (driven by opcode 4012 wse_inv_set_status_bar_tooltip)
struct StatusBarTooltipOverride {
    bool                     active = false;
    std::vector<std::string> sections;
};

void SetInventoryStatusBarTooltipOverride(const char* section1,
                                          const char* section2 = nullptr,
                                          const char* section3 = nullptr,
                                          const char* section4 = nullptr);
StatusBarTooltipOverride GetInventoryStatusBarTooltipOverride();

// Left-pane title override (driven by opcode 4008 set_inventory_left_title; active whenever use_list_inventory == 1)
struct LeftTitleOverride {
    bool        active     = false;
    uint32_t    generation = 0;
    std::string text;
};

void SetInventoryLeftTitleOverride(const char* text);
LeftTitleOverride GetInventoryLeftTitleOverride();

// Left-pane ordered-slots override (driven by opcode 4011; active whenever use_list_inventory == 1)
struct LeftOrderedSlotsOverride {
    bool     active        = false;
    int32_t  targetTroopNo = -1; // optional pre-open troop exempted from dynamic add/compact merging
    uint32_t generation    = 0;
};

void SetInventoryLeftOrderedSlotsOverride(bool enabled, int32_t targetTroopNo = -1);
LeftOrderedSlotsOverride GetInventoryLeftOrderedSlotsOverride();
bool IsPreOpenOrderedNoMergeTroop(int32_t troopNo);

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
                                  int64_t* outReg0 = nullptr,
                                  std::string* outS0 = nullptr);

// Returns true while mbGame::unload is executing (so UI close hooks can suppress
// gameplay callbacks during full game/save teardown).
bool IsGameUnloading();

// Helper: take 1 item from a dynamic inventory slot (decrements quantity; clears in-place at 0).
bool TakeOneFromDynSlot(int32_t troopNo, int32_t invIdx, MbItem& outItem);

// ---------------------------------------------------------------------------
// Feature Hook Installation (strictly gated by g_config!)
// ---------------------------------------------------------------------------

// Installs unconditional executeWSE dispatch (4009/4013 always active; 4008/4010/4011 gated
// on use_list_inventory; 4000..4007/4012 gated on use_dynamic_inventory), independent
// rule hooks (can_stash_horses, disable_inventory_speed_penalty), list UI hooks,
// and ONLY installs the dynamic inventory + .sav + vanilla VM hooks when
// g_config.use_dynamic_inventory == true.
void InstallConfiguredFeatureHooks();

} // namespace wse2inv
