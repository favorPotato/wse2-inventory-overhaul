#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <unordered_map>
#include <vector>

#include "core/game_types.hpp"

namespace wse2inv {

// Negative sentinel written at the start of each troop's inventory block in .sav v1.
// Guaranteed < -1 so it never collides with legacy m_itemKindNo >= -1.
constexpr int32_t kSaveMagicV1 = -0x57495631; // -("WIV1")

// Wire-only internal flag on itp_consumable item_flags in V1 .sav (bit 23, unused by WSE2):
// set when serialized under stack_consumables_by_unit == 1, stripped immediately on load
// so V1 saves migrate losslessly in both directions (0 <-> 1) without altering the 12B layout.
constexpr uint32_t kSaveV1FlagUnitStacked = 0x00800000U;

// Hard sanity bounds preventing OOM crashes on corrupted saves or bogus script slot indices.
constexpr uint32_t kMaxSaveEntriesPerTroop = (1U << 20);
constexpr int32_t  kMaxDynamicSlotIndex    = (1 << 20);

inline int32_t SaturatingAddI32(int32_t cur, int32_t delta) {
    const int64_t sum = static_cast<int64_t>(cur) + static_cast<int64_t>(delta);
    if (sum <= 0) return 0;
    if (sum > std::numeric_limits<int32_t>::max()) return std::numeric_limits<int32_t>::max();
    return static_cast<int32_t>(sum);
}

inline int32_t SaturatingMulI32(int32_t a, int32_t b) {
    if (a <= 0 || b <= 0) return 0;
    const int64_t prod = static_cast<int64_t>(a) * static_cast<int64_t>(b);
    if (prod > std::numeric_limits<int32_t>::max()) return std::numeric_limits<int32_t>::max();
    return static_cast<int32_t>(prod);
}

// Exact 12-byte compact dynamic inventory entry.
struct InvEntry {
    int32_t  item_id    = -1;
    uint32_t item_flags = 0;
    int32_t  quantity   = 0;

    bool isEmpty() const { return item_id < 0 || quantity <= 0; }
    MbItem toMbItem() const {
        return isEmpty() ? MbItem{-1, 0} : MbItem{item_id, item_flags};
    }
    uint8_t getModifier() const {
        const uint8_t m = static_cast<uint8_t>((item_flags >> 24) & 0xFFU);
        return (m < kImodMaxCount) ? m : 0U;
    }
};
static_assert(sizeof(InvEntry) == 12, "InvEntry must be 12 bytes");

// Lightweight metadata snapshot for pure item classification & pricing logic.
struct ItemMeta {
    uint8_t  itemType     = 0;
    uint64_t properties   = 0;
    int32_t  maxHitPoints = 0; // item.getMaxHitPoints() (with imod applied)
    int32_t  maxAmmo      = 0; // item.getMaxAmmo() (with imod applied)
    int32_t  value        = 0; // item.getValue()
    float    weight       = 0.0f;

    bool isConsumable() const { return (properties & kItpConsumable) != 0; }
};

using ItemMetaProvider  = std::function<ItemMeta(int32_t itemId, uint32_t itemFlags)>;
using DefaultFlagsFn    = std::function<uint32_t(int32_t itemId, uint8_t imod)>;

// ---------------------------------------------------------------------------
// Canonical full-state & storage merge rules (Spec 3.2)
// ---------------------------------------------------------------------------

// Returns true iff an item's low 24 bits of item_flags represent a canonical full state:
// - Shield(7), Horse(1), Animal(19): low24 == meta.maxHitPoints (NON-ZERO!)
// - Ammo/charged ranged & Consumables & all other items: low24 == 0
bool IsCanonicalFull(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta);

// Storage-layer merge eligibility:
// - itp_consumable:
//     stackConsumablesByUnit == false -> ALWAYS false (keeps qty=1 per bag for spoilage/food scripts)
//     stackConsumablesByUnit == true  -> ALWAYS true (byte0 normalized to 0, merged by (item_id, imod))
// - Non-consumable:
//     true iff IsCanonicalFull(itemId, itemFlags, meta)
bool CanMergeInStorage(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta, bool stackConsumablesByUnit);

// Normalizes item_flags when entering storage:
// - If consumable && stackConsumablesByUnit: clears low 24 bits (preserves imod in bits 24..31).
// - Otherwise: preserves full 32-bit item_flags untouched (NEVER zeroes shield/horse HP!).
uint32_t NormalizeFlagsForStorage(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta, bool stackConsumablesByUnit);

// Single-unit weight helper:
// - If consumable && stackConsumablesByUnit && maxAmmo > 0: meta.weight / maxAmmo
// - Otherwise: meta.weight
float CalcUnitWeight(const ItemMeta& meta, bool stackConsumablesByUnit);

// Cumulative rational rounding settlement helper for stack_consumables_by_unit == 1:
// Given cumulative units traded so far (cumBefore) and a signed delta (deltaUnits),
// computes the exact denar delta for this step based on full-pack price P_pack and M = maxAmmo:
//   - Total for M units == packPrice exactly
//   - Buying 1 single unit (cum 0 -> 1) guarantees minimum 1 denar when packPrice > 0
//   - Subsequent units automatically absorb rounding error
int32_t CalcCumulativePackShareDelta(int32_t cumBefore, int32_t deltaUnits, int32_t packPrice, int32_t maxAmmo);

// Tracks cumulative consumable units bought/sold to trigger game_event_buy_item/sell_item
// once per full M = maxAmmo units traded.
class TradePriceEventCounter {
public:
    void reset() { m_accum.clear(); }

