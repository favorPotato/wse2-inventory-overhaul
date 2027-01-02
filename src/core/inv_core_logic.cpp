#include "core/inv_core_logic.hpp"

#include <algorithm>
#include <cmath>

namespace wse2inv {

bool IsCanonicalFull(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta) {
    if (itemId < 0) return false;
    const uint32_t low24 = itemFlags & 0x00FFFFFFU;
    if (UsesHitPointsLow16Type(meta.itemType)) {
        return low24 == static_cast<uint32_t>(meta.maxHitPoints);
    }
    // Ammo / charged ranged / consumables / melee / armor / non-consumable goods / books:
    // canonical full state has low24 == 0.
    return low24 == 0U;
}

bool CanMergeInStorage(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta, bool stackConsumablesByUnit) {
    if (itemId < 0) return false;
    if (meta.isConsumable()) {
        return stackConsumablesByUnit;
    }
    return IsCanonicalFull(itemId, itemFlags, meta);
}

uint32_t NormalizeFlagsForStorage(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta, bool stackConsumablesByUnit) {
    if (itemId < 0) return 0U;
    if (meta.isConsumable() && stackConsumablesByUnit) {
        // Clear low 24 bits (byte0 = 0), preserve imod in bits 24..31
        return itemFlags & 0xFF000000U;
    }
    return itemFlags;
}

float CalcUnitWeight(const ItemMeta& meta, bool stackConsumablesByUnit) {
    if (meta.isConsumable() && stackConsumablesByUnit && meta.maxAmmo > 0) {
        return meta.weight / static_cast<float>(meta.maxAmmo);
    }
    return meta.weight;
}

namespace {

int32_t CumulativePackShareTotal(int32_t cum, int32_t packPrice, int32_t maxAmmo) {
    if (cum == 0 || packPrice <= 0) return 0;
    if (maxAmmo <= 1) return cum * packPrice;

    const bool neg = (cum < 0);
    const int64_t absCum = neg ? -static_cast<int64_t>(cum) : static_cast<int64_t>(cum);
    int64_t rounded = (absCum * static_cast<int64_t>(packPrice) + static_cast<int64_t>(maxAmmo) / 2) /
                      static_cast<int64_t>(maxAmmo);
    if (rounded < 1) {
        rounded = 1; // Floor of 1 denar for any positive unit purchase
    }
    return static_cast<int32_t>(neg ? -rounded : rounded);
}

} // namespace

int32_t CalcCumulativePackShareDelta(int32_t cumBefore, int32_t deltaUnits, int32_t packPrice, int32_t maxAmmo) {
    const int32_t beforeTotal = CumulativePackShareTotal(cumBefore, packPrice, maxAmmo);
    const int32_t afterTotal  = CumulativePackShareTotal(cumBefore + deltaUnits, packPrice, maxAmmo);
    return afterTotal - beforeTotal;
}

int32_t TradePriceEventCounter::recordUnits(int32_t itemId, bool isBuy, int32_t deltaUnits, int32_t maxAmmo) {
    if (itemId < 0 || deltaUnits == 0) return 0;
    const int32_t m = (maxAmmo > 0) ? maxAmmo : 1;
    int32_t& acc = m_accum[makeKey(itemId, isBuy)];
    const int32_t prevPacks = acc / m;
    acc += deltaUnits;
    if (acc < 0) acc = 0;
    const int32_t newPacks = acc / m;
    return (newPacks >= prevPacks) ? (newPacks - prevPacks) : (prevPacks - newPacks);
}

void TroopDynInv::setSlot(int32_t invIdx, int32_t itemId, uint32_t itemFlags) {
    if (invIdx < 0 || invIdx >= kMaxDynamicSlotIndex) return;
    if (itemId < 0) {
        clearSlotInPlace(invIdx);
        return;
    }
    const size_t idx = static_cast<size_t>(invIdx);
    if (idx >= entries.size()) {
        entries.resize(idx + 1, InvEntry{-1, 0, 0});
    }
    // Spec 2.3 invariant: writing a new item into slot >= 10 ALWAYS resets quantity = 1
    entries[idx] = InvEntry{itemId, itemFlags, 1};
}

int32_t TroopDynInv::addItems(int32_t itemId,
                              uint32_t itemFlags,
                              int32_t count,
                              const ItemMetaProvider& metaFn,
                              bool stackConsumablesByUnit) {
    if (itemId < 0 || count <= 0) return -1;

    const ItemMeta meta = metaFn(itemId, itemFlags);
    const uint32_t normFlags = NormalizeFlagsForStorage(itemId, itemFlags, meta, stackConsumablesByUnit);
    const bool mergeable = CanMergeInStorage(itemId, normFlags, meta, stackConsumablesByUnit);

    if (mergeable) {
        for (size_t i = 0; i < entries.size(); ++i) {
            InvEntry& e = entries[i];
            if (!e.isEmpty() && e.item_id == itemId && e.item_flags == normFlags) {
                e.quantity = SaturatingAddI32(e.quantity, count);
                return static_cast<int32_t>(i);
            }
        }
        const int32_t slot = getFirstFreeSlot();
        if (static_cast<size_t>(slot) < entries.size()) {
            entries[static_cast<size_t>(slot)] = InvEntry{itemId, normFlags, count};
        } else {
            entries.push_back(InvEntry{itemId, normFlags, count});
        }
        return slot;
    }

    // Non-mergeable: each unit is an independent quantity = 1 entry (O(N + count) forward hole scan)
    int32_t lastSlot = -1;
    size_t searchStart = 0;
    for (int32_t n = 0; n < count; ++n) {
        while (searchStart < entries.size() && !entries[searchStart].isEmpty()) {
            ++searchStart;
        }
        if (searchStart < entries.size()) {
            entries[searchStart] = InvEntry{itemId, normFlags, 1};
            lastSlot = static_cast<int32_t>(searchStart);
            ++searchStart;
        } else {
            lastSlot = static_cast<int32_t>(entries.size());
            entries.push_back(InvEntry{itemId, normFlags, 1});
            searchStart = entries.size();
        }
    }
    return lastSlot;
}

int32_t TroopDynInv::removeByItemId(int32_t itemId,
                                    int32_t count,
                                    const ItemMetaProvider& metaFn,
                                    int32_t& outTotalValue) {
    outTotalValue = 0;
    if (itemId < 0 || count <= 0) return 0;

    int32_t removed = 0;
    for (size_t i = 0; i < entries.size() && removed < count; ++i) {
        InvEntry& e = entries[i];
        if (e.isEmpty() || e.item_id != itemId) continue;

        const int32_t take = std::min(e.quantity, count - removed);
        const ItemMeta meta = metaFn(e.item_id, e.item_flags);
        outTotalValue += meta.value * take;
        e.quantity -= take;
        removed += take;
        if (e.quantity <= 0) {
            e = InvEntry{-1, 0, 0}; // Invariant 3: clear in-place
        }
    }
    return removed;
}

int32_t TroopDynInv::removeByExactKey(int32_t itemId, uint32_t itemFlags, int32_t count) {
    if (itemId < 0 || count <= 0) return 0;

    int32_t removed = 0;
    for (size_t i = 0; i < entries.size() && removed < count; ++i) {
        InvEntry& e = entries[i];
        if (e.isEmpty() || e.item_id != itemId || e.item_flags != itemFlags) continue;

        const int32_t take = std::min(e.quantity, count - removed);
        e.quantity -= take;
        removed += take;
        if (e.quantity <= 0) {
            e = InvEntry{-1, 0, 0}; // Invariant 3: clear in-place
        }
    }
    return removed;
}

int32_t TroopDynInv::countByItemId(int32_t itemId) const {
    if (itemId < 0) return 0;
    int32_t total = 0;
    for (const auto& e : entries) {
        if (!e.isEmpty() && e.item_id == itemId) {
            total += e.quantity;
        }
    }
    return total;
}

void TroopDynInv::compactAndMerge(const ItemMetaProvider& metaFn, bool stackConsumablesByUnit) {
    std::vector<InvEntry> compacted;
    compacted.reserve(entries.size());

    const bool useHashIndex = (entries.size() > 16);
    std::unordered_map<uint64_t, size_t> mergeIndex;
    if (useHashIndex) {
        mergeIndex.reserve(entries.size());
    }

    for (const auto& e : entries) {
        if (e.isEmpty()) continue;

        const ItemMeta meta = metaFn(e.item_id, e.item_flags);
        const uint32_t normFlags = NormalizeFlagsForStorage(e.item_id, e.item_flags, meta, stackConsumablesByUnit);
        const bool mergeable = CanMergeInStorage(e.item_id, normFlags, meta, stackConsumablesByUnit);

        if (mergeable) {
            if (useHashIndex) {
                const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(e.item_id)) << 32) |
                                     static_cast<uint64_t>(normFlags);
                auto it = mergeIndex.find(key);
                if (it != mergeIndex.end()) {
                    compacted[it->second].quantity = SaturatingAddI32(compacted[it->second].quantity, e.quantity);
                } else {
                    mergeIndex.emplace(key, compacted.size());
                    compacted.push_back(InvEntry{e.item_id, normFlags, e.quantity});
                }
            } else {
                bool merged = false;
                for (auto& dst : compacted) {
                    if (dst.item_id == e.item_id && dst.item_flags == normFlags) {
                        dst.quantity = SaturatingAddI32(dst.quantity, e.quantity);
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    compacted.push_back(InvEntry{e.item_id, normFlags, e.quantity});
                }
            }
        } else {
            // Preserve individual entries (quantity=1 for non-mergeable)
            const int32_t q = (e.quantity > 0) ? e.quantity : 1;
            for (int32_t k = 0; k < q; ++k) {
                compacted.push_back(InvEntry{e.item_id, normFlags, 1});
            }
        }
    }

