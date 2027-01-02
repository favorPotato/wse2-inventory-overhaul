#include "ui/session_model.hpp"
#include "ui/text_format.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace wse2inv {

// ===========================================================================
// 1. 5-Category Bannerlord Classification & Misc Sub-Order
// ===========================================================================

UiCategory ClassifyItemCategory(uint8_t itemType) {
    switch (itemType) {
        case kItemTypeOneHanded:
        case kItemTypeTwoHanded:
        case kItemTypePolearm:
        case kItemTypeArrows:
        case kItemTypeBolts:
        case kItemTypeShield:
        case kItemTypeBow:
        case kItemTypeCrossbow:
        case kItemTypeThrown:
        case kItemTypePistol:
        case kItemTypeMusket:
        case kItemTypeBullets:
            return UiCategory::Weapons;
        case kItemTypeHeadArmor:
        case kItemTypeBodyArmor:
        case kItemTypeFootArmor:
        case kItemTypeHandArmor:
            return UiCategory::Armor;
        case kItemTypeHorse:
            return UiCategory::Mounts;
        default:
            return UiCategory::Misc;
    }
}

int32_t ClassifyMiscSubOrder(uint8_t itemType, uint64_t properties) {
    // Spec 4.4: Inside Misc, Type-sort groups Food (0) -> Trade Goods (1) -> Other (2)
    if ((properties & kItpFood) != 0ULL) {
        return 0;
    }
    if (itemType == kItemTypeGoods) {
        return ((properties & kItpConsumable) != 0ULL) ? 0 : 1;
    }
    return 2;
}

int32_t GetDefaultEquipSlotForItemType(uint8_t itemType) {
    switch (itemType) {
        case kItemTypeOneHanded:
        case kItemTypeTwoHanded:
        case kItemTypePolearm:
        case kItemTypeArrows:
        case kItemTypeBolts:
        case kItemTypeShield:
        case kItemTypeBow:
        case kItemTypeCrossbow:
        case kItemTypeThrown:
        case kItemTypePistol:
        case kItemTypeMusket:
        case kItemTypeBullets:
            return 0; // weapon slots 0..3
        case kItemTypeHeadArmor: return 4;
        case kItemTypeBodyArmor: return 5;
        case kItemTypeFootArmor: return 6;
        case kItemTypeHandArmor: return 7;
        case kItemTypeHorse:     return 8;
        default:                 return -1;
    }
}

ModifierTier ClassifyModifierTier(int32_t imod, float priceFactor) {
    if (imod <= 0 || imod >= kImodMaxCount) {
        return ModifierTier::Plain;
    }
    if (imod == 37) {
        return ModifierTier::Plain; // imod_fresh
    }
    if (imod == 42) {
        return ModifierTier::Good; // imod_large_bag
    }

    static constexpr float kDefaultImodPriceFactors[kImodMaxCount] = {
        1.00f,  //  0 plain
        0.50f,  //  1 cracked
        0.55f,  //  2 rusty
        0.65f,  //  3 bent
        0.72f,  //  4 chipped
        0.75f,  //  5 battered
        0.80f,  //  6 poor
        0.83f,  //  7 crude
        0.86f,  //  8 old
        0.90f,  //  9 cheap
        1.90f,  // 10 fine
        2.50f,  // 11 well_made
        1.60f,  // 12 sharp
        3.50f,  // 13 balanced
        6.70f,  // 14 tempered
        8.50f,  // 15 deadly
        14.50f, // 16 exquisite
        17.50f, // 17 masterwork
        1.90f,  // 18 heavy
        4.90f,  // 19 strong
        3.20f,  // 20 powerful
        0.50f,  // 21 tattered
        0.70f,  // 22 ragged
        0.60f,  // 23 rough
        1.70f,  // 24 sturdy
        2.60f,  // 25 thick
        3.90f,  // 26 hardened
        6.50f,  // 27 reinforced
        2.50f,  // 28 superb
        11.50f, // 29 lordly
        0.40f,  // 30 lame
        0.60f,  // 31 swaybacked
        0.90f,  // 32 stubborn
        1.80f,  // 33 timid
        1.80f,  // 34 meek
        6.50f,  // 35 spirited
        14.50f, // 36 champion
        1.00f,  // 37 fresh
        1.00f,  // 38 day_old
        0.90f,  // 39 two_day_old
        0.40f,  // 40 smelling
        0.05f,  // 41 rotten
        1.90f,  // 42 large_bag
    };

    const float pf = (priceFactor > 0.0f) ? priceFactor : kDefaultImodPriceFactors[imod];
    if (pf <= 0.55f) return ModifierTier::Broken;
    if (pf < 0.95f)  return ModifierTier::Worn;
    if (pf <= 1.05f) return ModifierTier::Plain;
    if (pf <= 2.60f) return ModifierTier::Good;
    if (pf <= 5.50f) return ModifierTier::Fine;
    if (pf <= 10.00f) return ModifierTier::Rare;
    return ModifierTier::Masterwork;
}