    // Adds signed deltaUnits (positive = trade in direction, negative = undo).
    // Returns number of full M-unit price adjustment triggers crossed (0 if none).
    int32_t recordUnits(int32_t itemId, bool isBuy, int32_t deltaUnits, int32_t maxAmmo);

private:
    static uint64_t makeKey(int32_t itemId, bool isBuy) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(itemId)) << 1) | (isBuy ? 1ULL : 0ULL);
    }
    std::unordered_map<uint64_t, int32_t> m_accum;
};

// ---------------------------------------------------------------------------
// TroopDynInv: Dynamic inventory container enforcing the 3 Spec 2.2 invariants
// ---------------------------------------------------------------------------

struct TroopDynInv {
    std::vector<InvEntry> entries;

    void clear() { entries.clear(); }

    // Invariant 2: always >= max(vanillaCap, size + 16)
    int32_t getCapacity(int32_t vanillaCap) const {
        const int32_t dynCap = static_cast<int32_t>(entries.size()) + kDynamicFreeBuffer;
        return (vanillaCap > dynCap) ? vanillaCap : dynCap;
    }

    int32_t getUsedSlots() const {
        int32_t used = 0;
        for (const auto& e : entries) {
            if (!e.isEmpty()) ++used;
        }
        return used;
    }

    int32_t getFreeSlots(int32_t vanillaCap) const {
        return getCapacity(vanillaCap) - getUsedSlots();
    }

    int32_t getFirstFreeSlot() const {
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].isEmpty()) return static_cast<int32_t>(i);
        }
        return static_cast<int32_t>(entries.size());
    }

    // Invariant 3: clear in-place without erasing/shifting!
    void clearSlotInPlace(int32_t invIdx) {
        if (invIdx >= 0 && static_cast<size_t>(invIdx) < entries.size()) {
            entries[static_cast<size_t>(invIdx)] = InvEntry{-1, 0, 0};
        }
    }

    InvEntry getSlot(int32_t invIdx) const {
        if (invIdx < 0 || static_cast<size_t>(invIdx) >= entries.size()) {
            return InvEntry{-1, 0, 0};
        }
        const InvEntry& e = entries[static_cast<size_t>(invIdx)];
        return e.isEmpty() ? InvEntry{-1, 0, 0} : e;
    }

    // Invariant 3: setting a slot to item_id >= 0 ALWAYS resets quantity = 1.
    // Setting item_id < 0 clears in-place without shifting.
    void setSlot(int32_t invIdx, int32_t itemId, uint32_t itemFlags);

    // Adds count units of (itemId, itemFlags) following CanMergeInStorage rules.
    // Returns the last slot index written (0-based inventory index), or -1 if invalid/count<=0.
    int32_t addItems(int32_t itemId,
                     uint32_t itemFlags,
                     int32_t count,
                     const ItemMetaProvider& metaFn,
                     bool stackConsumablesByUnit);

    // Removes up to count units matching itemId (any flags), clearing depleted slots in-place.
    // Returns actual removed count and accumulates total value into outTotalValue.
    int32_t removeByItemId(int32_t itemId,
                           int32_t count,
                           const ItemMetaProvider& metaFn,
                           int32_t& outTotalValue);

    // Removes up to count units matching exact (itemId, itemFlags), clearing depleted slots in-place.
    // Returns actual removed count.
    int32_t removeByExactKey(int32_t itemId, uint32_t itemFlags, int32_t count);

    // Counts total quantity matching itemId.
    int32_t countByItemId(int32_t itemId) const;

    // Compacts holes and merges entries eligible under CanMergeInStorage.
    void compactAndMerge(const ItemMetaProvider& metaFn, bool stackConsumablesByUnit);

    // Compacts, merges eligible entries, and sorts descending by item value.
    void sortByValue(const ItemMetaProvider& metaFn, bool stackConsumablesByUnit);

    // Migrates a legacy 96-slot array into this dynamic inventory (lossless).
    void migrateFromVanilla96(const MbItem legacy[kVanillaMaxInvSlots],
                              const ItemMetaProvider& metaFn,
                              bool stackConsumablesByUnit);

    // Stream serialization (V1 variable-length with kSaveMagicV1) & auto-dispatch deserialization.
    using WriteI32Fn = std::function<void(int32_t)>;
    using WriteU32Fn = std::function<void(uint32_t)>;
    using ReadI32Fn  = std::function<int32_t()>;
    using ReadU32Fn  = std::function<uint32_t()>;

    void serializeV1(const WriteI32Fn& writeI32,
                     const WriteU32Fn& writeU32,
                     const ItemMetaProvider& metaFn,
                     bool stackConsumablesByUnit);

    // Returns true on success; false if an unknown negative magic (< -1) is encountered.
    bool deserializeAuto(const ReadI32Fn& readI32,
                         const ReadU32Fn& readU32,
                         const ItemMetaProvider& metaFn,
                         bool stackConsumablesByUnit);
};

