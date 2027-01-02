#pragma once

#include <cstdint>
#include <string>

namespace wse2inv {

// Return status for wse2_inv.callbacks.canSwitchInventoryTroop(troopNo, mode).
enum class LuaSwitchDecision : int32_t {
    Fallback   = 0,
    Hidden     = 1,
    Restricted = 2,
    Allowed    = 3,
};

// Installs WSELuaManager::doMainScript and WSELuaManager::~WSELuaManager hooks unconditionally.
// Idempotent; safe to call multiple times.
bool InstallLuaBridgeHooks();

// Lua-first dispatch for the 4 engine callbacks.
// Each returns true (or non-Fallback) when Lua took over the call, or false to fall back to MS.
LuaSwitchDecision TryLuaCanSwitchInventoryTroop(int32_t troopNo, int32_t mode);

bool TryLuaStatusBarRefresh(int32_t centerTroopNo, int32_t mode, bool isBattleMode);

bool TryLuaWindowClosed(int32_t centerTroopNo,
                        int32_t origMode,
                        bool committed,
                        int32_t leftTroopNo);

bool TryLuaItemExtraTooltip(bool isLeft,
                            int32_t troopNo,
                            int32_t slotNo,
                            int32_t itemId,
                            int32_t imod,
                            int32_t orderedRank,
                            bool& outHasExtra,
                            uint32_t& outColorArgb,
                            std::string& outText);

// Invokes wse2_inv.handlers[normalizedName](args[0..numArgs-1]) for opcode 4013.
// Silently returns false (no warnings) if Lua is not ready or the handler is missing.
bool CallLuaHandler(const char* rawName,
                    const int64_t* args,
                    int32_t numArgs,
                    bool& outHasReg0,
                    int64_t& outReg0,
                    bool& outHasS0,
                    std::string& outS0);

} // namespace wse2inv