// ===========================================================================
// 2. ItemLockSet & 64-bit Exact Visual Row Aggregation
// ===========================================================================

bool ItemLockSet::isLocked(int32_t itemId, uint8_t imod) const {
    if (itemId < 0) return false;
    return m_keys.find(makeKey(itemId, imod)) != m_keys.end();
}

void ItemLockSet::setLocked(int32_t itemId, uint8_t imod, bool locked) {
    if (itemId < 0) return;
    const uint64_t k = makeKey(itemId, imod);
    if (locked) m_keys.insert(k);
    else m_keys.erase(k);
}

bool ItemLockSet::toggle(int32_t itemId, uint8_t imod) {
    if (itemId < 0) return false;
    const uint64_t k = makeKey(itemId, imod);
    auto it = m_keys.find(k);
    if (it != m_keys.end()) {
        m_keys.erase(it);
        return false;
    }
    m_keys.insert(k);
    return true;
}

std::string ItemLockSet::serializeText() const {
    std::vector<uint64_t> sorted(m_keys.begin(), m_keys.end());
    std::sort(sorted.begin(), sorted.end());
    std::ostringstream oss;
    oss << "# wse2_inv locked items (item_id:imod)\n";
    for (uint64_t k : sorted) {
        const int32_t itemId = static_cast<int32_t>(k >> 8);
        const uint32_t imod  = static_cast<uint32_t>(k & 0xFFU);
        oss << itemId << ":" << imod << "\n";
    }
    return oss.str();
}

void ItemLockSet::deserializeText(const std::string& content) {
    m_keys.clear();
    std::istringstream iss(content);
    std::string line;
    while (std::getline(iss, line)) {
        size_t start = 0;
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
        if (start >= line.size() || line[start] == '#' || line[start] == ';') continue;

        const size_t colon = line.find(':', start);
        if (colon == std::string::npos) continue;

        const char* idStart = line.c_str() + start;
        char* end1 = nullptr;
        errno = 0;
        const long long id = std::strtoll(idStart, &end1, 10);
        if (end1 == idStart || errno == ERANGE || id < 0 || id > INT32_MAX) continue;
        while (*end1 == ' ' || *end1 == '\t') ++end1;
        if (end1 != line.c_str() + colon) continue;

        const char* imodStart = line.c_str() + colon + 1;
        while (*imodStart == ' ' || *imodStart == '\t') ++imodStart;
        char* end2 = nullptr;
        errno = 0;
        const long long imod = std::strtoll(imodStart, &end2, 10);
        if (end2 == imodStart || errno == ERANGE || imod < 0 || imod >= kImodMaxCount) continue;
        while (*end2 == ' ' || *end2 == '\t' || *end2 == '\r') ++end2;
        if (*end2 != '\0' && *end2 != '#' && *end2 != ';') continue;

        m_keys.insert(makeKey(static_cast<int32_t>(id), static_cast<uint8_t>(imod)));
    }
}

std::string MakeSaveLocksPath(const std::string& savePath) {
    if (savePath.empty()) return {};
    return savePath + ".locks";
}

void SessionIncomingTracker::clear() {
    m_leftIncoming.clear();
    m_rightIncoming.clear();
    m_nextOrder = 0;
}

int32_t SessionIncomingTracker::consumeFromPane(bool isRightPane, uint64_t exactKey64, int32_t qty) {
    if (qty <= 0) return 0;
    auto& map = isRightPane ? m_rightIncoming : m_leftIncoming;
    auto it = map.find(exactKey64);
    if (it == map.end()) return 0;
    const int32_t taken = std::min(it->second.qty, qty);
    it->second.qty -= taken;
    if (it->second.qty <= 0) {
        map.erase(it);
    }
    return taken;
}