// ---------------------------------------------------------------------------
// Pure Engine Parity Helpers (verified against mb_warband_wse2_x64.exe)
// ---------------------------------------------------------------------------

// Mirrors mbTroop::findSuitableItem (0x24f310..0x24f717) dual branch:
// - canEquipExtraFlag == 0: hero picks highest base value; non-hero rolls 1.7f / (guaranteed ? count : count + 3)
//   with native hash, picking highest passing value or (if guaranteed) cheapest fallback.
// - canEquipExtraFlag != 0: weighted draw by entry.quantity using seed * 0x25082d43 + 0x2a065aeb.
// Returns matching index into inv.entries, or -1 if none selected.
using SuitableItemMatchFn = std::function<bool(const InvEntry&, int32_t& outBaseValue)>;
int32_t SelectSuitableItemSlot(const TroopDynInv& inv,
                               bool isHero,
                               bool canEquipExtraFlag,
                               int32_t seed,
                               bool guaranteed,
                               const SuitableItemMatchFn& matchAndValueFn,
                               uint32_t* ioEquipRandSeed = nullptr);

// Mirrors mbMission::replaceInventoryItem (0x12dcee..0x12dd02 & 0x12dd9e..0x12ddb2):
// Matches (itemId, imod), plus byte0 equality whenever oldItem's kind provides ammo.
bool MatchesMissionReplaceTarget(int32_t slotItemId,
                                 uint32_t slotFlags,
                                 const MbItem& oldItem,
                                 bool oldProvidesAmmo);

// Mirrors mbTroop::refillItems (0x24fae8..0x24fb6a):
// When playerOnlyFilter == true, ONLY refills types {5, 6, 7, 10} without bit 34 (0x400000000ULL).
// Returns true if ioFlags was updated.
bool RefillItemFlagsInPlace(int32_t itemId,
                            uint32_t& ioFlags,
                            const ItemMeta& meta,
                            bool playerOnlyFilter);

// Mirrors mbGame::removeItemsFromTroop (0x0e07b0) across dynamic inventory + equipment[0..9].
int32_t RemoveItemsFromTroopStorage(TroopDynInv& inv,
                                    MbTroopEquipment& equip,
                                    int32_t itemId,
                                    int32_t count,
                                    const ItemMetaProvider& metaFn,
                                    int32_t& outTotalValue);

// Mirrors opcode 1531 vs 1536 reg0 policy:
// - 1531 (troop_remove_item): removes 1 item, NEVER writes reg0.
// - 1536 (troop_remove_items): removes count items, writes totalValue to reg0.
int32_t ExecuteRemoveItemOpcode(uint32_t opcode,
                                TroopDynInv& inv,
                                MbTroopEquipment& equip,
                                int32_t itemId,
                                int32_t count,
                                const ItemMetaProvider& metaFn,
                                int64_t& ioReg0);

// Mirrors opcode 1539 (troop_loot_troop, 0x1d7450..0x1d761a) IEEE754 constants and dual-loop logic.
constexpr float kLootCurveExponent   = 0.8f;
constexpr float kLootCurveOffset     = 20.0f;
constexpr float kLootModifierQuality = 0.1f;
float CalcTroopLootChance(int32_t itemValue, int32_t prob);

// Mirrors opcode 1539 (troop_loot_troop):
// - prob <= 0 exits immediately (matching 0x1401d73dc).
// - Loop 1 (0x1401d7450..0x1401d74cb): unconditionally copies every kItpAlwaysLoot item from
//   srcEquip[0..9] and srcInv into dstInv preserving original item_flags/modifier (and srcInv entry
//   quantity without re-multiplying unit-stacked consumables).
// - Loop 2 (0x1401d7500..0x1401d761a): 10 random draws against denom = max(50, totalWeight) so sparse
//   troops match vanilla rand(50) empty-slot skips; skips kItpUnique | kItpAlwaysLoot.
void ExecuteTroopLootTroop(const MbTroopEquipment& srcEquip,
                           const TroopDynInv& srcInv,
                           TroopDynInv& dstInv,
                           int32_t prob,
                           const ItemMetaProvider& metaFn,
                           bool stackConsumablesByUnit,
                           const std::function<int32_t(int32_t)>& baseValueFn,
                           const std::function<uint32_t()>& nextRand15Fn,
                           const std::function<float()>& nextRandUnitFn,
                           const std::function<void(MbItem&)>& applyLootModQualityFn);

