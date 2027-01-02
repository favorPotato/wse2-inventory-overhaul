#include "core/storage_adapter.hpp"
#include "core/common.hpp"
#include "core/config.hpp"

namespace wse2inv {

std::vector<TroopDynInv> g_troopInventories;
TroopDynInv              g_missionStartingInventory;

void EnsureTroopInventoriesSized(int32_t numTroops) {
    if (numTroops <= 0) return;
    if (g_troopInventories.size() < static_cast<size_t>(numTroops)) {
        g_troopInventories.resize(static_cast<size_t>(numTroops));
    }
}

void ClearAllTroopInventories() {
    g_troopInventories.clear();
    g_missionStartingInventory.clear();
}

TroopDynInv* GetTroopDynInv(int32_t troopNo) {
    if (troopNo < 0) return nullptr;
    if (static_cast<size_t>(troopNo) >= g_troopInventories.size()) {
        MbGame* game = GetGame();
        const int32_t n = game ? game->numTroops() : 0;
        if (troopNo < n) {
            g_troopInventories.resize(static_cast<size_t>(n));
        } else {
            return nullptr;
        }
    }
    return &g_troopInventories[static_cast<size_t>(troopNo)];
}

TroopStoragePair ResolveTroopStorage(MbGame* game, int32_t troopNo) {
    if (!game) return {};
    return TroopStoragePair{game->getTroopSafe(troopNo), GetTroopDynInv(troopNo)};
}

TroopDynInv* ResolveDynInvFromTroopPtr(const MbTroop* troop, int32_t* outTroopNo) {
    if (outTroopNo) *outTroopNo = -1;
    MbGame* game = GetGame();
    if (!game || !troop) return nullptr;
    const int32_t no = game->resolveTroopNo(troop);
    if (no < 0) return nullptr;
    if (outTroopNo) *outTroopNo = no;
    return GetTroopDynInv(no);
}

TroopDynInv* ResolveDynInvFromInventoryPtr(const MbTroopInventory* invPtr, int32_t* outTroopNo) {
    if (outTroopNo) *outTroopNo = -1;
    if (!invPtr) return nullptr;

    // Check mbMission::m_startingInventory (+0xc8) first
    MbMission* mission = GetMission();
    if (mission && invPtr == &mission->startingInventory()) {
        return &g_missionStartingInventory;
    }

    // Check mbTroop::m_inventory (+0x1a0)
    if (reinterpret_cast<uintptr_t>(invPtr) < 0x1a0U) return nullptr;
    const auto* troop = reinterpret_cast<const MbTroop*>(
        reinterpret_cast<const uint8_t*>(invPtr) - 0x1a0U);
    return ResolveDynInvFromTroopPtr(troop, outTroopNo);
}

ItemMeta QueryEngineItemMeta(int32_t itemId, uint32_t itemFlags) {
    ItemMeta meta{};
    const MbItemKind* kind = GetItemKindSafe(itemId);
    if (!kind) return meta;

    meta.properties = kind->properties();
    meta.itemType   = kind->itemType();
    meta.weight     = kind->weight();

    MbItem tmp{itemId, itemFlags};
    meta.maxHitPoints = CallItemGetMaxHitPoints(&tmp);
    meta.maxAmmo      = CallItemGetMaxAmmo(&tmp);
    meta.value        = CallItemGetValue(&tmp);
    return meta;
}

float CalcEngineEntryUnitWeight(const MbItemKind* kind, const InvEntry& e, bool stackConsumablesByUnit) {
    if (!kind) return 0.0f;
    float unitW = kind->weight();
    if (stackConsumablesByUnit && (kind->properties() & kItpConsumable) != 0ULL) {
        MbItem tmp = e.toMbItem();
        const int32_t maxA = CallItemGetMaxAmmo(&tmp);
        if (maxA > 0) {
            unitW /= static_cast<float>(maxA);
        }
    }
    return unitW;
}

namespace {

class DynamicStorageAdapter final : public IInventoryStorageAdapter {
public:
    bool isDynamic() const override { return true; }

    int32_t getMaxSlots(int32_t troopNo) const override {
        MbGame* game = GetGame();
        const MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        const int32_t vanillaCap = ComputeVanillaTroopCapacity(troop);
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        return inv ? inv->getCapacity(vanillaCap) : vanillaCap;
    }

    int32_t getUsedSlots(int32_t troopNo) const override {
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        return inv ? inv->getUsedSlots() : 0;
    }

    int32_t getFreeSlots(int32_t troopNo) const override {
        MbGame* game = GetGame();
        const MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        const int32_t vanillaCap = ComputeVanillaTroopCapacity(troop);
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        return inv ? inv->getFreeSlots(vanillaCap) : kDynamicFreeBuffer;
    }

    void forEachEntry(int32_t troopNo, EntryCallback fn, void* user) const override {
        if (!fn) return;
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv) return;
        for (size_t i = 0; i < inv->entries.size(); ++i) {
            const InvEntry& e = inv->entries[i];
            if (!e.isEmpty()) {
                fn(static_cast<int32_t>(i), e.item_id, e.item_flags, e.quantity, user);
            }
        }
    }

