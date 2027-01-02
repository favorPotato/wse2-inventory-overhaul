#pragma once

#include <cstdint>
#include <vector>

#include "core/game_types.hpp"
#include "core/inv_core_logic.hpp"

namespace wse2inv {

// Atomic session snapshot for Cancel / Reset rollback in mbInventoryWindow (Spec 3.1 & 4.2).
struct StorageSnapshot {
    int32_t               troopNo    = -1;
    bool                  isDynamic  = false;
    MbTroopEquipment      equipment{};
    MbTroopInventory      vanillaInv{};
    std::vector<InvEntry> dynamicEntries;
};

// Thin dual-track storage abstraction consumed by Phase 2 UI (Spec 3.1).
// Guarantees UI layer never touches m_items[96] or g_troopInventories directly.
class IInventoryStorageAdapter {
public:
    using EntryCallback = void(*)(int32_t slotIdx, int32_t itemNo, uint32_t itemFlags, int32_t quantity, void* user);

    virtual ~IInventoryStorageAdapter() = default;

    virtual bool    isDynamic() const = 0;
    virtual int32_t getMaxSlots(int32_t troopNo) const = 0;
    virtual int32_t getUsedSlots(int32_t troopNo) const = 0;
    virtual int32_t getFreeSlots(int32_t troopNo) const = 0;

    // Enumerates all non-empty inventory slots (0-based inventory index).
    virtual void forEachEntry(int32_t troopNo, EntryCallback fn, void* user) const = 0;

    template <typename Fn>
    void forEachEntry(int32_t troopNo, Fn&& fn) const {
        struct Trampoline {
            Fn* f;
            static void call(int32_t slot, int32_t itemNo, uint32_t flags, int32_t qty, void* u) {
                (*static_cast<Trampoline*>(u)->f)(slot, itemNo, flags, qty);
            }
        };
        Trampoline t{&fn};
        forEachEntry(troopNo, &Trampoline::call, &t);
    }

    virtual MbItem getEquipment(int32_t troopNo, int32_t equipSlot) const = 0;

    // Adds up to count items. Returns actual number added (may be clamped by free slots in vanilla96 mode).
    virtual int32_t addItems(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) = 0;

    // Removes up to count items matching exact 64-bit key (itemNo, itemFlags). Returns actual removed.
    virtual int32_t removeByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) = 0;

    // Ordered-slot operations (opcode 4011 left-pane ordered mode).
    virtual bool reorderOrderedSlot(int32_t troopNo, int32_t srcSlotIdx, int32_t dstSlotIdx,
                                    int32_t* outNewSlotIdx = nullptr) = 0;
    virtual int32_t addItemsOrdered(int32_t troopNo, int32_t itemNo, uint32_t itemFlags,
                                    int32_t count, int32_t insertBeforeSlotIdx) = 0;
    virtual int32_t removeFromSlot(int32_t troopNo, int32_t slotIdx, int32_t count) = 0;

    // Equips 1 item matching exact (itemNo, itemFlags) from troop's inventory into equipSlot (0..9).
    // Any previously equipped item in equipSlot is returned to troop's inventory.
    // Returns true on success.
    virtual bool equipByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t equipSlot) = 0;

    // Unequips equipSlot (0..9) into troop's inventory. Returns true on success (false if empty or no space).
    virtual bool unequipToInventory(int32_t troopNo, int32_t equipSlot) = 0;

    // Session rollback snapshot
    virtual StorageSnapshot captureSnapshot(int32_t troopNo) const = 0;
    virtual void restoreSnapshot(int32_t troopNo, const StorageSnapshot& snap) = 0;

    // Computes total inventory weight (accounting for stack_consumables_by_unit 1/M scaling).
    virtual float calcInventoryWeight(int32_t troopNo) const = 0;
};

// Shared dynamic storage state & metadata helpers (used by dyn_hooks & vm_opcodes)
extern std::vector<TroopDynInv> g_troopInventories;
extern TroopDynInv              g_missionStartingInventory;

struct TroopStoragePair {
    MbTroop*     troop = nullptr;
    TroopDynInv* dyn   = nullptr;
    explicit operator bool() const { return troop != nullptr && dyn != nullptr; }
};

void EnsureTroopInventoriesSized(int32_t numTroops);
void ClearAllTroopInventories();
TroopDynInv* GetTroopDynInv(int32_t troopNo);
TroopStoragePair ResolveTroopStorage(MbGame* game, int32_t troopNo);
TroopDynInv* ResolveDynInvFromTroopPtr(const MbTroop* troop, int32_t* outTroopNo = nullptr);
TroopDynInv* ResolveDynInvFromInventoryPtr(const MbTroopInventory* invPtr, int32_t* outTroopNo = nullptr);

// Queries live engine MbItemKind / MbItem metadata for an item.
ItemMeta QueryEngineItemMeta(int32_t itemId, uint32_t itemFlags);
float CalcEngineEntryUnitWeight(const MbItemKind* kind, const InvEntry& e, bool stackConsumablesByUnit);

// Returns the active adapter based on g_config.use_dynamic_inventory.
IInventoryStorageAdapter* GetActiveStorageAdapter();
IInventoryStorageAdapter* GetVanillaStorageAdapter();
IInventoryStorageAdapter* GetDynamicStorageAdapter();

// Native vanilla slot capacity helper (never hardcoded; mirrors mbTroop::getNumInventorySlots).
int32_t ComputeVanillaTroopCapacity(const MbTroop* troop);

} // namespace wse2inv