void SessionIncomingTracker::addToPane(bool isRightPane, uint64_t exactKey64, int32_t qty) {
    if (qty <= 0) return;
    auto& map = isRightPane ? m_rightIncoming : m_leftIncoming;
    auto it = map.find(exactKey64);
    if (it != map.end()) {
        it->second.qty += qty;
    } else {
        map[exactKey64] = Entry{qty, ++m_nextOrder};
    }
}

void SessionIncomingTracker::recordTransfer(bool fromRightPane, uint64_t exactKey64, int32_t qty) {
    if (qty <= 0) return;
    const int32_t cancelled = consumeFromPane(fromRightPane, exactKey64, qty);
    const int32_t remainder = qty - cancelled;
    if (remainder > 0) {
        addToPane(!fromRightPane, exactKey64, remainder);
    }
}

SessionIncomingTracker::Entry SessionIncomingTracker::getEntry(bool isRightPane, uint64_t exactKey64) const {
    const auto& map = isRightPane ? m_rightIncoming : m_leftIncoming;
    auto it = map.find(exactKey64);
    return (it != map.end()) ? it->second : Entry{};
}

bool SessionIncomingTracker::hasAny(bool isRightPane) const {
    const auto& map = isRightPane ? m_rightIncoming : m_leftIncoming;
    return !map.empty();
}

std::string FormatExactListPrice(int32_t price) {
    return std::to_string(price);
}

