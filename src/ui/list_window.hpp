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

} // namespace wse2inv
