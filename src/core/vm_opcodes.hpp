#pragma once

#include <cstdint>

namespace wse2inv {

// New WSE2 inventory opcodes (safe reserved range 4000..4013)
// 4000..4007 and 4012 require use_dynamic_inventory == 1;
// 4008, 4010 & 4011 require use_list_inventory == 1;
// 4009 and 4013 are active unconditionally.
constexpr uint32_t kOpTroopInvSlotGetQuantity       = 4000;
constexpr uint32_t kOpTroopInvSlotSetQuantity       = 4001;
constexpr uint32_t kOpTroopInvSlotAddQuantity       = 4002;
constexpr uint32_t kOpTroopMoveSlotItem             = 4003;
constexpr uint32_t kOpTroopCopyInventory            = 4004;
constexpr uint32_t kOpTroopFindItemSlot             = 4005;
constexpr uint32_t kOpChangeScreenInventoryChest    = 4006;
constexpr uint32_t kOpSetInventoryStatusBarText     = 4007;
constexpr uint32_t kOpSetInventoryLeftTitle         = 4008;
constexpr uint32_t kOpWseInvGetConfig               = 4009;
constexpr uint32_t kOpWseInvIsItemLocked            = 4010;
constexpr uint32_t kOpSetInventoryLeftOrderedSlots  = 4011;
constexpr uint32_t kOpSetInventoryStatusBarTooltip  = 4012;
constexpr uint32_t kOpWseInvLuaCall                 = 4013;

// Installs mbStatement::execute (vanilla inventory pre-dispatch for dynamic mode).
bool InstallDynamicVmExecuteHook();

// Installs mbStatement::executeWSE unconditionally (4009/4013 always active; 4008/4010/4011
// gated on use_list_inventory; 4000..4007/4012 gated on use_dynamic_inventory).
// Safe to call multiple times (idempotent).
bool InstallWseOpcodeDispatchHook();

} // namespace wse2inv