    entries.swap(compacted);
}

void TroopDynInv::sortByValue(const ItemMetaProvider& metaFn, bool stackConsumablesByUnit) {
    compactAndMerge(metaFn, stackConsumablesByUnit);
    struct KeyedEntry {
        InvEntry entry;
        int32_t  value;
    };
    std::vector<KeyedEntry> keyed;
    keyed.reserve(entries.size());
    for (const auto& e : entries) {
        keyed.push_back(KeyedEntry{e, metaFn(e.item_id, e.item_flags).value});
    }
    std::stable_sort(keyed.begin(), keyed.end(), [](const KeyedEntry& a, const KeyedEntry& b) {
        if (a.value != b.value) return a.value > b.value;
        if (a.entry.item_id != b.entry.item_id) return a.entry.item_id < b.entry.item_id;
        return a.entry.item_flags < b.entry.item_flags;
    });
    for (size_t i = 0; i < keyed.size(); ++i) {
        entries[i] = keyed[i].entry;
    }
}

void TroopDynInv::migrateFromVanilla96(const MbItem legacy[kVanillaMaxInvSlots],
                                       const ItemMetaProvider& metaFn,
                                       bool stackConsumablesByUnit) {
    entries.clear();
    for (int i = 0; i < kVanillaMaxInvSlots; ++i) {
        const MbItem& it = legacy[i];
        if (!it.isValid()) continue;

        const ItemMeta meta = metaFn(it.m_itemKindNo, it.m_itemFlags);
        if (meta.isConsumable() && stackConsumablesByUnit) {
            // Remaining units = max(0, maxAmmo - byte0)
            const int32_t consumed = static_cast<int32_t>(it.getConsumedAmmo());
            const int32_t maxA = (meta.maxAmmo > 0) ? meta.maxAmmo : 1;
            const int32_t rem = maxA - consumed;
            if (rem > 0) {
                const uint32_t normFlags = it.m_itemFlags & 0xFF000000U;
                addItems(it.m_itemKindNo, normFlags, rem, metaFn, true);
            }
        } else {
            // Either non-consumable (merges iff IsCanonicalFull) or consumable with stack_by_unit=0 (kept qty=1)
            addItems(it.m_itemKindNo, it.m_itemFlags, 1, metaFn, stackConsumablesByUnit);
        }
    }
}