std::vector<VisualItemRow> BuildVisualRows(const std::vector<RawVisualInputEntry>& rawEntries,
                                           const ItemLockSet* lockSet,
                                           const SessionIncomingTracker* incoming,
                                           bool isRightPane,
                                           bool orderedSlotMode) {
    auto makeRowFromEntry = [&](const RawVisualInputEntry& e) -> VisualItemRow {
        const uint64_t exactKey =
            (static_cast<uint64_t>(static_cast<uint32_t>(e.itemId)) << 32) |
            static_cast<uint64_t>(e.itemFlags);
        VisualItemRow row{};
        row.exactKey64              = exactKey;
        row.itemId                  = e.itemId;
        row.itemFlags               = e.itemFlags;
        const uint8_t rawMod        = static_cast<uint8_t>((e.itemFlags >> 24) & 0xFFU);
        row.imod                    = (rawMod < kImodMaxCount) ? rawMod : 0U;
        row.modifierTier            = ClassifyModifierTier(row.imod, e.modifierPriceFactor);
        row.itemType                = e.itemType;
        row.properties              = e.properties;
        row.category                = ClassifyItemCategory(e.itemType);
        row.miscSubOrder            = ClassifyMiscSubOrder(e.itemType, e.properties);
        row.quantity                = e.quantity;
        row.unitPrice               = e.unitPrice;
        row.unitWeight              = e.unitWeight;
        row.totalWeight             = e.unitWeight * static_cast<float>(e.quantity);
        row.isConsumableUnitStacked = e.isConsumableUnitStacked;
        row.maxAmmo                 = e.maxAmmo;
        if (!e.isConsumableUnitStacked && (e.properties & kItpConsumable) != 0ULL && e.maxAmmo > 0) {
            const int32_t consumed  = static_cast<int32_t>(e.itemFlags & 0xFFU);
            row.consumableMax       = e.maxAmmo;
            row.consumableRemaining = std::max(0, e.maxAmmo - consumed);
        }
        row.locked                  = lockSet ? lockSet->isLocked(e.itemId, row.imod) : false;
        row.defaultEquipSlot        = GetDefaultEquipSlotForItemType(e.itemType);
        row.displayName             = e.displayName;
        row.baseName                = e.baseName.empty() ? e.displayName : e.baseName;
        row.normalizedName          = NormalizeSearchText(row.displayName.empty() ? row.baseName : row.displayName);
        row.sourceSlots.push_back(e.slotIdx);
        return row;
    };

    if (orderedSlotMode) {
        std::vector<const RawVisualInputEntry*> valid;
        valid.reserve(rawEntries.size());
        for (const auto& e : rawEntries) {
            if (e.itemId < 0 || e.quantity <= 0) continue;
            valid.push_back(&e);
        }
        std::stable_sort(valid.begin(), valid.end(),
                         [](const RawVisualInputEntry* a, const RawVisualInputEntry* b) {
                             return a->slotIdx < b->slotIdx;
                         });

        std::vector<VisualItemRow> out;
        out.reserve(valid.size());
        int32_t rank = 1;
        for (const RawVisualInputEntry* ep : valid) {
            VisualItemRow row = makeRowFromEntry(*ep);
            row.orderedRank = rank++;
            out.push_back(std::move(row));
        }
        return out;
    }

    std::vector<VisualItemRow> out;
    std::vector<int32_t> incomingReturnPrices;
    std::unordered_map<uint64_t, size_t> keyToIndex;
    out.reserve(rawEntries.size());
    incomingReturnPrices.reserve(rawEntries.size());
    keyToIndex.reserve(rawEntries.size());

    for (const auto& e : rawEntries) {
        if (e.itemId < 0 || e.quantity <= 0) continue;
        const uint64_t exactKey =
            (static_cast<uint64_t>(static_cast<uint32_t>(e.itemId)) << 32) |
            static_cast<uint64_t>(e.itemFlags);

        auto it = keyToIndex.find(exactKey);
        if (it != keyToIndex.end()) {
            VisualItemRow& row = out[it->second];
            row.quantity += e.quantity;
            row.totalWeight = row.unitWeight * static_cast<float>(row.quantity);
            row.sourceSlots.push_back(e.slotIdx);
            if (incomingReturnPrices[it->second] < 0 && e.incomingReturnPrice >= 0) {
                incomingReturnPrices[it->second] = e.incomingReturnPrice;
            }
            continue;
        }

        VisualItemRow row = makeRowFromEntry(e);
        keyToIndex[exactKey] = out.size();
        out.push_back(std::move(row));
        incomingReturnPrices.push_back(e.incomingReturnPrice);
    }

    if (!incoming || !incoming->hasAny(isRightPane)) {
        return out;
    }

    std::vector<VisualItemRow> split;
    split.reserve(out.size() + 8);
    for (size_t i = 0; i < out.size(); ++i) {
        VisualItemRow& row = out[i];
        const auto inc = incoming->getEntry(isRightPane, row.exactKey64);
        const int32_t incQty = std::clamp(inc.qty, 0, row.quantity);
        if (incQty <= 0) {
            split.push_back(std::move(row));
            continue;
        }

        const int32_t normQty = row.quantity - incQty;
        if (normQty > 0) {
            VisualItemRow incRow = row;
            row.quantity    = normQty;
            row.totalWeight = row.unitWeight * static_cast<float>(normQty);
            row.isSessionIncoming = false;
            row.incomingOrder     = 0;

            incRow.quantity          = incQty;
            incRow.totalWeight       = incRow.unitWeight * static_cast<float>(incQty);
            incRow.isSessionIncoming = true;
            incRow.incomingOrder     = inc.order;
            if (incomingReturnPrices[i] >= 0) {
                incRow.unitPrice = incomingReturnPrices[i];
            }

            split.push_back(std::move(row));
            split.push_back(std::move(incRow));
        } else {
            row.quantity          = incQty;
            row.totalWeight       = row.unitWeight * static_cast<float>(incQty);
            row.isSessionIncoming = true;
            row.incomingOrder     = inc.order;
            if (incomingReturnPrices[i] >= 0) {
                row.unitPrice = incomingReturnPrices[i];
            }
            split.push_back(std::move(row));
        }
    }
    return split;
}

CategoryCounts ComputeCategoryCounts(const std::vector<VisualItemRow>& rows) {
    CategoryCounts res{};
    auto addSat = [](int32_t& dst, int32_t delta) {
        if (delta <= 0) return;
        const int64_t sum = static_cast<int64_t>(dst) + static_cast<int64_t>(delta);
        dst = (sum > INT32_MAX) ? INT32_MAX : static_cast<int32_t>(sum);
    };
    for (const auto& r : rows) {
        ++res.counts[static_cast<int>(UiCategory::All)];
        addSat(res.itemTotals[static_cast<int>(UiCategory::All)], r.quantity);
        const int idx = static_cast<int>(r.category);
        if (idx > 0 && idx < 5) {
            ++res.counts[idx];
            addSat(res.itemTotals[idx], r.quantity);
        }
    }
    return res;
}

