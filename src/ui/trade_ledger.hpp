#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "core/game_types.hpp"
#include "core/inv_core_logic.hpp"

namespace wse2inv {

// ---------------------------------------------------------------------------
// Strict Vanilla-Pricing LIFO Transaction Ledger & Slot Undo (Spec 4.3)
// ---------------------------------------------------------------------------

struct TradeStepPlan {
    int32_t totalCostDelta         = 0; // <0 player pays merchant, >0 merchant pays player
    int32_t returnUnits            = 0; // popped from LIFO opposite stack (is_borrowed=1)
    int32_t freshUnits             = 0; // fresh buy/sell (is_borrowed=0)
    int32_t returnPriceSum         = 0;
    int32_t freshPriceSum          = 0;
    int32_t scriptEventsReturn     = 0; // full-pack events to invoke with is_borrowed=1
    int32_t scriptEventsFresh      = 0; // full-pack events to invoke with is_borrowed=0
    bool    blockedByAntiArbitrage = false;
};

class TradeSessionLedger {
public:
    void reset();

    int32_t totalCost() const { return m_totalCost; }

    // Cross-imod anti-arbitrage guard for itp_type_goods (Spec 4.3).
    bool isCrossImodGoodsBlocked(int32_t itemId, uint8_t imod, uint8_t itemType, bool isPlayerSelling) const;

    // Records buying qty units from merchant into player (or equipping directly from merchant).
    TradeStepPlan recordBuy(uint64_t exactKey64,
                            int32_t itemId,
                            uint8_t imod,
                            uint8_t itemType,
                            int32_t qty,
                            int32_t vanillaPackPrice,
                            bool isConsumableUnitStacked,
                            int32_t maxAmmo);

    // Records selling qty units from player to merchant.
    TradeStepPlan recordSell(uint64_t exactKey64,
                             int32_t itemId,
                             uint8_t imod,
                             uint8_t itemType,
                             int32_t qty,
                             int32_t vanillaPackPrice,
                             bool isConsumableUnitStacked,
                             int32_t maxAmmo);

    // Returns top LIFO exact return/reclaim unit price if available, or -1 if none.
    int32_t previewReturnPrice(uint64_t exactKey64, bool isPlayerSelling) const;

private:
    TradeStepPlan recordStep(bool isBuy,
                             uint64_t exactKey64,
                             int32_t itemId,
                             uint8_t imod,
                             uint8_t itemType,
                             int32_t qty,
                             int32_t vanillaPackPrice,
                             bool isConsumableUnitStacked,
                             int32_t maxAmmo);

    struct UnitStack {
        std::vector<int32_t> unitPrices; // LIFO stack of exact denar prices per unit
    };

    int32_t m_totalCost = 0; // <0 player pays, >0 merchant pays
    std::unordered_map<uint64_t, UnitStack> m_boughtStacks;
    std::unordered_map<uint64_t, UnitStack> m_soldStacks;

    // Tracks cumulative traded units per (exactKey64, isBuy) for stack_consumables_by_unit=1
    std::unordered_map<uint64_t, int32_t> m_consumableCumBuy;
    std::unordered_map<uint64_t, int32_t> m_consumableCumSell;
    TradePriceEventCounter                m_priceEvents;
};

// Narrow-window recorder for mbSlots::set during game_event_buy_item / game_event_sell_item.
// Guarantees 100% drift-free rollback of town trade price slots & global vars on Cancel / Reset.
class SlotUndoRecorder {
public:
    struct Key {
        void*   slotsObj = nullptr;
        int32_t slotNo   = 0;

        bool operator==(const Key& o) const {
            return slotsObj == o.slotsObj && slotNo == o.slotNo;
        }
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            const uintptr_t p = reinterpret_cast<uintptr_t>(k.slotsObj);
            return std::hash<uintptr_t>{}(p) ^ (std::hash<int32_t>{}(k.slotNo) * 0x9e3779b9U);
        }
    };

    void clear() { m_originals.clear(); }
    size_t size() const { return m_originals.size(); }

    // Records originalValue ONLY on the first write to (slotsObj, slotNo) in this session.
    void recordBeforeWrite(void* slotsObj, int32_t slotNo, int64_t originalValue);

    // Restores all recorded slots via applyFn(slotsObj, slotNo, originalValue) and clears log.
    void rollbackAll(const std::function<void(void*, int32_t, int64_t)>& applyFn);

private:
    std::unordered_map<Key, int64_t, KeyHash> m_originals;
};

} // namespace wse2inv
