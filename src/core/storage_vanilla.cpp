#include "core/storage_adapter.hpp"
#include "core/common.hpp"
#include "core/config.hpp"

#include <algorithm>

namespace wse2inv {

int32_t ComputeVanillaTroopCapacity(const MbTroop* troop) {
    if (!troop) return 0;
    if (!troop->isHero()) {
        return 90; // Vanilla WSE2 non-hero constant (0x5a)
    }
    int32_t skl = troop->skillLevel(kSkillInvManagement);
    int32_t maxSkl = 10;
    if (g_gameBase) {
        maxSkl = *GamePtr<int32_t*>(rva::g_invMgmtMaxSkill);
        if (maxSkl < 0) maxSkl = 0;
    }
    if (skl > maxSkl) skl = maxSkl;
    // Vanilla WSE2 switch: skl 0..9 -> 30 + 6*skl (30..84); skl >= 10 -> 96 (0x60)
    if (skl >= 10) return kVanillaMaxInvSlots;
    return 30 + 6 * skl;
}

namespace {

class Vanilla96StorageAdapter final : public IInventoryStorageAdapter {
public:
    bool isDynamic() const override { return false; }

    int32_t getMaxSlots(int32_t troopNo) const override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;
        // Call native getNumInventorySlots directly when use_dynamic_inventory == 0
        if (!g_config.use_dynamic_inventory && g_gameBase) {
            using Fn = int32_t(*)(const MbTroop*);
            return GamePtr<Fn>(rva::mbTroop_getNumInventorySlots)(troop);
        }
        return ComputeVanillaTroopCapacity(troop);
    }

    int32_t getUsedSlots(int32_t troopNo) const override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        return countUsedSlots(troop, cap);
    }

    int32_t getFreeSlots(int32_t troopNo) const override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        const int32_t freeSlots = cap - countUsedSlots(troop, cap);
        return (freeSlots > 0) ? freeSlots : 0;
    }

private:
    static int32_t countUsedSlots(const MbTroop* troop, int32_t cap) {
        int32_t used = 0;
        for (int32_t i = 0; i < cap; ++i) {
            if (troop->inventory().m_items[i].isValid()) ++used;
        }
        return used;
    }

public:

    void forEachEntry(int32_t troopNo, EntryCallback fn, void* user) const override {
        if (!fn) return;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        for (int32_t i = 0; i < cap; ++i) {
            const MbItem& it = troop->inventory().m_items[i];
            if (it.isValid()) {
                fn(i, it.m_itemKindNo, it.m_itemFlags, 1, user);
            }
        }
    }

    MbItem getEquipment(int32_t troopNo, int32_t equipSlot) const override {
        if (equipSlot < 0 || equipSlot >= kNumEquipSlots) return MbItem{-1, 0};
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return MbItem{-1, 0};
        return troop->equipment().m_items[equipSlot];
    }

    int32_t addItems(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) override {
        if (itemNo < 0 || count <= 0) return 0;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;

        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        int32_t added = 0;
        for (int32_t i = 0; i < cap && added < count; ++i) {
            MbItem& slot = troop->inventory().m_items[i];
            if (!slot.isValid()) {
                slot = MbItem{itemNo, itemFlags};
                ++added;
            }
        }
        return added;
    }

    int32_t removeByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) override {
        if (itemNo < 0 || count <= 0) return 0;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;

        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        int32_t removed = 0;
        for (int32_t i = 0; i < cap && removed < count; ++i) {
            MbItem& slot = troop->inventory().m_items[i];
            if (slot.m_itemKindNo == itemNo && slot.m_itemFlags == itemFlags) {
                slot = MbItem{-1, 0};
                ++removed;
            }
        }
        return removed;
    }

    bool reorderOrderedSlot(int32_t troopNo, int32_t srcSlotIdx, int32_t dstSlotIdx,
                            int32_t* outNewSlotIdx = nullptr) override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return false;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        return ReorderOrderedVanillaInv(troop->inventory().m_items, cap, srcSlotIdx, dstSlotIdx, outNewSlotIdx);
    }

    int32_t addItemsOrdered(int32_t troopNo, int32_t itemNo, uint32_t itemFlags,
                            int32_t count, int32_t insertBeforeSlotIdx) override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        return InsertOrderedVanillaInv(troop->inventory().m_items, cap, itemNo, itemFlags, count, insertBeforeSlotIdx);
    }

    int32_t removeFromSlot(int32_t troopNo, int32_t slotIdx, int32_t count) override {
        if (slotIdx < 0 || count <= 0) return 0;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        if (slotIdx >= cap) return 0;
        MbItem& slot = troop->inventory().m_items[slotIdx];
        if (!slot.isValid()) return 0;
        slot = MbItem{-1, 0};
        return 1;
    }

    bool equipByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t equipSlot) override {
        if (itemNo < 0 || equipSlot < 0 || equipSlot >= kNumEquipSlots) return false;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return false;

        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        for (int32_t i = 0; i < cap; ++i) {
            MbItem& slot = troop->inventory().m_items[i];
            if (slot.m_itemKindNo == itemNo && slot.m_itemFlags == itemFlags) {
                const MbItem oldEquip = troop->equipment().m_items[equipSlot];
                troop->equipment().m_items[equipSlot] = slot;
                slot = oldEquip.isValid() ? oldEquip : MbItem{-1, 0};
                return true;
            }
        }
        return false;
    }

    bool unequipToInventory(int32_t troopNo, int32_t equipSlot) override {
        if (equipSlot < 0 || equipSlot >= kNumEquipSlots) return false;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return false;

        MbItem& eq = troop->equipment().m_items[equipSlot];
        if (!eq.isValid()) return false;

        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        for (int32_t i = 0; i < cap; ++i) {
            MbItem& slot = troop->inventory().m_items[i];
            if (!slot.isValid()) {
                slot = eq;
                eq = MbItem{-1, 0};
                return true;
            }
        }
        return false;
    }

    StorageSnapshot captureSnapshot(int32_t troopNo) const override {
        StorageSnapshot snap{};
        snap.troopNo = troopNo;
        snap.isDynamic = false;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (troop) {
            snap.equipment = troop->equipment();
            snap.vanillaInv = troop->inventory();
        }
        return snap;
    }

    void restoreSnapshot(int32_t troopNo, const StorageSnapshot& snap) override {
        if (snap.isDynamic) return;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return;
        troop->equipment() = snap.equipment;
        troop->inventory() = snap.vanillaInv;
    }

    float calcInventoryWeight(int32_t troopNo) const override {
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return 0.0f;
        const int32_t cap = std::min(getMaxSlots(troopNo), kVanillaMaxInvSlots);
        float total = 0.0f;
        for (int32_t i = 0; i < cap; ++i) {
            const MbItem& it = troop->inventory().m_items[i];
            if (!it.isValid()) continue;
            const MbItemKind* kind = GetItemKindSafe(it.m_itemKindNo);
            if (kind) total += kind->weight();
        }
        return total;
    }
};

Vanilla96StorageAdapter g_vanillaAdapter;

} // namespace

IInventoryStorageAdapter* GetVanillaStorageAdapter() {
    return &g_vanillaAdapter;
}

IInventoryStorageAdapter* GetActiveStorageAdapter() {
    return g_config.use_dynamic_inventory ? GetDynamicStorageAdapter() : GetVanillaStorageAdapter();
}

} // namespace wse2inv