std::vector<VisualItemRow> FilterAndSortRows(const std::vector<VisualItemRow>& rows,
                                             UiCategory category,
                                             const std::string& rawQuery,
                                             UiSortKey sortKey,
                                             bool ascending,
                                             bool pinLockedToTop,
                                             bool orderedSlotMode) {
    const std::string normQuery = NormalizeSearchText(rawQuery);
    std::vector<VisualItemRow> out;
    out.reserve(rows.size());

    for (const auto& r : rows) {
        if (category != UiCategory::All && r.category != category) continue;
        if (!MatchesSearchQuery(r.normalizedName, normQuery)) continue;
        out.push_back(r);
    }

    if (orderedSlotMode) {
        std::stable_sort(out.begin(), out.end(), [](const VisualItemRow& a, const VisualItemRow& b) {
            const int32_t sa = a.sourceSlots.empty() ? a.orderedRank : a.sourceSlots[0];
            const int32_t sb = b.sourceSlots.empty() ? b.orderedRank : b.sourceSlots[0];
            return sa < sb;
        });
        return out;
    }

    auto cmp = [sortKey, ascending, pinLockedToTop](const VisualItemRow& a, const VisualItemRow& b) -> bool {
        auto tieBreak = [&]() -> bool {
            if (a.itemId != b.itemId) return a.itemId < b.itemId;
            if (a.imod != b.imod) return a.imod < b.imod;
            return a.itemFlags < b.itemFlags;
        };

        // 1. Session-incoming rows ALWAYS stay docked at the bottom in arrival order
        if (a.isSessionIncoming != b.isSessionIncoming) {
            return !a.isSessionIncoming;
        }
        if (a.isSessionIncoming && b.isSessionIncoming) {
            if (a.incomingOrder != b.incomingOrder) {
                return a.incomingOrder < b.incomingOrder;
            }
            return tieBreak();
        }

        // 2. Right-pane locked items stay pinned above unlocked items
        if (pinLockedToTop && a.locked != b.locked) {
            return a.locked;
        }

        int cmpVal = 0;
        switch (sortKey) {
            case UiSortKey::Type: {
                const int ca = static_cast<int>(a.category);
                const int cb = static_cast<int>(b.category);
                if (ca != cb) {
                    cmpVal = (ca < cb) ? -1 : 1;
                } else if (a.category == UiCategory::Misc && a.miscSubOrder != b.miscSubOrder) {
                    cmpVal = (a.miscSubOrder < b.miscSubOrder) ? -1 : 1;
                } else if (a.itemType != b.itemType) {
                    cmpVal = (a.itemType < b.itemType) ? -1 : 1;
                } else if (a.unitPrice != b.unitPrice) {
                    // Within identical type, higher-value items first under ascending type order
                    cmpVal = (a.unitPrice > b.unitPrice) ? -1 : 1;
                }
                break;
            }
            case UiSortKey::Price:
                if (a.unitPrice != b.unitPrice) cmpVal = (a.unitPrice < b.unitPrice) ? -1 : 1;
                break;
            case UiSortKey::Quantity:
                if (a.quantity != b.quantity) cmpVal = (a.quantity < b.quantity) ? -1 : 1;
                break;
            case UiSortKey::Weight: {
                auto quantizeWeight = [](float w) -> long long {
                    if (!std::isfinite(w)) {
                        return std::isnan(w) ? LLONG_MIN : (w < 0.0f ? (LLONG_MIN + 1) : LLONG_MAX);
                    }
                    const double scaled = static_cast<double>(w) * 10000.0;
                    if (scaled >= static_cast<double>(LLONG_MAX)) return LLONG_MAX;
                    if (scaled <= static_cast<double>(LLONG_MIN + 1)) return LLONG_MIN + 1;
                    return std::llround(scaled);
                };
                const long long wa = quantizeWeight(a.unitWeight);
                const long long wb = quantizeWeight(b.unitWeight);
                if (wa != wb) cmpVal = (wa < wb) ? -1 : 1;
                break;
            }
            case UiSortKey::Name:
                if (a.normalizedName != b.normalizedName) {
                    cmpVal = (a.normalizedName < b.normalizedName) ? -1 : 1;
                }
                break;
        }
        if (cmpVal != 0) {
            return ascending ? (cmpVal < 0) : (cmpVal > 0);
        }
        return tieBreak();
    };

    std::stable_sort(out.begin(), out.end(), cmp);
    return out;
}

