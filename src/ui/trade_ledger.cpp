#include "ui/trade_ledger.hpp"

#include <algorithm>

namespace wse2inv {

void TradeSessionLedger::reset() {
    m_totalCost = 0;
    m_boughtStacks.clear();
    m_soldStacks.clear();
    m_consumableCumBuy.clear();
    m_consumableCumSell.clear();
    m_priceEvents.reset();
}

int32_t TradeSessionLedger::previewReturnPrice(uint64_t exactKey64, bool isPlayerSelling) const {
    const auto& oppMap = isPlayerSelling ? m_boughtStacks : m_soldStacks;
    auto it = oppMap.find(exactKey64);
    if (it != oppMap.end() && !it->second.unitPrices.empty()) {
        return it->second.unitPrices.back();
    }
    return -1;
}

bool TradeSessionLedger::isCrossImodGoodsBlocked(int32_t itemId,
                                                 uint8_t imod,
                                                 uint8_t itemType,
                                                 bool isPlayerSelling) const {
    if (itemType != kItemTypeGoods || itemId < 0) return false;
    const auto& oppMap = isPlayerSelling ? m_boughtStacks : m_soldStacks;
    for (const auto& kv : oppMap) {
        if (kv.second.unitPrices.empty()) continue;
        const int32_t kItem = static_cast<int32_t>(kv.first >> 32);
        const uint8_t kMod  = static_cast<uint8_t>((kv.first >> 24) & 0xFFU);
        if (kItem == itemId && kMod != imod) {
            return true;
        }
    }
    return false;
}

TradeStepPlan TradeSessionLedger::recordStep(bool isBuy,
                                             uint64_t exactKey64,
                                             int32_t itemId,
                                             uint8_t imod,
                                             uint8_t itemType,
                                             int32_t qty,
                                             int32_t vanillaPackPrice,
                                             bool isConsumableUnitStacked,
                                             int32_t maxAmmo) {
    TradeStepPlan plan{};
    if (qty <= 0) return plan;

    const bool isPlayerSelling = !isBuy;
    if (isCrossImodGoodsBlocked(itemId, imod, itemType, isPlayerSelling)) {
        plan.blockedByAntiArbitrage = true;
        return plan;
    }

    auto& oppMap    = isBuy ? m_soldStacks : m_boughtStacks;
    auto& ownMap    = isBuy ? m_boughtStacks : m_soldStacks;
    auto& oppCumMap = isBuy ? m_consumableCumSell : m_consumableCumBuy;
    auto& ownCumMap = isBuy ? m_consumableCumBuy : m_consumableCumSell;

    // 1. Offset previously traded units on the opposite stack first (LIFO exact price, is_borrowed=1).
    auto oppIt = oppMap.find(exactKey64);
    if (oppIt != oppMap.end()) {
        auto& oppVec = oppIt->second.unitPrices;
        while (qty > 0 && !oppVec.empty()) {
            const int32_t p = oppVec.back();
            oppVec.pop_back();
            plan.returnUnits += 1;
            plan.returnPriceSum += p;
            --qty;
        }
        if (oppVec.empty()) {
            oppMap.erase(oppIt);
        }
    }

    if (plan.returnUnits > 0) {
        if (isConsumableUnitStacked && maxAmmo > 0) {
            auto cit = oppCumMap.find(exactKey64);
            if (cit != oppCumMap.end()) {
                cit->second = std::max(0, cit->second - plan.returnUnits);
                if (cit->second == 0) {
                    oppCumMap.erase(cit);
                }
            }
            plan.scriptEventsReturn = m_priceEvents.recordUnits(itemId, isPlayerSelling, -plan.returnUnits, maxAmmo);
        } else {
            plan.scriptEventsReturn = plan.returnUnits;
        }
    }

    // 2. Remaining units are fresh trades at vanilla price (is_borrowed=0).
    if (qty > 0) {
        auto& ownVec = ownMap[exactKey64].unitPrices;
        if (isConsumableUnitStacked && maxAmmo > 0) {
            int32_t& cumOwn = ownCumMap[exactKey64];
            for (int32_t i = 0; i < qty; ++i) {
                const int32_t unitDelta = CalcCumulativePackShareDelta(cumOwn, 1, vanillaPackPrice, maxAmmo);
                cumOwn += 1;
                ownVec.push_back(unitDelta);
                plan.freshUnits += 1;
                plan.freshPriceSum += unitDelta;
            }
            plan.scriptEventsFresh = m_priceEvents.recordUnits(itemId, isBuy, qty, maxAmmo);
        } else {
            for (int32_t i = 0; i < qty; ++i) {
                ownVec.push_back(vanillaPackPrice);
                plan.freshUnits += 1;
                plan.freshPriceSum += vanillaPackPrice;
            }
            plan.scriptEventsFresh = qty;
        }
    }

    const int32_t sum = plan.returnPriceSum + plan.freshPriceSum;
    plan.totalCostDelta = isBuy ? -sum : sum;
    m_totalCost += plan.totalCostDelta;
    return plan;
}

TradeStepPlan TradeSessionLedger::recordBuy(uint64_t exactKey64,
                                            int32_t itemId,
                                            uint8_t imod,
                                            uint8_t itemType,
                                            int32_t qty,
                                            int32_t vanillaPackPrice,
                                            bool isConsumableUnitStacked,
                                            int32_t maxAmmo) {
    return recordStep(true, exactKey64, itemId, imod, itemType, qty, vanillaPackPrice,
                      isConsumableUnitStacked, maxAmmo);
}

TradeStepPlan TradeSessionLedger::recordSell(uint64_t exactKey64,
                                             int32_t itemId,
                                             uint8_t imod,
                                             uint8_t itemType,
                                             int32_t qty,
                                             int32_t vanillaPackPrice,
                                             bool isConsumableUnitStacked,
                                             int32_t maxAmmo) {
    return recordStep(false, exactKey64, itemId, imod, itemType, qty, vanillaPackPrice,
                      isConsumableUnitStacked, maxAmmo);
}

void SlotUndoRecorder::recordBeforeWrite(void* slotsObj, int32_t slotNo, int64_t originalValue) {
    if (!slotsObj) return;
    Key k{slotsObj, slotNo};
    if (m_originals.find(k) == m_originals.end()) {
        m_originals.emplace(k, originalValue);
    }
}

void SlotUndoRecorder::rollbackAll(const std::function<void(void*, int32_t, int64_t)>& applyFn) {
    if (applyFn) {
        for (const auto& kv : m_originals) {
            applyFn(kv.first.slotsObj, kv.first.slotNo, kv.second);
        }
    }
    m_originals.clear();
}

} // namespace wse2inv
