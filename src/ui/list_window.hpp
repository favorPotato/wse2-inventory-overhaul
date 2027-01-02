#pragma once

#include <cstdint>

#include "core/common.hpp"

namespace wse2inv {

// Installs all Phase 2 & Phase 3 native RGL list-inventory hooks when use_list_inventory == 1.
// Safe to call in BOTH vanilla96 mode (use_dynamic_inventory == 0) and dynamic mode (== 1).
bool InstallListUiHooks();

// Lifecycle callbacks invoked from HookInventoryWindowOpen / HookUnloadGame.
void OnListWindowBeforeOpen(MbInventoryWindow* win);
void OnListWindowAfterOpen(MbInventoryWindow* win);
void OnListGameUnloaded();

// Returns true while the list inventory window is actively open.
bool IsListInventoryWindowOpen();

// Queries the active per-save lock set (.sav.locks) without lazily allocating UI state.
// Returns false if list inventory is disabled, UI state is uninitialized, or (itemId, imod) is out of range.
bool IsListItemLocked(int32_t itemId, int32_t imod);

// Returns true when troopNo is the active left-pane troop under opcode 4011 ordered-slot mode.
bool IsListOrderedLeftTroop(int32_t troopNo);

} // namespace wse2inv
