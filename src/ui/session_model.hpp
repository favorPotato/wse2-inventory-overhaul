#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/game_types.hpp"

namespace wse2inv {

// ---------------------------------------------------------------------------
// 1. 5-Category Bannerlord Classification & 5-Way Sorting (Spec 4.4)
// ---------------------------------------------------------------------------

enum class UiCategory : int32_t {
    All     = 0,
    Weapons = 1,
    Armor   = 2,
    Mounts  = 3,
    Misc    = 4,
};

enum class UiSortKey : int32_t {
    Type     = 0,
    Price    = 1,
    Quantity = 2,
    Weight   = 3,
    Name     = 4,
};

enum class ModifierTier : uint8_t {
    Broken     = 0,
    Worn       = 1,
    Plain      = 2,
    Good       = 3,
    Fine       = 4,
    Rare       = 5,
    Masterwork = 6,
};

UiCategory   ClassifyItemCategory(uint8_t itemType);
int32_t      ClassifyMiscSubOrder(uint8_t itemType, uint64_t properties);
int32_t      GetDefaultEquipSlotForItemType(uint8_t itemType);
ModifierTier ClassifyModifierTier(int32_t imod, float priceFactor = -1.0f);

// ---------------------------------------------------------------------------
// 2. 64-bit Exact Visual Row Aggregation (Spec 4.2)
// ---------------------------------------------------------------------------

struct RawVisualInputEntry {
    int32_t     slotIdx                  = -1;
    int32_t     itemId                   = -1;
    uint32_t    itemFlags                = 0;
    int32_t     quantity                 = 0;
    uint8_t     itemType                 = 0;
    uint64_t    properties               = 0;
    int32_t     unitPrice                = 0;
    int32_t     incomingReturnPrice      = -1; // >= 0 overrides unitPrice on split session-incoming row
    float       unitWeight               = 0.0f;
    bool        isConsumableUnitStacked  = false;
    int32_t     maxAmmo                  = 0;
    std::string displayName;
    std::string baseName;
    float       modifierPriceFactor      = -1.0f;
};

struct VisualItemRow {
    uint64_t             exactKey64              = 0;
    int32_t              itemId                  = -1;
    uint32_t             itemFlags               = 0;
    uint8_t              imod                    = 0;
    ModifierTier         modifierTier            = ModifierTier::Plain;
    uint8_t              itemType                = 0;
    uint64_t             properties              = 0;
    UiCategory           category                = UiCategory::Misc;
    int32_t              miscSubOrder            = 2;
    int32_t              quantity                = 0;
    int32_t              unitPrice               = 0;
    float                unitWeight              = 0.0f;
    float                totalWeight             = 0.0f;
    bool                 isConsumableUnitStacked = false;
    int32_t              maxAmmo                 = 0;
    int32_t              consumableRemaining     = 0;
    int32_t              consumableMax           = 0;
    bool                 locked                  = false;
    bool                 isSessionIncoming       = false;
    uint32_t             incomingOrder           = 0;
    int32_t              orderedRank             = 0; // 1-based queue rank in ordered-slot mode (0 otherwise)
    int32_t              defaultEquipSlot        = -1;
    std::string          baseName;
    std::string          displayName;
    std::string          normalizedName;
    std::vector<int32_t> sourceSlots;
};

// Tracks items moved across panes within the current open session so they render
// in a dedicated bottom zone (symmetrically on left and right panes) until Done/Reset/Cancel.
class SessionIncomingTracker {
public:
    struct Entry {
        int32_t  qty   = 0;
        uint32_t order = 0;
    };

    void clear();

    // Moves qty units of exactKey64 from source pane to target pane:
    // cancels against source pane's incoming count first; remainder becomes incoming on target pane.
    void recordTransfer(bool fromRightPane, uint64_t exactKey64, int32_t qty);

    // Deducts up to qty units from a specific pane's incoming count (returns deducted amount).
    int32_t consumeFromPane(bool isRightPane, uint64_t exactKey64, int32_t qty);

    // Directly adds qty units into a specific pane's incoming count.
    void addToPane(bool isRightPane, uint64_t exactKey64, int32_t qty);