std::vector<size_t> CollectBatchTransferableIndices(const std::vector<VisualItemRow>& filteredRows,
                                                    bool isRightPane,
                                                    const ItemLockSet* lockSet) {
    std::vector<size_t> indices;
    indices.reserve(filteredRows.size());
    for (size_t i = 0; i < filteredRows.size(); ++i) {
        const auto& r = filteredRows[i];
        if (isRightPane) {
            const bool isLocked = r.locked || (lockSet && lockSet->isLocked(r.itemId, r.imod));
            if (isLocked) continue;
        }
        indices.push_back(i);
    }
    return indices;
}

// ===========================================================================
// 3. Bidirectional Capacity Clamp & Batch Drawer Helpers
// ===========================================================================

TransferLimitResult ComputeMaxTransferable(int32_t availableQty,
                                           bool targetIsDynamic,
                                           bool targetHasFiniteCapacity,
                                           int32_t targetFreeSlots,
                                           bool targetIsPlayer) {
    TransferLimitResult res{};
    if (availableQty <= 0) return res;
    if (targetIsDynamic || !targetHasFiniteCapacity) {
        res.maxCount = availableQty;
        res.reason   = CapacityLimitReason::None;
        return res;
    }

    const int32_t safeFree = (targetFreeSlots > 0) ? targetFreeSlots : 0;
    if (safeFree < availableQty) {
        res.maxCount = safeFree;
        res.reason   = targetIsPlayer ? CapacityLimitReason::PlayerFull
                                      : CapacityLimitReason::ContainerFull;
        return res;
    }
    res.maxCount = availableQty;
    res.reason   = CapacityLimitReason::None;
    return res;
}

const char* CapacityLimitLocKey(CapacityLimitReason reason) {
    switch (reason) {
        case CapacityLimitReason::PlayerFull:    return "ui_inv_player_full";
        case CapacityLimitReason::ContainerFull: return "ui_inv_container_full";
        case CapacityLimitReason::None:
        default:                                 return "";
    }
}

const char* CapacityLimitFallback(CapacityLimitReason reason) {
    switch (reason) {
        case CapacityLimitReason::PlayerFull:    return "Inventory is full";
        case CapacityLimitReason::ContainerFull: return "Target container is full";
        case CapacityLimitReason::None:
        default:                                 return "";
    }
}

int32_t ClampDrawerQuantity(int32_t rawInput, int32_t maxTransferable) {
    if (maxTransferable <= 1) return 1;
    if (rawInput < 1) return 1;
    if (rawInput > maxTransferable) return maxTransferable;
    return rawInput;
}

int32_t SliderPercentToQuantity(float percent0To100, int32_t maxQty) {
    if (maxQty <= 1) return 1;
    const float norm = std::clamp(percent0To100 / 100.0f, 0.0f, 1.0f);
    const int32_t qty = 1 + static_cast<int32_t>(std::lround(norm * static_cast<float>(maxQty - 1)));
    return ClampDrawerQuantity(qty, maxQty);
}

int32_t ConsumeWheelNotches(int32_t& accum, int32_t rawDelta, int32_t rowsPerNotch) {
    if (rawDelta == 0 || rowsPerNotch <= 0) return 0;
    if ((accum > 0 && rawDelta < 0) || (accum < 0 && rawDelta > 0)) {
        accum = 0;
    }
    accum += rawDelta;
    const int32_t notches = accum / kWheelDeltaPerNotch;
    accum -= notches * kWheelDeltaPerNotch;
    return notches * rowsPerNotch;
}