void TroopDynInv::serializeV1(const WriteI32Fn& writeI32,
                              const WriteU32Fn& writeU32,
                              const ItemMetaProvider& metaFn,
                              bool stackConsumablesByUnit) {
    compactAndMerge(metaFn, stackConsumablesByUnit);
    writeI32(kSaveMagicV1);
    const uint32_t count = static_cast<uint32_t>(entries.size());
    writeU32(count);
    for (const auto& e : entries) {
        uint32_t outFlags = e.item_flags;
        const ItemMeta meta = metaFn(e.item_id, e.item_flags);
        if (meta.isConsumable()) {
            if (stackConsumablesByUnit) {
                outFlags = (e.item_flags & 0xFF000000U) | kSaveV1FlagUnitStacked;
            } else {
                outFlags = e.item_flags & ~kSaveV1FlagUnitStacked;
            }
        }
        writeI32(e.item_id);
        writeU32(outFlags);
        writeI32(e.quantity);
    }
}

bool TroopDynInv::deserializeAuto(const ReadI32Fn& readI32,
                                  const ReadU32Fn& readU32,
                                  const ItemMetaProvider& metaFn,
                                  bool stackConsumablesByUnit) {
    entries.clear();
    const int32_t first = readI32();

    if (first == kSaveMagicV1) {
        const uint32_t count = readU32();
        if (count > kMaxSaveEntriesPerTroop) {
            return false;
        }
        entries.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const int32_t  itemId = readI32();
            const uint32_t flags  = readU32();
            const int32_t  qty    = readI32();
            if (itemId < 0 || qty <= 0) continue;

            const ItemMeta meta = metaFn(itemId, flags & ~kSaveV1FlagUnitStacked);
            if (meta.isConsumable()) {
                const bool savedUnitStacked = (flags & kSaveV1FlagUnitStacked) != 0U;
                const uint32_t cleanFlags = flags & ~kSaveV1FlagUnitStacked;
                const int32_t effMax = (meta.maxAmmo > 0) ? meta.maxAmmo : 1;

                if (stackConsumablesByUnit) {
                    const uint32_t normFlags = cleanFlags & 0xFF000000U;
                    if (savedUnitStacked) {
                        addItems(itemId, normFlags, qty, metaFn, true);
                    } else {
                        // Migrating V1 save written under stack_consumables_by_unit=0 (bag mode) -> 1 (unit mode):
                        // Each bag (including untouched byte0 == 0) represents max(0, maxAmmo - byte0) units.
                        const int32_t consumed = static_cast<int32_t>(cleanFlags & 0xFFU);
                        const int32_t rem = std::max(0, effMax - consumed);
                        const int32_t totalUnits = SaturatingMulI32(rem, qty);
                        if (totalUnits > 0) {
                            addItems(itemId, normFlags, totalUnits, metaFn, true);
                        }
                    }
                } else {
                    if (savedUnitStacked) {
                        // Migrating V1 save written under stack_consumables_by_unit=1 (unit mode) -> 0 (bag mode):
                        // Split units losslessly back into full bags + optional remainder bag.
                        const uint32_t baseImod = cleanFlags & 0xFF000000U;
                        const int32_t fullBags = qty / effMax;
                        const int32_t remUnits = qty % effMax;
                        if (fullBags > 0) {
                            addItems(itemId, baseImod, fullBags, metaFn, false);
                        }
                        if (remUnits > 0) {
                            const int32_t consumed = std::min(effMax - remUnits, 255);
                            const uint32_t remFlags = baseImod | (static_cast<uint32_t>(consumed) & 0xFFU);
                            addItems(itemId, remFlags, 1, metaFn, false);
                        }
                    } else {
                        addItems(itemId, cleanFlags, qty, metaFn, false);
                    }
                }
            } else {
                addItems(itemId, flags, qty, metaFn, stackConsumablesByUnit);
            }
        }
        return true;
    }

    if (first >= -1) {
        // Legacy 96-slot format: first is legacy[0].m_itemKindNo
        MbItem legacy[kVanillaMaxInvSlots];
        legacy[0].m_itemKindNo = first;
        legacy[0].m_itemFlags  = readU32();
        for (int i = 1; i < kVanillaMaxInvSlots; ++i) {
            legacy[i].m_itemKindNo = readI32();
            legacy[i].m_itemFlags  = readU32();
        }
        migrateFromVanilla96(legacy, metaFn, stackConsumablesByUnit);
        return true;
    }

    // Unknown negative magic (< -1): abort safely
    return false;
}

