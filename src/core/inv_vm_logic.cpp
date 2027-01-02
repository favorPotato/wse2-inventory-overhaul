#include "core/inv_core_logic.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace wse2inv {

int32_t SelectSuitableItemSlot(const TroopDynInv& inv,
                               bool isHero,
                               bool canEquipExtraFlag,
                               int32_t seed,
                               bool guaranteed,
                               const SuitableItemMatchFn& matchAndValueFn,
                               uint32_t* ioEquipRandSeed) {
    struct Candidate {
        int32_t slotIdx;
        int32_t itemId;
        int32_t quantity;
        int32_t baseValue;
    };

    std::vector<Candidate> cands;
    cands.reserve(inv.entries.size());
    int64_t totalCount = 0;

    for (size_t i = 0; i < inv.entries.size(); ++i) {
        const InvEntry& e = inv.entries[i];
        if (e.isEmpty()) continue;
        int32_t baseVal = 0;
        if (!matchAndValueFn(e, baseVal)) continue;
        cands.push_back(Candidate{static_cast<int32_t>(i), e.item_id, e.quantity, baseVal});
        totalCount += e.quantity;
    }

    if (canEquipExtraFlag) {
        if (totalCount <= 0) return -1;
        uint64_t poolSize = static_cast<uint64_t>(totalCount);
        if (!guaranteed) {
            poolSize += 1ULL;
        }
        const uint32_t h = static_cast<uint32_t>(seed) * 0x25082d43U + 0x2a065aebU;
        if (ioEquipRandSeed) {
            *ioEquipRandSeed = h;
        }
        uint64_t pick = static_cast<uint64_t>(h) % poolSize;
        for (const auto& c : cands) {
            if (pick < static_cast<uint64_t>(c.quantity)) {
                return c.slotIdx;
            }
            pick -= static_cast<uint64_t>(c.quantity);
        }
        return -1;
    }

    float   bestVal     = -1.0f;
    float   minVal      = 1000000000.0f;
    int32_t bestIdx     = -1;
    int32_t fallbackIdx = -1;

    float chance = 0.0f;
    if (totalCount > 0) {
        const int64_t denom = guaranteed ? totalCount : (totalCount + 3);
        if (denom > 0) {
            chance = 1.7f / static_cast<float>(denom);
        }
    }

    for (const auto& c : cands) {
        const float val = static_cast<float>(c.baseValue);
        const uint32_t h = static_cast<uint32_t>(c.itemId) * 3U + 7U + static_cast<uint32_t>(seed) * 157U;
        bool passed = false;
        if (isHero) {
            if (ioEquipRandSeed) {
                *ioEquipRandSeed = h;
            }
            passed = true;
        } else {
            const uint32_t r = h * 0x1ddcf5fU + 0x1cf5af52U;
            if (ioEquipRandSeed) {
                *ioEquipRandSeed = r;
            }
            const float roll = static_cast<float>(r % 15817U) / 15817.0f;
            passed = (chance > roll);
        }

        if (passed && val > bestVal) {
            bestVal = val;
            bestIdx = c.slotIdx;
        }
        if (guaranteed && minVal > val) {
            minVal = val;
            fallbackIdx = c.slotIdx;
        }
    }

    return (bestIdx != -1) ? bestIdx : fallbackIdx;
}

bool MatchesMissionReplaceTarget(int32_t slotItemId,
                                 uint32_t slotFlags,
                                 const MbItem& oldItem,
                                 bool oldProvidesAmmo) {
    if (slotItemId != oldItem.m_itemKindNo) return false;
    uint8_t slotMod = static_cast<uint8_t>((slotFlags >> 24) & 0xFFU);
    if (slotMod >= kImodMaxCount) slotMod = 0U;
    if (slotMod != oldItem.getModifierRaw()) return false;
    if (oldProvidesAmmo && (slotFlags & 0xFFU) != (oldItem.m_itemFlags & 0xFFU)) {
        return false;
    }
    return true;
}