PaneScrollMetrics ComputePaneScrollMetrics(const std::vector<VisualItemRow>& filteredRows,
                                           bool drawerVisible,
                                           uint64_t drawerKey64,
                                           bool drawerIsIncoming,
                                           int32_t viewportRows,
                                           float listH,
                                           float rowStep,
                                           float rowH,
                                           float incomingGapH,
                                           float drawerH,
                                           int32_t drawerSlotIdx) {
    PaneScrollMetrics out{};
    out.visibleForBar = std::max(1, viewportRows);

    const int32_t total = static_cast<int32_t>(filteredRows.size());
    if (total <= 0 || viewportRows <= 0) {
        return out;
    }

    constexpr float kBotTolerance  = 0.002f;
    constexpr float kDrawerGapPost = 0.005f;
    const float limitH = listH + kBotTolerance;

    auto doesTailFit = [&](int32_t topIdx) -> bool {
        if (total - topIdx > viewportRows) return false;
        float usedH = 0.0f;
        for (int32_t idx = topIdx; idx < total; ++idx) {
            const int32_t slot = idx - topIdx;
            const VisualItemRow& r = filteredRows[static_cast<size_t>(idx)];
            const bool isFirstIncAfterNormal =
                r.isSessionIncoming && idx > 0 &&
                !filteredRows[static_cast<size_t>(idx - 1)].isSessionIncoming;
            if (isFirstIncAfterNormal && slot > 0) {
                usedH += incomingGapH;
            }
            if (usedH + rowH > limitH) {
                return false;
            }
            const bool isDrawerOwner = drawerVisible &&
                ((drawerSlotIdx >= 0)
                    ? (r.exactKey64 == drawerKey64 &&
                       !r.sourceSlots.empty() && r.sourceSlots[0] == drawerSlotIdx)
                    : (r.exactKey64 == drawerKey64 && r.isSessionIncoming == drawerIsIncoming));
            if (isDrawerOwner) {
                if (usedH + rowH + drawerH > limitH) {
                    return false;
                }
                usedH += rowH + drawerH + kDrawerGapPost;
            } else {
                usedH += rowStep;
            }
        }
        return true;
    };

    int32_t maxTop = std::max(0, total - 1);
    for (int32_t candidate = std::max(0, total - viewportRows); candidate < total; ++candidate) {
        if (doesTailFit(candidate)) {
            maxTop = candidate;
            break;
        }
    }

    out.maxTop        = maxTop;
    out.hasOverflow   = (maxTop > 0);
    out.visibleForBar = out.hasOverflow ? std::max(1, total - maxTop) : std::max(1, viewportRows);
    return out;
}

OrderedDropBandResult ResolveOrderedListDropTarget(float cursorX,
                                                   float cursorY,
                                                   float viewX,
                                                   float viewW,
                                                   float viewBotY,
                                                   float viewTopY,
                                                   const std::vector<OrderedDropRowBand>& rows,
                                                   bool samePane,
                                                   int32_t dragSourceSlotIdx,
                                                   int32_t lastOrderedSlotIdx) {
    OrderedDropBandResult res{};
    if (cursorX < viewX || cursorX > viewX + viewW ||
        cursorY < viewBotY || cursorY > viewTopY) {
        return res;
    }

    res.inViewport = true;
    if (rows.empty()) {
        res.targetSlotIdx = -1;
        res.barY          = viewTopY;
        res.showBar       = !samePane;
        return res;
    }

    const size_t n = rows.size();
    for (size_t i = 0; i < n; ++i) {
        const float bandTop = (i == 0)
            ? viewTopY
            : 0.5f * (rows[i - 1].y + (rows[i].y + rows[i].h));
        const float bandBot = (i + 1 < n)
            ? 0.5f * (rows[i].y + (rows[i + 1].y + rows[i + 1].h))
            : rows[i].y;
        if (cursorY <= bandTop && cursorY >= bandBot) {
            const int32_t rowSlot = rows[i].slotIdx;
            res.targetSlotIdx = rowSlot;
            const bool isSelf = samePane && (rowSlot == dragSourceSlotIdx);
            res.showBar = !isSelf;
            const bool samePaneDown = samePane && dragSourceSlotIdx >= 0 && rowSlot > dragSourceSlotIdx;
            res.barY = samePaneDown ? rows[i].y : (rows[i].y + rows[i].h);
            return res;
        }
    }

    // Inside viewport and strictly below the last visible row -> tail append / move to end.
    res.targetSlotIdx = -1;
    res.barY          = rows.back().y;
    const bool alreadyAtEnd = samePane && dragSourceSlotIdx >= 0 && dragSourceSlotIdx == lastOrderedSlotIdx;
    res.showBar       = !alreadyAtEnd;
    return res;
}

} // namespace wse2inv