// ---------------------------------------------------------------------------
// Pure Engine Parity Helpers (verified against mb_warband_wse2_x64.exe)
// ---------------------------------------------------------------------------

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

    // Branch 1: g_canEquipExtraFlag != 0 (0x24f431..0x24f531)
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

    // Branch 2 (default): g_canEquipExtraFlag == 0 (0x24f536..0x24f701)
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

    int32_t removed = inv.removeByItemId(itemId, count, metaFn, outTotalValue);
    // Match vanilla behavior (0x0e0859): if still short, remove from m_equipment[0..9]
    for (int32_t s = 0; s < kNumEquipSlots && removed < count; ++s) {
        MbItem& eq = equip.m_items[s];
        if (eq.m_itemKindNo == itemId) {
            outTotalValue += metaFn(eq.m_itemKindNo, eq.m_itemFlags).value;
            eq = MbItem{-1, 0};
            ++removed;
        }
    }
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

    // Loop 1 (0x1401d7450..0x1401d74cb): unconditionally copy kItpAlwaysLoot items with original flags.
    for (const auto& al : alwaysLoot) {
        dstInv.addItems(al.item_id, al.item_flags, al.quantity, metaFn, stackConsumablesByUnit);
    }

    if (totalWeight <= 0) return;

    // Loop 2 (0x1401d7500..0x1401d761a): 10 random draws against denom = max(50, totalWeight).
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
            // Spec 2.3: srcInv entries are sampled unit-by-unit (weight=e.quantity -> yield 1 unit);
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

