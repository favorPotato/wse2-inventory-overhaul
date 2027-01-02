#include "core/inv_core_logic.hpp"

#include <algorithm>
#include <limits>

namespace wse2inv {

bool IsCanonicalFull(int32_t itemId, uint32_t itemFlags, const ItemMeta& meta) {
    if (itemId < 0) return false;
    const uint32_t low24 = itemFlags & 0x00FFFFFFU;
    if (UsesHitPointsLow16Type(meta.itemType)) {
        return low24 == static_cast<uint32_t>(meta.maxHitPoints);
    }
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

int64_t CumulativePackShareTotal(int64_t cum, int32_t packPrice, int32_t maxAmmo) {
    if (cum == 0 || packPrice <= 0) return 0;
    if (maxAmmo <= 1) return cum * static_cast<int64_t>(packPrice);

    const bool neg = (cum < 0);
    const int64_t absCum = neg ? -cum : cum;
    int64_t rounded = (absCum * static_cast<int64_t>(packPrice) + static_cast<int64_t>(maxAmmo) / 2) /
                      static_cast<int64_t>(maxAmmo);
    if (rounded < 1) {
        rounded = 1;
    }
    return neg ? -rounded : rounded;
}

} // namespace

int32_t CalcCumulativePackShareDelta(int32_t cumBefore, int32_t deltaUnits, int32_t packPrice, int32_t maxAmmo) {
    const int64_t beforeTotal = CumulativePackShareTotal(static_cast<int64_t>(cumBefore), packPrice, maxAmmo);
    const int64_t afterTotal  = CumulativePackShareTotal(
        static_cast<int64_t>(cumBefore) + static_cast<int64_t>(deltaUnits), packPrice, maxAmmo);
    const int64_t delta = afterTotal - beforeTotal;
    return static_cast<int32_t>(std::clamp<int64_t>(
        delta, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
}

int32_t TradePriceEventCounter::recordUnits(int32_t itemId, bool isBuy, int32_t deltaUnits, int32_t maxAmmo) {
    if (itemId < 0 || deltaUnits == 0) return 0;
    const int64_t m = (maxAmmo > 0) ? static_cast<int64_t>(maxAmmo) : 1;
    int64_t& acc = m_accum[makeKey(itemId, isBuy)];
    const int64_t prevPacks = acc / m;
    acc += static_cast<int64_t>(deltaUnits);
    if (acc < 0) acc = 0;
    const int64_t newPacks = acc / m;
    const int64_t diff = (newPacks >= prevPacks) ? (newPacks - prevPacks) : (prevPacks - newPacks);
    return static_cast<int32_t>(std::min<int64_t>(diff, std::numeric_limits<int32_t>::max()));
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
        if (slot < 0 || slot >= kMaxDynamicSlotIndex) return -1;
        if (static_cast<size_t>(slot) < entries.size()) {
            entries[static_cast<size_t>(slot)] = InvEntry{itemId, normFlags, count};
        } else {
            entries.push_back(InvEntry{itemId, normFlags, count});
        }
        return slot;
    }

    int32_t lastSlot = -1;
    size_t searchStart = 0;
    for (int32_t n = 0; n < count; ++n) {
        while (searchStart < entries.size() && !entries[searchStart].isEmpty()) {
            ++searchStart;
        }
        if (searchStart >= static_cast<size_t>(kMaxDynamicSlotIndex)) {
            break;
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
    int64_t totalValue = 0;
    for (size_t i = 0; i < entries.size() && removed < count; ++i) {
        InvEntry& e = entries[i];
        if (e.isEmpty() || e.item_id != itemId) continue;

        const int32_t take = std::min(e.quantity, count - removed);
        const ItemMeta meta = metaFn(e.item_id, e.item_flags);
        totalValue += static_cast<int64_t>(meta.value) * static_cast<int64_t>(take);
        e.quantity -= take;
        removed += take;
        if (e.quantity <= 0) {
            e = InvEntry{-1, 0, 0};
        }
    }
    outTotalValue = static_cast<int32_t>(std::clamp<int64_t>(
        totalValue, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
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
            e = InvEntry{-1, 0, 0};
        }
    }
    return removed;
}

int32_t TroopDynInv::countByItemId(int32_t itemId) const {
    if (itemId < 0) return 0;
    int64_t total = 0;
    for (const auto& e : entries) {
        if (!e.isEmpty() && e.item_id == itemId) {
            total += static_cast<int64_t>(e.quantity);
        }
    }
    return static_cast<int32_t>(std::min<int64_t>(total, std::numeric_limits<int32_t>::max()));
}

void TroopDynInv::compactAndMerge(const ItemMetaProvider& metaFn, bool stackConsumablesByUnit) {
    std::vector<InvEntry> compacted;
    compacted.reserve(std::min<size_t>(entries.size(), kMaxSaveEntriesPerTroop));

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
                } else if (compacted.size() < kMaxSaveEntriesPerTroop) {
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
                if (!merged && compacted.size() < kMaxSaveEntriesPerTroop) {
                    compacted.push_back(InvEntry{e.item_id, normFlags, e.quantity});
                }
            }
        } else {
            const size_t q = static_cast<size_t>((e.quantity > 0) ? e.quantity : 1);
            const size_t avail = (compacted.size() < kMaxSaveEntriesPerTroop)
                                     ? (kMaxSaveEntriesPerTroop - compacted.size())
                                     : 0U;
            const size_t emit = std::min(q, avail);
            for (size_t k = 0; k < emit; ++k) {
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
            const int32_t consumed = static_cast<int32_t>(it.getConsumedAmmo());
            const int32_t maxA = (meta.maxAmmo > 0) ? meta.maxAmmo : 1;
            const int32_t rem = maxA - consumed;
            if (rem > 0) {
                const uint32_t normFlags = it.m_itemFlags & 0xFF000000U;
                addItems(it.m_itemKindNo, normFlags, rem, metaFn, true);
            }
        } else {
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
    const uint32_t count = static_cast<uint32_t>(
        std::min<size_t>(entries.size(), kMaxSaveEntriesPerTroop));
    writeU32(count);
    for (uint32_t i = 0; i < count; ++i) {
        const InvEntry& e = entries[i];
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
                        entries.push_back(InvEntry{itemId, normFlags, qty});
                    } else {
                        const int32_t consumed = static_cast<int32_t>(cleanFlags & 0xFFU);
                        const int32_t rem = std::max(0, effMax - consumed);
                        const int32_t totalUnits = SaturatingMulI32(rem, qty);
                        if (totalUnits > 0) {
                            entries.push_back(InvEntry{itemId, normFlags, totalUnits});
                        }
                    }
                } else {
                    if (savedUnitStacked) {
                        const uint32_t baseImod = cleanFlags & 0xFF000000U;
                        const int32_t fullBags = qty / effMax;
                        const int32_t remUnits = qty % effMax;
                        if (fullBags > 0) {
                            entries.push_back(InvEntry{itemId, baseImod, fullBags});
                        }
                        if (remUnits > 0) {
                            const int32_t consumed = std::min(effMax - remUnits, 255);
                            const uint32_t remFlags = baseImod | (static_cast<uint32_t>(consumed) & 0xFFU);
                            entries.push_back(InvEntry{itemId, remFlags, 1});
                        }
                    } else {
                        entries.push_back(InvEntry{itemId, cleanFlags, qty});
                    }
                }
            } else {
                entries.push_back(InvEntry{itemId, flags, qty});
            }
        }
        compactAndMerge(metaFn, stackConsumablesByUnit);
        return true;
    }

    if (first >= -1) {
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

    return false;
}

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

    if (inv.entries.size() >= static_cast<size_t>(kMaxDynamicSlotIndex)) return 0;
    const size_t remainingCap = static_cast<size_t>(kMaxDynamicSlotIndex) - inv.entries.size();
    if (static_cast<size_t>(numEntries) > remainingCap) return 0;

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