// ---------------------------------------------------------------------------
// Pure VM Opcode Logic for 4000..4005 (Spec 2.4)
// Script slot numbering: 0..9 = equipment, >= 10 = dynamic inventory (invIdx = slot - 10)
// ---------------------------------------------------------------------------

namespace op4000 {

// 4000: troop_inventory_slot_get_quantity
int32_t SlotGetQuantity(const MbTroopEquipment& equip, const TroopDynInv& inv, int32_t scriptSlot);

// 4001: troop_inventory_slot_set_quantity
void SlotSetQuantity(MbTroopEquipment& equip, TroopDynInv& inv, int32_t scriptSlot, int32_t newQty);

// 4002: troop_inventory_slot_add_quantity -> returns new quantity (written to reg0)
int32_t SlotAddQuantity(MbTroopEquipment& equip, TroopDynInv& inv, int32_t scriptSlot, int32_t deltaQty);

// 4003: troop_move_slot_item -> returns destination script slot (written to reg0), or -1 on failure
int32_t MoveSlotItem(MbTroopEquipment& srcEquip,
                     TroopDynInv& srcInv,
                     int32_t srcSlot,
                     MbTroopEquipment& dstEquip,
                     TroopDynInv& dstInv,
                     int32_t dstSlot,
                     int32_t moveQty,
                     bool sameTroop,
                     const ItemMetaProvider& metaFn,
                     bool stackConsumablesByUnit,
                     bool dstNoMerge = false);

// 4004: troop_copy_inventory (mode 0 = replace inv, 1 = append inv, 2 = replace equip + inv)
void CopyInventory(MbTroopEquipment& dstEquip,
                   TroopDynInv& dstInv,
                   const MbTroopEquipment& srcEquip,
                   const TroopDynInv& srcInv,
                   int32_t mode,
                   const ItemMetaProvider& metaFn,
                   bool stackConsumablesByUnit);

// 4005: troop_find_item_slot -> returns matching script slot (>= 10), or -1
int32_t FindItemSlot(const TroopDynInv& inv, int32_t itemId, int32_t imod, int32_t startSlot);

} // namespace op4000

// ---------------------------------------------------------------------------
// Ordered-slot container helpers (opcode 4011 left-pane ordered mode)
// ---------------------------------------------------------------------------

constexpr int32_t kMaxOrderedUnpackCount = 96;

inline bool ShouldUnpackOrderedEntry(const ItemMeta& meta, int32_t count) {
    return count > 1 && count <= kMaxOrderedUnpackCount && !meta.isConsumable();
}

// Moves the entry at srcSlotIdx to dstSlotIdx position (dstSlotIdx < 0 moves to end)
// without merging or compacting. Returns true if the order changed (and writes new slot index).
bool ReorderOrderedDynInv(TroopDynInv& inv,
                          int32_t srcSlotIdx,
                          int32_t dstSlotIdx,
                          int32_t* outNewSlotIdx = nullptr);

// Extracts valid items in order, moves srcInvIdx to dstInvIdx position (dstInvIdx < 0 moves to end),
// writes back densely starting at index 0 (script slot 10), and clears trailing empty slots.
bool ReorderOrderedVanillaInv(MbItem* items,
                              int32_t cap,
                              int32_t srcInvIdx,
                              int32_t dstInvIdx,
                              int32_t* outNewSlotIdx = nullptr);

// Inserts items into dynamic storage without merging (append when insertBeforeSlotIdx < 0).
// Unpacks count <= kMaxOrderedUnpackCount non-consumable non-ammo stacks into qty=1 entries.
int32_t InsertOrderedDynInv(TroopDynInv& inv,
                            int32_t itemId,
                            uint32_t itemFlags,
                            int32_t count,
                            int32_t insertBeforeSlotIdx,
                            const ItemMetaProvider& metaFn,
                            bool stackConsumablesByUnit);

// Inserts items into vanilla fixed-capacity array without merging (append when insertBeforeInvIdx < 0).
// Rejects safely (returns 0 without mutating items) if validCount + count > cap.
int32_t InsertOrderedVanillaInv(MbItem* items,
                                int32_t cap,
                                int32_t itemId,
                                uint32_t itemFlags,
                                int32_t count,
                                int32_t insertBeforeInvIdx);

} // namespace wse2inv