    Entry getEntry(bool isRightPane, uint64_t exactKey64) const;
    bool  hasAny(bool isRightPane) const;

private:
    std::unordered_map<uint64_t, Entry> m_leftIncoming;
    std::unordered_map<uint64_t, Entry> m_rightIncoming;
    uint32_t                            m_nextOrder = 0;
};

struct CategoryCounts {
    int32_t counts[5]{};
    int32_t itemTotals[5]{};

    int32_t get(UiCategory c) const {
        const int idx = static_cast<int>(c);
        return (idx >= 0 && idx < 5) ? counts[idx] : 0;
    }

    int32_t getTotalItems(UiCategory c) const {
        const int idx = static_cast<int>(c);
        return (idx >= 0 && idx < 5) ? itemTotals[idx] : 0;
    }
};

class ItemLockSet {
public:
    static uint64_t makeKey(int32_t itemId, uint8_t imod) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(itemId)) << 8) | static_cast<uint64_t>(imod);
    }

    bool isLocked(int32_t itemId, uint8_t imod) const;
    void setLocked(int32_t itemId, uint8_t imod, bool locked);
    bool toggle(int32_t itemId, uint8_t imod);
    void clear() { m_keys.clear(); }
    bool empty() const { return m_keys.empty(); }
    size_t size() const { return m_keys.size(); }

    std::string serializeText() const;
    void        deserializeText(const std::string& content);

private:
    std::unordered_set<uint64_t> m_keys;
};

// Derives the sibling lock sidecar path for a Warband savegame (e.g. "...\\sg00.sav" -> "...\\sg00.sav.locks").
std::string MakeSaveLocksPath(const std::string& savePath);

// Exact full integer list price string (no thousand commas, no K/M abbreviation, Spec 4.2).
std::string FormatExactListPrice(int32_t price);

// Aggregates raw entries by exact 64-bit (itemId, itemFlags) key, optionally splitting
// session-incoming quantities into separate bottom-zone visual rows.
// When orderedSlotMode is true, each non-empty slot becomes an unmerged row ordered by
// ascending slotIdx with 1-based orderedRank, skipping SessionIncomingTracker splitting.
std::vector<VisualItemRow> BuildVisualRows(const std::vector<RawVisualInputEntry>& rawEntries,
                                           const ItemLockSet* lockSet,
                                           const SessionIncomingTracker* incoming = nullptr,
                                           bool isRightPane = false,
                                           bool orderedSlotMode = false);

// Computes per-category row counts for the 5 category tabs (All, Weapons, Armor, Mounts, Misc).
CategoryCounts ComputeCategoryCounts(const std::vector<VisualItemRow>& rows);

// Filters by category & normalized search query and sorts deterministically.
// Session-incoming rows stay pinned at the bottom in arrival order regardless of sortKey;
// when pinLockedToTop is true (right pane), locked normal rows stay pinned above unlocked normal rows.
// When orderedSlotMode is true, sorting/pinning are bypassed to preserve strict ascending slotIdx
// order while retaining each row's true orderedRank after filtering.
std::vector<VisualItemRow> FilterAndSortRows(const std::vector<VisualItemRow>& rows,
                                             UiCategory category,
                                             const std::string& rawQuery,
                                             UiSortKey sortKey,
                                             bool ascending,
                                             bool pinLockedToTop = false,
                                             bool orderedSlotMode = false);

// Returns indices in filteredRows eligible for batch transfer (skips locked rows on right pane).
std::vector<size_t> CollectBatchTransferableIndices(const std::vector<VisualItemRow>& filteredRows,
                                                    bool isRightPane,
                                                    const ItemLockSet* lockSet);

// ---------------------------------------------------------------------------
// 3. Bidirectional Capacity Clamp & Batch Drawer Helpers (Spec 4.2 & 4.3)
// ---------------------------------------------------------------------------

enum class CapacityLimitReason : int32_t {
    None          = 0,
    PlayerFull    = 1,
    ContainerFull = 2,
};

struct TransferLimitResult {
    int32_t             maxCount = 0;
    CapacityLimitReason reason   = CapacityLimitReason::None;
};