    MbItem getEquipment(int32_t troopNo, int32_t equipSlot) const override {
        if (equipSlot < 0 || equipSlot >= kNumEquipSlots) return MbItem{-1, 0};
        MbGame* game = GetGame();
        const MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (!troop) return MbItem{-1, 0};
        return troop->equipment().m_items[equipSlot];
    }

    int32_t addItems(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) override {
        if (itemNo < 0 || count <= 0) return 0;
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv) return 0;
        const int32_t slot = inv->addItems(itemNo, itemFlags, count, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        return (slot >= 0) ? count : 0;
    }

    int32_t removeByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t count) override {
        if (itemNo < 0 || count <= 0) return 0;
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv) return 0;
        return inv->removeByExactKey(itemNo, itemFlags, count);
    }

    bool reorderOrderedSlot(int32_t troopNo, int32_t srcSlotIdx, int32_t dstSlotIdx,
                            int32_t* outNewSlotIdx = nullptr) override {
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        return inv ? ReorderOrderedDynInv(*inv, srcSlotIdx, dstSlotIdx, outNewSlotIdx) : false;
    }

    int32_t addItemsOrdered(int32_t troopNo, int32_t itemNo, uint32_t itemFlags,
                            int32_t count, int32_t insertBeforeSlotIdx) override {
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv) return 0;
        return InsertOrderedDynInv(*inv, itemNo, itemFlags, count, insertBeforeSlotIdx,
                                   QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }

    int32_t removeFromSlot(int32_t troopNo, int32_t slotIdx, int32_t count) override {
        if (slotIdx < 0 || count <= 0) return 0;
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv || static_cast<size_t>(slotIdx) >= inv->entries.size()) return 0;
        InvEntry& e = inv->entries[static_cast<size_t>(slotIdx)];
        if (e.isEmpty()) return 0;
        const int32_t taken = (count < e.quantity) ? count : e.quantity;
        e.quantity -= taken;
        if (e.quantity <= 0) {
            inv->clearSlotInPlace(slotIdx);
        }
        return taken;
    }

    bool equipByExactKey(int32_t troopNo, int32_t itemNo, uint32_t itemFlags, int32_t equipSlot) override {
        if (itemNo < 0 || equipSlot < 0 || equipSlot >= kNumEquipSlots) return false;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!troop || !inv) return false;

        // Remove 1 item matching exact 64-bit key (preserving full 32-bit itemFlags!)
        if (inv->removeByExactKey(itemNo, itemFlags, 1) < 1) {
            return false;
        }
        const MbItem displaced = troop->equipment().m_items[equipSlot];
        troop->equipment().m_items[equipSlot] = MbItem{itemNo, itemFlags};
        if (displaced.isValid()) {
            inv->addItems(displaced.m_itemKindNo, displaced.m_itemFlags, 1,
                          QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        }
        return true;
    }

    bool unequipToInventory(int32_t troopNo, int32_t equipSlot) override {
        if (equipSlot < 0 || equipSlot >= kNumEquipSlots) return false;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!troop || !inv) return false;

        MbItem& eq = troop->equipment().m_items[equipSlot];
        if (!eq.isValid()) return false;
        inv->addItems(eq.m_itemKindNo, eq.m_itemFlags, 1,
                      QueryEngineItemMeta, g_config.stack_consumables_by_unit);
        eq = MbItem{-1, 0};
        return true;
    }

    StorageSnapshot captureSnapshot(int32_t troopNo) const override {
        StorageSnapshot snap{};
        snap.troopNo = troopNo;
        snap.isDynamic = true;
        MbGame* game = GetGame();
        const MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (troop) {
            snap.equipment = troop->equipment();
        }
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (inv) {
            snap.dynamicEntries = inv->entries;
        }
        return snap;
    }

    void restoreSnapshot(int32_t troopNo, const StorageSnapshot& snap) override {
        if (!snap.isDynamic) return;
        MbGame* game = GetGame();
        MbTroop* troop = game ? game->getTroopSafe(troopNo) : nullptr;
        if (troop) {
            troop->equipment() = snap.equipment;
        }
        TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (inv) {
            inv->entries = snap.dynamicEntries;
        }
    }

    float calcInventoryWeight(int32_t troopNo) const override {
        const TroopDynInv* inv = GetTroopDynInv(troopNo);
        if (!inv) return 0.0f;
        float total = 0.0f;
        for (const auto& e : inv->entries) {
            if (e.isEmpty()) continue;
            const MbItemKind* kind = GetItemKindSafe(e.item_id);
            if (!kind) continue;
            const float unitW = CalcEngineEntryUnitWeight(kind, e, g_config.stack_consumables_by_unit);
            total += unitW * static_cast<float>(e.quantity);
        }
        return total;
    }
};

DynamicStorageAdapter g_dynamicAdapter;

} // namespace

IInventoryStorageAdapter* GetDynamicStorageAdapter() {
    return &g_dynamicAdapter;
}

} // namespace wse2inv