// ---------------------------------------------------------------------------
// Pure VM Opcode Logic 4000..4005 (Spec 2.4)
// ---------------------------------------------------------------------------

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
        // >= 1 clamps to 1 (single-item equipment invariant)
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
        const int32_t res = 1 + deltaQty;
        if (res <= 0) {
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
    if (sameTroop && srcSlot == dstSlot) return dstSlot;

    // Inspect source
    bool    srcIsEquip = (srcSlot < kNumEquipSlots);
    int32_t srcItemId  = -1;
    uint32_t srcFlags  = 0;
    int32_t srcQty     = 0;

    if (srcIsEquip) {
        const MbItem& it = srcEquip.m_items[srcSlot];
        if (!it.isValid()) return -1;
        srcItemId = it.m_itemKindNo;
        srcFlags  = it.m_itemFlags;
        srcQty    = 1;
    } else {
        const InvEntry e = srcInv.getSlot(srcSlot - kNumEquipSlots);
        if (e.isEmpty()) return -1;
        srcItemId = e.item_id;
        srcFlags  = e.item_flags;
        srcQty    = e.quantity;
    }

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

    // Case 1: dstSlot == -1 (auto merge or first free slot in dstInv)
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

    // Case 2: dstSlot in 0..9 (equip 1 item; return displaced old equipment to srcInv)
    if (dstSlot < kNumEquipSlots) {
        const MbItem displaced = dstEquip.m_items[dstSlot];
        deductSource(1);
        dstEquip.m_items[dstSlot] = MbItem{srcItemId, srcFlags};
        if (displaced.isValid()) {
            srcInv.addItems(displaced.m_itemKindNo, displaced.m_itemFlags, 1, metaFn, stackConsumablesByUnit);
        }
        return dstSlot;
    }

    // Case 3: dstSlot >= 10 (specific inventory slot)
    const int32_t dstInvIdx = dstSlot - kNumEquipSlots;
    if (dstInvIdx >= kMaxDynamicSlotIndex) return -1;
    const InvEntry dstCur = dstInv.getSlot(dstInvIdx);

    const ItemMeta srcMeta = metaFn(srcItemId, srcFlags);
    const uint32_t normSrcFlags = NormalizeFlagsForStorage(srcItemId, srcFlags, srcMeta, stackConsumablesByUnit);
    const bool mergeable = CanMergeInStorage(srcItemId, normSrcFlags, srcMeta, stackConsumablesByUnit);

    if (dstCur.isEmpty()) {
        if (!mergeable && actualMove > 1) {
            // Non-mergeable can only put 1 in a single explicit slot
            return -1;
        }
        deductSource(actualMove);
        if (static_cast<size_t>(dstInvIdx) >= dstInv.entries.size()) {
            dstInv.entries.resize(static_cast<size_t>(dstInvIdx) + 1, InvEntry{-1, 0, 0});
        }
        dstInv.entries[static_cast<size_t>(dstInvIdx)] = InvEntry{srcItemId, normSrcFlags, actualMove};
        return dstSlot;
    }

    // Target occupied with same key & mergeable
    if (mergeable && dstCur.item_id == srcItemId && dstCur.item_flags == normSrcFlags) {
        deductSource(actualMove);
        auto& dstEntry = dstInv.entries[static_cast<size_t>(dstInvIdx)];
        dstEntry.quantity = SaturatingAddI32(dstEntry.quantity, actualMove);
        return dstSlot;
    }

    // Target occupied with different item (or non-mergeable):
    // Spec 2.4: swap if moving entire stack; reject (-1) if partial split!
    if (!movingAll) {
        return -1;
    }

    if (srcIsEquip) {
        // Swapping equip slot with inventory slot only works if dst has quantity == 1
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
            dstInv.compactAndMerge(metaFn, stackConsumablesByUnit);
        }
        if (mode == 2 && &dstEquip != &srcEquip) {
            dstEquip = srcEquip;
        }
        return;
    }

    if (mode == 1) {
        // Snapshot entries first in case dstInv == srcInv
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

bool ReorderOrderedDynInv(TroopDynInv& inv,
                          int32_t srcSlotIdx,
                          int32_t dstSlotIdx,
                          int32_t* outNewSlotIdx) {
    if (outNewSlotIdx) *outNewSlotIdx = -1;
    if (srcSlotIdx < 0 || static_cast<size_t>(srcSlotIdx) >= inv.entries.size()) return false;
    if (inv.entries[static_cast<size_t>(srcSlotIdx)].isEmpty()) return false;

    std::vector<size_t>   slotIndices;
    std::vector<InvEntry> nonEmpty;
    slotIndices.reserve(inv.entries.size());
    nonEmpty.reserve(inv.entries.size());

    int32_t srcPos = -1;
    int32_t dstPos = -1;
    for (size_t i = 0; i < inv.entries.size(); ++i) {
        if (inv.entries[i].isEmpty()) continue;
        if (static_cast<int32_t>(i) == srcSlotIdx) srcPos = static_cast<int32_t>(nonEmpty.size());
        if (dstSlotIdx >= 0 && static_cast<int32_t>(i) == dstSlotIdx) dstPos = static_cast<int32_t>(nonEmpty.size());
        slotIndices.push_back(i);
        nonEmpty.push_back(inv.entries[i]);
    }
    if (srcPos < 0) return false;
    if (dstSlotIdx < 0) {
        dstPos = static_cast<int32_t>(nonEmpty.size()) - 1;
    } else if (dstPos < 0) {
        return false;
    }
    if (srcPos == dstPos) return false;

    const InvEntry moved = nonEmpty[static_cast<size_t>(srcPos)];
    nonEmpty.erase(nonEmpty.begin() + srcPos);
    nonEmpty.insert(nonEmpty.begin() + dstPos, moved);
    for (size_t k = 0; k < slotIndices.size(); ++k) {
        inv.entries[slotIndices[k]] = nonEmpty[k];
    }
    if (outNewSlotIdx) {
        *outNewSlotIdx = static_cast<int32_t>(slotIndices[static_cast<size_t>(dstPos)]);
    }
    return true;
}

bool ReorderOrderedVanillaInv(MbItem* items,
                              int32_t cap,
                              int32_t srcInvIdx,
                              int32_t dstInvIdx,
                              int32_t* outNewSlotIdx) {
    if (outNewSlotIdx) *outNewSlotIdx = -1;
    if (!items || cap <= 0 || srcInvIdx < 0 || srcInvIdx >= cap) return false;
    if (!items[srcInvIdx].isValid()) return false;

    std::vector<MbItem> valid;
    valid.reserve(static_cast<size_t>(cap));

    int32_t srcPos = -1;
    int32_t dstPos = -1;
    for (int32_t i = 0; i < cap; ++i) {
        if (!items[i].isValid()) continue;
        if (i == srcInvIdx) srcPos = static_cast<int32_t>(valid.size());
        if (dstInvIdx >= 0 && i == dstInvIdx) dstPos = static_cast<int32_t>(valid.size());
        valid.push_back(items[i]);
    }
    if (srcPos < 0) return false;
    if (dstInvIdx < 0) {
        dstPos = static_cast<int32_t>(valid.size()) - 1;
    } else if (dstPos < 0) {
        return false;
    }
    if (srcPos == dstPos) return false;

    const MbItem moved = valid[static_cast<size_t>(srcPos)];
    valid.erase(valid.begin() + srcPos);
    valid.insert(valid.begin() + dstPos, moved);

    for (size_t k = 0; k < valid.size(); ++k) {
        items[k] = valid[k];
    }
    for (int32_t i = static_cast<int32_t>(valid.size()); i < cap; ++i) {
        items[i] = MbItem{-1, 0};
    }
    if (outNewSlotIdx) {
        *outNewSlotIdx = dstPos;
    }
    return true;
}

int32_t InsertOrderedDynInv(TroopDynInv& inv,
                            int32_t itemId,
                            uint32_t itemFlags,
                            int32_t count,
                            int32_t insertBeforeSlotIdx,
                            const ItemMetaProvider& metaFn,
                            bool stackConsumablesByUnit) {
    if (itemId < 0 || count <= 0) return 0;
    const ItemMeta meta = metaFn(itemId, itemFlags);
    const uint32_t normFlags = NormalizeFlagsForStorage(itemId, itemFlags, meta, stackConsumablesByUnit);
    const bool unpack = ShouldUnpackOrderedEntry(meta, count);
    const int32_t numEntries = unpack ? count : 1;
    const int32_t perQty     = unpack ? 1 : count;

    if (insertBeforeSlotIdx >= 0 && static_cast<size_t>(insertBeforeSlotIdx) < inv.entries.size()) {
        inv.entries.insert(inv.entries.begin() + insertBeforeSlotIdx,
                           static_cast<size_t>(numEntries),
                           InvEntry{itemId, normFlags, perQty});
    } else {
        inv.entries.insert(inv.entries.end(),
                           static_cast<size_t>(numEntries),
                           InvEntry{itemId, normFlags, perQty});
    }
    return count;
}

int32_t InsertOrderedVanillaInv(MbItem* items,
                                int32_t cap,
                                int32_t itemId,
                                uint32_t itemFlags,
                                int32_t count,
                                int32_t insertBeforeInvIdx) {
    if (!items || cap <= 0 || itemId < 0 || count <= 0) return 0;

    std::vector<MbItem> valid;
    valid.reserve(static_cast<size_t>(cap));
    int32_t insertPos = -1;
    for (int32_t i = 0; i < cap; ++i) {
        if (!items[i].isValid()) continue;
        if (insertBeforeInvIdx >= 0 && i == insertBeforeInvIdx) {
            insertPos = static_cast<int32_t>(valid.size());
        }
        valid.push_back(items[i]);
    }
    if (static_cast<int64_t>(valid.size()) + static_cast<int64_t>(count) > static_cast<int64_t>(cap)) {
        return 0;
    }
    if (insertPos < 0) {
        insertPos = static_cast<int32_t>(valid.size());
    }
    valid.insert(valid.begin() + insertPos, static_cast<size_t>(count), MbItem{itemId, itemFlags});
    for (size_t k = 0; k < valid.size(); ++k) {
        items[k] = valid[k];
    }
    for (int32_t i = static_cast<int32_t>(valid.size()); i < cap; ++i) {
        items[i] = MbItem{-1, 0};
    }
    return count;
}

} // namespace wse2inv