// Computes max transferable quantity honoring finite capacity on BOTH player right pane
// AND finite-capacity left containers (e.g. vanilla96 chest/companion loot).
TransferLimitResult ComputeMaxTransferable(int32_t availableQty,
                                           bool targetIsDynamic,
                                           bool targetHasFiniteCapacity,
                                           int32_t targetFreeSlots,
                                           bool targetIsPlayer);

inline bool ShouldNotifyCapacityFull(const TransferLimitResult& res) {
    return res.maxCount <= 0 &&
           (res.reason == CapacityLimitReason::PlayerFull ||
            res.reason == CapacityLimitReason::ContainerFull);
}

const char* CapacityLimitLocKey(CapacityLimitReason reason);
const char* CapacityLimitFallback(CapacityLimitReason reason);

int32_t ClampDrawerQuantity(int32_t rawInput, int32_t maxTransferable);

// Verified RGL widget percentage converter (0x32a180)
int32_t SliderPercentToQuantity(float percent0To100, int32_t maxQty);

// Normalizes raw Win32/RGL wheel delta (120 per detent) into signed row steps using a remainder accumulator.
// Resets accumulated remainder immediately on direction reversal.
constexpr int32_t kWheelDeltaPerNotch = 120;
int32_t ConsumeWheelNotches(int32_t& accum, int32_t rawDelta, int32_t rowsPerNotch);

// Viewport scroll geometry accounting for session-incoming divider gap and inline batch drawer.
struct PaneScrollMetrics {
    int32_t maxTop         = 0;
    int32_t visibleForBar  = 0; // effective visible count passed to scrollbar so total - visible == maxTop
    bool    hasOverflow    = false;
};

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
                                           int32_t drawerSlotIdx = -1);

struct OrderedDropRowBand {
    int32_t slotIdx = -1;
    float   y       = 0.0f; // bottom edge of rendered row
    float   h       = 0.0f; // height of rendered row
};

struct OrderedDropBandResult {
    bool    inViewport    = false;
    int32_t targetSlotIdx = -1; // >= 0 when over a row band; -1 when below last visible row
    float   barY          = 0.0f;
    bool    showBar       = false;
};

// Maps a cursor position to an ordered-list drop target using contiguous row bands
// (zero dead zone between adjacent rows). Positions outside the list viewport return
// inViewport=false and showBar=false so header/tabs/search/footer never map to tail append.
OrderedDropBandResult ResolveOrderedListDropTarget(float cursorX,
                                                   float cursorY,
                                                   float viewX,
                                                   float viewW,
                                                   float viewBotY,
                                                   float viewTopY,
                                                   const std::vector<OrderedDropRowBand>& rows,
                                                   bool samePane,
                                                   int32_t dragSourceSlotIdx,
                                                   int32_t lastOrderedSlotIdx);

// Fitted single-line font height: keeps baseFontH when measuredW <= maxWidth; otherwise
// shrinks down to baseFontH * minScale so narrow/4:3/localized labels avoid clipping.
inline float ComputeFittedFontHeight(float measuredW, float maxWidth, float baseFontH, float minScale) {
    if (measuredW <= maxWidth || measuredW <= 1e-6f || maxWidth <= 1e-6f) {
        return baseFontH;
    }
    const float ratio = maxWidth / measuredW;
    const float clamped = (ratio < minScale) ? minScale : ratio;
    return baseFontH * clamped;
}

enum class CompanionSwitchPolicy : int32_t {
    Allowed    = 0,
    Restricted = 1, // reg0 == -1: show greyed/disabled with Mod Restricted tag
    Hidden     = 2, // cf_ failed or reg0 == 0: omit from companion switcher
};

inline CompanionSwitchPolicy ResolveCompanionSwitchPolicy(bool scriptSucceeded, int64_t reg0) {
    if (!scriptSucceeded || reg0 == 0) return CompanionSwitchPolicy::Hidden;
    if (reg0 == -1) return CompanionSwitchPolicy::Restricted;
    return CompanionSwitchPolicy::Allowed;
}

} // namespace wse2inv