bool RefillItemFlagsInPlace(int32_t itemId,
                            uint32_t& ioFlags,
                            const ItemMeta& meta,
                            bool playerOnlyFilter) {
    if (itemId <= 0) return false;
    const uint8_t t = meta.itemType;
    if (playerOnlyFilter) {
        const bool allowedType = (t == kItemTypeArrows ||
                                  t == kItemTypeBolts ||
                                  t == kItemTypeShield ||
                                  t == kItemTypeThrown);
        if (!allowedType || (meta.properties & kItpNoPlayerRefill) != 0ULL) {
            return false;
        }
    }
    if (IsOrChargesAmmoType(t)) {
        ioFlags &= 0xFFFFFF00U;
        return true;
    }
    if (UsesHitPointsLow16Type(t)) {
        ioFlags = (ioFlags & 0xFFFF0000U) | (static_cast<uint32_t>(meta.maxHitPoints) & 0xFFFFU);
        return true;
    }
    return false;
}

int32_t RemoveItemsFromTroopStorage(TroopDynInv& inv,
                                    MbTroopEquipment& equip,
                                    int32_t itemId,
                                    int32_t count,
                                    const ItemMetaProvider& metaFn,
                                    int32_t& outTotalValue) {
    outTotalValue = 0;
    if (itemId < 0 || count <= 0) return 0;

    int32_t invValue = 0;
    int32_t removed = inv.removeByItemId(itemId, count, metaFn, invValue);
    int64_t totalVal = invValue;
    for (int32_t s = 0; s < kNumEquipSlots && removed < count; ++s) {
        MbItem& eq = equip.m_items[s];
        if (eq.m_itemKindNo == itemId) {
            totalVal += static_cast<int64_t>(metaFn(eq.m_itemKindNo, eq.m_itemFlags).value);
            eq = MbItem{-1, 0};
            ++removed;
        }
    }
    outTotalValue = static_cast<int32_t>(std::clamp<int64_t>(
        totalVal, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
    return removed;
}

int32_t ExecuteRemoveItemOpcode(uint32_t opcode,
                                TroopDynInv& inv,
                                MbTroopEquipment& equip,
                                int32_t itemId,
                                int32_t count,
                                const ItemMetaProvider& metaFn,
                                int64_t& ioReg0) {
    int32_t totalVal = 0;
    const int32_t reqCount = (opcode == 1531U) ? 1 : count;
    const int32_t removed = RemoveItemsFromTroopStorage(inv, equip, itemId, reqCount, metaFn, totalVal);
    if (opcode == 1536U) {
        ioReg0 = totalVal;
    }
    return removed;
}

float CalcTroopLootChance(int32_t itemValue, int32_t prob) {
    const float val = static_cast<float>(itemValue);
    const float denom = std::pow(val > 0.0f ? val : 1.0f, kLootCurveExponent) + kLootCurveOffset;
    return std::min(1.0f, kLootCurveOffset / denom) * static_cast<float>(prob) * 0.01f;
}

void ExecuteTroopLootTroop(const MbTroopEquipment& srcEquip,
                           const TroopDynInv& srcInv,
                           TroopDynInv& dstInv,
                           int32_t prob,
                           const ItemMetaProvider& metaFn,
                           bool stackConsumablesByUnit,
                           const std::function<int32_t(int32_t)>& baseValueFn,
                           const std::function<uint32_t()>& nextRand15Fn,
                           const std::function<float()>& nextRandUnitFn,
                           const std::function<void(MbItem&)>& applyLootModQualityFn) {
    if (prob <= 0) return;

    struct PoolEntry {
        MbItem  item;
        int32_t weight;
        bool    fromEquipment;
    };

    // Snapshot source before mutating dstInv (safe even if &dstInv == &srcInv).
    std::vector<InvEntry>  alwaysLoot;
    std::vector<PoolEntry> pool;
    pool.reserve(kNumEquipSlots + srcInv.entries.size());
    int64_t totalWeight = 0;

    for (int32_t s = 0; s < kNumEquipSlots; ++s) {
        const MbItem& it = srcEquip.m_items[s];
        if (!it.isValid()) continue;
        pool.push_back(PoolEntry{it, 1, true});
        totalWeight += 1;

        const ItemMeta meta = metaFn(it.m_itemKindNo, it.m_itemFlags);
        if ((meta.properties & kItpAlwaysLoot) != 0ULL) {
            const int32_t qty = (meta.isConsumable() && stackConsumablesByUnit && meta.maxAmmo > 0)
                                    ? meta.maxAmmo : 1;
            alwaysLoot.push_back(InvEntry{it.m_itemKindNo, it.m_itemFlags, qty});
        }
    }

    for (const auto& e : srcInv.entries) {
        if (e.isEmpty()) continue;
        pool.push_back(PoolEntry{e.toMbItem(), e.quantity, false});
        totalWeight += e.quantity;

        const ItemMeta meta = metaFn(e.item_id, e.item_flags);
        if ((meta.properties & kItpAlwaysLoot) != 0ULL) {
            // Preserve e.quantity directly (already in storage units when stackConsumablesByUnit == 1).
            alwaysLoot.push_back(InvEntry{e.item_id, e.item_flags, e.quantity});
        }
    }

    for (const auto& al : alwaysLoot) {
        dstInv.addItems(al.item_id, al.item_flags, al.quantity, metaFn, stackConsumablesByUnit);
    }

    if (totalWeight <= 0) return;

    // Preserve single 15-bit vanilla draw when denom <= 32768; widen to 30 bits only for ultra-dense troops.
    const int64_t denom = std::max<int64_t>(50, totalWeight);
    for (int attempt = 0; attempt < 10; ++attempt) {
        const uint64_t draw = (denom <= 32768)
                                  ? static_cast<uint64_t>(nextRand15Fn())
                                  : ((static_cast<uint64_t>(nextRand15Fn() & 0x7FFFU) << 15) |
                                     static_cast<uint64_t>(nextRand15Fn() & 0x7FFFU));
        int64_t pick = static_cast<int64_t>(draw % static_cast<uint64_t>(denom));
        if (pick >= totalWeight) continue;

        MbItem cand{-1, 0};
        bool fromEquipment = false;
        for (const auto& pe : pool) {
            if (pick < pe.weight) {
                cand = pe.item;
                fromEquipment = pe.fromEquipment;
                break;
            }
            pick -= pe.weight;
        }
        if (!cand.isValid()) continue;

        const ItemMeta meta = metaFn(cand.m_itemKindNo, cand.m_itemFlags);
        if ((meta.properties & (kItpUnique | kItpAlwaysLoot)) != 0ULL) continue;

        const int32_t baseVal = baseValueFn ? baseValueFn(cand.m_itemKindNo) : meta.value;
        const float chance = CalcTroopLootChance(baseVal, prob);
        if (chance > nextRandUnitFn()) {
            if (applyLootModQualityFn) {
                applyLootModQualityFn(cand);
            }
            // srcInv entries are sampled unit-by-unit (weight=e.quantity -> yield 1 unit);
            // equipped slots carry weight=1 (1 full pack), so expand consumables to maxAmmo only there.
            int32_t qty = 1;
            if (fromEquipment) {
                const ItemMeta afterMeta = metaFn(cand.m_itemKindNo, cand.m_itemFlags);
                if (afterMeta.isConsumable() && stackConsumablesByUnit && afterMeta.maxAmmo > 0) {
                    qty = afterMeta.maxAmmo;
                }
            }
            dstInv.addItems(cand.m_itemKindNo, cand.m_itemFlags, qty, metaFn, stackConsumablesByUnit);
        }
    }
}

namespace op4000 {

int32_t SlotGetQuantity(const MbTroopEquipment& equip, const TroopDynInv& inv, int32_t scriptSlot) {
    if (scriptSlot < 0) return 0;
    if (scriptSlot < kNumEquipSlots) {
        return equip.m_items[scriptSlot].isValid() ? 1 : 0;
    }
    const InvEntry e = inv.getSlot(scriptSlot - kNumEquipSlots);
    return e.isEmpty() ? 0 : e.quantity;
}

void SlotSetQuantity(MbTroopEquipment& equip, TroopDynInv& inv, int32_t scriptSlot, int32_t newQty) {
    if (scriptSlot < 0) return;
    if (scriptSlot < kNumEquipSlots) {
        if (!equip.m_items[scriptSlot].isValid()) return;
        if (newQty <= 0) {
            equip.m_items[scriptSlot] = MbItem{-1, 0};
        }
        return;
    }
    const int32_t invIdx = scriptSlot - kNumEquipSlots;
    if (invIdx < 0 || static_cast<size_t>(invIdx) >= inv.entries.size()) return;
    InvEntry& e = inv.entries[static_cast<size_t>(invIdx)];
    if (e.isEmpty()) return;
    if (newQty <= 0) {
        inv.clearSlotInPlace(invIdx);
    } else {
        e.quantity = newQty;
    }
}

int32_t SlotAddQuantity(MbTroopEquipment& equip, TroopDynInv& inv, int32_t scriptSlot, int32_t deltaQty) {
    if (scriptSlot < 0) return 0;
    if (scriptSlot < kNumEquipSlots) {
        if (!equip.m_items[scriptSlot].isValid()) return 0;
        if (SaturatingAddI32(1, deltaQty) <= 0) {
            equip.m_items[scriptSlot] = MbItem{-1, 0};
            return 0;
        }
        return 1;
    }
    const int32_t invIdx = scriptSlot - kNumEquipSlots;
    if (invIdx < 0 || static_cast<size_t>(invIdx) >= inv.entries.size()) return 0;
    InvEntry& e = inv.entries[static_cast<size_t>(invIdx)];
    if (e.isEmpty()) return 0;

    const int32_t next = SaturatingAddI32(e.quantity, deltaQty);
    if (next <= 0) {
        inv.clearSlotInPlace(invIdx);
        return 0;
    }
    e.quantity = next;
    return e.quantity;
}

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
                     bool dstNoMerge) {
    if (srcSlot < 0) return -1;

    bool     srcIsEquip = (srcSlot < kNumEquipSlots);
    int32_t  srcItemId  = -1;
    uint32_t srcFlags   = 0;
    int32_t  srcQty     = 0;

    if (srcIsEquip) {
        const MbItem& it = srcEquip.m_items[srcSlot];
        if (!it.isValid()) return -1;
        srcItemId = it.m_itemKindNo;
        srcFlags  = it.m_itemFlags;
        srcQty    = 1;
    } else {
        const int32_t srcInvIdx = srcSlot - kNumEquipSlots;
        if (srcInvIdx >= kMaxDynamicSlotIndex) return -1;
        const InvEntry e = srcInv.getSlot(srcInvIdx);
        if (e.isEmpty()) return -1;
        srcItemId = e.item_id;
        srcFlags  = e.item_flags;
        srcQty    = e.quantity;
    }

    if (sameTroop && srcSlot == dstSlot) return dstSlot;

    const int32_t actualMove = (moveQty <= 0 || moveQty >= srcQty) ? srcQty : moveQty;
    const bool    movingAll  = (actualMove >= srcQty);

    auto deductSource = [&](int32_t n) {
        if (srcIsEquip) {
            if (n >= 1) srcEquip.m_items[srcSlot] = MbItem{-1, 0};
        } else {
            const int32_t invIdx = srcSlot - kNumEquipSlots;
            InvEntry& e = srcInv.entries[static_cast<size_t>(invIdx)];
            e.quantity -= n;
            if (e.quantity <= 0) srcInv.clearSlotInPlace(invIdx);
        }
    };

    if (dstSlot == -1) {
        deductSource(actualMove);
        if (dstNoMerge) {
            const size_t firstIdx = dstInv.entries.size();
            const int32_t inserted = InsertOrderedDynInv(
                dstInv, srcItemId, srcFlags, actualMove, -1, metaFn, stackConsumablesByUnit);
            return (inserted > 0) ? (static_cast<int32_t>(firstIdx) + kNumEquipSlots) : -1;
        }
        const int32_t dstInvIdx = dstInv.addItems(srcItemId, srcFlags, actualMove, metaFn, stackConsumablesByUnit);
        return (dstInvIdx >= 0) ? (dstInvIdx + kNumEquipSlots) : -1;
    }

    if (dstSlot < 0) return -1;

    if (dstSlot < kNumEquipSlots) {
        const MbItem displaced = dstEquip.m_items[dstSlot];
        deductSource(1);
        dstEquip.m_items[dstSlot] = MbItem{srcItemId, srcFlags};
        if (displaced.isValid()) {
            srcInv.addItems(displaced.m_itemKindNo, displaced.m_itemFlags, 1, metaFn, stackConsumablesByUnit);
        }
        return dstSlot;
    }

    const int32_t dstInvIdx = dstSlot - kNumEquipSlots;
    if (dstInvIdx >= kMaxDynamicSlotIndex) return -1;
    const InvEntry dstCur = dstInv.getSlot(dstInvIdx);

    const ItemMeta srcMeta = metaFn(srcItemId, srcFlags);
    const uint32_t normSrcFlags = NormalizeFlagsForStorage(srcItemId, srcFlags, srcMeta, stackConsumablesByUnit);
    const bool mergeable = CanMergeInStorage(srcItemId, normSrcFlags, srcMeta, stackConsumablesByUnit);

    if (dstCur.isEmpty()) {
        if (!mergeable && actualMove > 1) {
            return -1;
        }
        deductSource(actualMove);
        if (static_cast<size_t>(dstInvIdx) >= dstInv.entries.size()) {
            dstInv.entries.resize(static_cast<size_t>(dstInvIdx) + 1, InvEntry{-1, 0, 0});
        }
        dstInv.entries[static_cast<size_t>(dstInvIdx)] = InvEntry{srcItemId, normSrcFlags, actualMove};
        return dstSlot;
    }

    if (mergeable && dstCur.item_id == srcItemId && dstCur.item_flags == normSrcFlags) {
        deductSource(actualMove);
        auto& dstEntry = dstInv.entries[static_cast<size_t>(dstInvIdx)];
        dstEntry.quantity = SaturatingAddI32(dstEntry.quantity, actualMove);
        return dstSlot;
    }

    if (!movingAll) {
        return -1;
    }

    if (srcIsEquip) {
        if (dstCur.quantity != 1) return -1;
        srcEquip.m_items[srcSlot] = MbItem{dstCur.item_id, dstCur.item_flags};
        dstInv.entries[static_cast<size_t>(dstInvIdx)] = InvEntry{srcItemId, normSrcFlags, 1};
        return dstSlot;
    }

    const int32_t srcInvIdx = srcSlot - kNumEquipSlots;
    InvEntry& srcRef = srcInv.entries[static_cast<size_t>(srcInvIdx)];
    InvEntry& dstRef = dstInv.entries[static_cast<size_t>(dstInvIdx)];
    std::swap(srcRef, dstRef);
    return dstSlot;
}

void CopyInventory(MbTroopEquipment& dstEquip,
                   TroopDynInv& dstInv,
                   const MbTroopEquipment& srcEquip,
                   const TroopDynInv& srcInv,
                   int32_t mode,
                   const ItemMetaProvider& metaFn,
                   bool stackConsumablesByUnit) {
    if (mode == 0 || mode == 2) {
        if (&dstInv != &srcInv) {
            dstInv.entries.clear();
            for (const auto& e : srcInv.entries) {
                if (!e.isEmpty()) {
                    dstInv.entries.push_back(e);
                }
            }
        }
        dstInv.compactAndMerge(metaFn, stackConsumablesByUnit);
        if (mode == 2 && &dstEquip != &srcEquip) {
            dstEquip = srcEquip;
        }
        return;
    }

    if (mode == 1) {
        std::vector<InvEntry> copy = srcInv.entries;
        for (const auto& e : copy) {
            if (!e.isEmpty()) {
                dstInv.addItems(e.item_id, e.item_flags, e.quantity, metaFn, stackConsumablesByUnit);
            }
        }
    }
}

int32_t FindItemSlot(const TroopDynInv& inv, int32_t itemId, int32_t imod, int32_t startSlot) {
    if (itemId < 0) return -1;
    const int32_t effStart = (startSlot < kNumEquipSlots) ? kNumEquipSlots : startSlot;
    const size_t startIdx = static_cast<size_t>(effStart - kNumEquipSlots);
    for (size_t i = startIdx; i < inv.entries.size(); ++i) {
        const InvEntry& e = inv.entries[i];
        if (e.isEmpty() || e.item_id != itemId) continue;
        if (imod >= 0 && static_cast<int32_t>(e.getModifier()) != imod) continue;
        return static_cast<int32_t>(i) + kNumEquipSlots;
    }
    return -1;
}

} // namespace op4000

} // namespace wse2inv
