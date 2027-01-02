#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui/text_format.hpp"
#include "ui/trade_ledger.hpp"
#include "ui/compare_logic.hpp"
#include "ui/session_model.hpp"

using namespace wse2inv;

namespace {

int g_passed = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

uint32_t MakeFlags(uint8_t imod, uint32_t low24) {
    return (static_cast<uint32_t>(imod) << 24) | (low24 & 0x00FFFFFFU);
}

int TestVisual64BitMerging() {
    // Same (itemId, itemFlags) merges visually (e.g. 2 bags of 50/50 wheat + 2 bags of 25/50 wheat)
    // Different low24 or imod NEVER merges (no shield/arrow repair exploit!)
    std::vector<RawVisualInputEntry> raw = {
        {0, 50, MakeFlags(0, 0),   1, kItemTypeGoods, kItpFood | kItpConsumable, 30, -1, 30.0f, false, 50, "小 麦", "", -1.0f},
        {1, 50, MakeFlags(0, 0),   1, kItemTypeGoods, kItpFood | kItpConsumable, 30, -1, 30.0f, false, 50, "小 麦", "", -1.0f},
        {2, 50, MakeFlags(0, 25),  1, kItemTypeGoods, kItpFood | kItpConsumable, 15, -1, 30.0f, false, 50, "小 麦", "", -1.0f},
        {3, 20, MakeFlags(0, 360), 1, kItemTypeShield, 0,                        400,-1, 3.5f,  false, 0,  "铁 盾", "", -1.0f},
        {4, 20, MakeFlags(0, 180), 1, kItemTypeShield, 0,                        400,-1, 3.5f,  false, 0,  "铁 盾", "", -1.0f},
        {5, 20, MakeFlags(18, 440),1, kItemTypeShield, 0,                        600,-1, 3.5f,  false, 0,  "加 固 的 铁 盾", "铁 盾", -1.0f},
    };

    ItemLockSet locks;
    locks.setLocked(20, 18, true);

    const auto rows = BuildVisualRows(raw, &locks);
    CHECK(rows.size() == 5);
    CHECK(rows[0].itemId == 50 && rows[0].itemFlags == MakeFlags(0, 0) && rows[0].quantity == 2);
    CHECK(rows[0].sourceSlots.size() == 2);
    CHECK(rows[1].itemId == 50 && rows[1].itemFlags == MakeFlags(0, 25) && rows[1].quantity == 1);
    CHECK(rows[2].itemId == 20 && rows[2].itemFlags == MakeFlags(0, 360) && !rows[2].locked);
    CHECK(rows[3].itemId == 20 && rows[3].itemFlags == MakeFlags(0, 180) && !rows[3].locked);
    CHECK(rows[4].itemId == 20 && rows[4].imod == 18 && rows[4].locked);

    ++g_passed;
    return 0;
}

int TestFiveCategoryMiscSubOrderAndSorting() {
    std::vector<RawVisualInputEntry> raw = {
        {0, 100, 0, 1, kItemTypeBook,      0,                         2000,-1, 2.0f, false, 0,  "Book of War",   "", -1.0f},
        {1, 101, 0, 3, kItemTypeGoods,     kItpMerchandise,           900, -1, 10.0f,false, 0,  "Velvet",        "", -1.0f},
        {2, 102, 0, 5, kItemTypeGoods,     kItpFood | kItpConsumable, 40,  -1, 15.0f,false, 50, "Bread",         "", -1.0f},
        {3, 103, 0, 1, kItemTypeHorse,     0,                         1500,-1, 0.0f, false, 0,  "Warhorse",      "", -1.0f},
        {4, 104, 0, 1, kItemTypeBodyArmor, 0,                         3200,-1, 18.0f,false, 0,  "Plate Armor",   "", -1.0f},
        {5, 105, 0, 2, kItemTypeArrows,    0,                         350, -1, 3.0f, false, 34, "Bodkin Arrows", "", -1.0f},
    };
    const auto rows = BuildVisualRows(raw, nullptr);

    // 5-Category checks
    CHECK(FilterAndSortRows(rows, UiCategory::All,     "", UiSortKey::Type, true).size() == 6);
    CHECK(FilterAndSortRows(rows, UiCategory::Weapons, "", UiSortKey::Type, true).size() == 1); // Arrows -> Weapons
    CHECK(FilterAndSortRows(rows, UiCategory::Armor,   "", UiSortKey::Type, true).size() == 1);
    CHECK(FilterAndSortRows(rows, UiCategory::Mounts,  "", UiSortKey::Type, true).size() == 1);

    // Misc Type-sort sub-order: Food (Bread) -> Goods (Velvet) -> Other (Book)
    const auto misc = FilterAndSortRows(rows, UiCategory::Misc, "", UiSortKey::Type, true);
    CHECK(misc.size() == 3);
    CHECK(misc[0].itemId == 102); // Food
    CHECK(misc[1].itemId == 101); // Trade Goods
    CHECK(misc[2].itemId == 100); // Book (Other)

    // Price descending
    const auto byPriceDesc = FilterAndSortRows(rows, UiCategory::All, "", UiSortKey::Price, false);
    CHECK(byPriceDesc[0].itemId == 104); // 3200
    CHECK(byPriceDesc.back().itemId == 102); // 40

    // Quantity descending
    const auto byQtyDesc = FilterAndSortRows(rows, UiCategory::All, "", UiSortKey::Quantity, false);
    CHECK(byQtyDesc[0].itemId == 102); // 5
    CHECK(byQtyDesc[1].itemId == 101); // 3

    // Weight ascending
    const auto byWtAsc = FilterAndSortRows(rows, UiCategory::All, "", UiSortKey::Weight, true);
    CHECK(byWtAsc[0].itemId == 103); // 0.0f
    CHECK(byWtAsc.back().itemId == 104); // 18.0f

    ++g_passed;
    return 0;
}

int TestBidirectionalSpaceStrippingSearch() {
    // Warband CJK item names have ASCII spaces between every character ("精 良 的 长 剑")
    // User may type without spaces ("长剑"), with ASCII spaces ("长 剑"), or with fullwidth U+3000 ("长　剑")
    const std::string itemNorm = NormalizeSearchText("精 良 的 长 剑 (Balanced Longsword)");
    CHECK(MatchesSearchQuery(itemNorm, NormalizeSearchText("长剑")));
    CHECK(MatchesSearchQuery(itemNorm, NormalizeSearchText("长 剑")));
    CHECK(MatchesSearchQuery(itemNorm, NormalizeSearchText("长\xE3\x80\x80剑")));
    CHECK(MatchesSearchQuery(itemNorm, NormalizeSearchText("LONGSWORD")));
    CHECK(MatchesSearchQuery(itemNorm, NormalizeSearchText("balanced long sword")));
    CHECK(!MatchesSearchQuery(itemNorm, NormalizeSearchText("盾牌")));

    // Unicode case-folding across all WSE2 European/Cyrillic languages (plus invalid UTF-8 survival)
    CHECK(NormalizeSearchText("\xC3\x89\xC3\x88\xC3\x8A\xC3\x87\xC5\x92") == "\xC3\xA9\xC3\xA8\xC3\xAA\xC3\xA7\xC5\x93"); // French: ÉÈÊÇŒ -> éèêçœ
    CHECK(NormalizeSearchText("\xC3\x84\xC3\x96\xC3\x9C\xE1\xBA\x9E") == "\xC3\xA4\xC3\xB6\xC3\xBC\xC3\x9F");         // German: ÄÖÜẞ -> äöüß
    CHECK(NormalizeSearchText("\xC3\x91\xC3\x81") == "\xC3\xB1\xC3\xA1");                                             // Spanish: ÑÁ -> ñá
    CHECK(NormalizeSearchText("\xC5\x81\xC5\xBB\xC5\xB9\xC5\x9A\xC4\x86\xC5\x83\xC4\x84\xC4\x98") ==
          "\xC5\x82\xC5\xBC\xC5\xBA\xC5\x9B\xC4\x87\xC5\x84\xC4\x85\xC4\x99");                                        // Polish: ŁŻŹŚĆŃĄĘ
    CHECK(NormalizeSearchText("\xC4\x8C\xC5\x98\xC5\xA0\xC5\xBD\xC4\x9A\xC5\xAE\xC4\x8E\xC5\xA4\xC5\x87") ==
          "\xC4\x8D\xC5\x99\xC5\xA1\xC5\xBE\xC4\x9B\xC5\xAF\xC4\x8F\xC5\xA5\xC5\x88");                                // Czech: ČŘŠŽĚŮĎŤŇ
    CHECK(NormalizeSearchText("\xC5\x90\xC5\xB0") == "\xC5\x91\xC5\xB1");                                             // Hungarian: ŐŰ -> őű
    CHECK(NormalizeSearchText("\xC4\xB0\xC4\x9E\xC5\x9E\xC3\x87\xC3\x96\xC3\x9C") ==
          "i\xC4\x9F\xC5\x9F\xC3\xA7\xC3\xB6\xC3\xBC");                                                               // Turkish: İĞŞÇÖÜ -> iğşçöü
    CHECK(NormalizeSearchText("\xC5\xB8") == "\xC3\xBF");                                                             // Ÿ -> ÿ
    CHECK(NormalizeSearchText("\xD0\x81\xD0\x96\xD0\xAF\xD0\x90\xD0\x91") ==
          "\xD1\x91\xD0\xB6\xD1\x8F\xD0\xB0\xD0\xB1");                                                                // Russian: ЁЖЯАБ -> ёжяаб
    // Non-letter symbols and invalid UTF-8 bytes survive verbatim without crashing
    CHECK(NormalizeSearchText("\xC3\x97\xC3\x9F\xFF\x80\xC3") == "\xC3\x97\xC3\x9F\xFF\x80\xC3");
    // Valid 4-byte UTF-8 passthrough, overlong sequences, UTF-16 surrogates, and truncated tails
    CHECK(NormalizeSearchText("A\xF0\x9F\x97\xA1" "B") == "a\xF0\x9F\x97\xA1" "b");
    CHECK(NormalizeSearchText("\xC0\xAF\xE0\x80\xAF\xED\xA0\x80\xE3\x80\xF0\x9F\x98") ==
          "\xC0\xAF\xE0\x80\xAF\xED\xA0\x80\xE3\x80\xF0\x9F\x98");

    ++g_passed;
    return 0;
}

int TestFormatLocTemplate() {
    // Valid %% / %s / %d / %.1f / %2.1f / 3 strings / negative int / long string (> 512B, no truncation)
    {
        const LocFormatArg a1[1] = { LocFormatArg::fromString("done") };
        CHECK(FormatLocTemplate("100%% %s!", a1, 1) == "100% done!");
    }
    {
        const LocFormatArg a3[3] = {
            LocFormatArg::fromString("Merchant"),
            LocFormatArg::fromString("500 denars"),
            LocFormatArg::fromString("200 denars"),
        };
        CHECK(FormatLocTemplate("%s: need %s, have %s.", a3, 3) == "Merchant: need 500 denars, have 200 denars.");
    }
    {
        const LocFormatArg a2[2] = { LocFormatArg::fromInt(-12), LocFormatArg::fromInt(30) };
        CHECK(FormatLocTemplate("Capacity: %d / %d", a2, 2) == "Capacity: -12 / 30");
    }
    {
        const LocFormatArg af[1] = { LocFormatArg::fromFloat(12.34f) };
        CHECK(FormatLocTemplate("Weight: %.1f", af, 1) == "Weight: 12.3");
        CHECK(FormatLocTemplate("Weight: %2.1f", af, 1) == "Weight: 12.3");
    }
    {
        const LocFormatArg af0[1] = { LocFormatArg::fromFloat(0.0f) };
        CHECK(FormatLocTemplate("Weight: %2.1f", af0, 1) == "Weight: 0.0");
    }
    {
        const std::string longArg(700, 'A');
        const LocFormatArg al[1] = { LocFormatArg::fromString(longArg.c_str()) };
        CHECK(FormatLocTemplate("[%s]", al, 1) == "[" + longArg + "]");
    }

    // Malformed, extra, mismatched, oversized, and dangerous specifiers emit literally with zero UB
    {
        const LocFormatArg a1[1] = { LocFormatArg::fromString("OK") };
        CHECK(FormatLocTemplate("%s %s %s %n %99999s %", a1, 1) == "OK %s %s %n %99999s %");
        CHECK(FormatLocTemplate("%d %f %s", a1, 1) == "%d %f OK");
    }
    {
        CHECK(FormatLocTemplate("%s %d %", nullptr, 0) == "%s %d %");
    }
    // Width/precision boundary checks, INT32_MIN, and non-recursive string argument substitution
    {
        const LocFormatArg af[1] = { LocFormatArg::fromFloat(1.25f) };
        const std::string padded = FormatLocTemplate("%64.9f", af, 1);
        CHECK(padded.size() == 64U && padded.substr(padded.size() - 11U) == "1.250000000");
        const std::string widthOnly = FormatLocTemplate("%10f", af, 1);
        CHECK(widthOnly.size() == 10U && widthOnly.substr(widthOnly.size() - 8U) == "1.250000");
        CHECK(FormatLocTemplate("%.10f %99.1f", af, 1) == "%.10f %99.1f");
    }
    {
        const LocFormatArg aMin[1] = { LocFormatArg::fromInt(INT32_MIN) };
        CHECK(FormatLocTemplate("%d", aMin, 1) == "-2147483648");
    }
    {
        const LocFormatArg aStr[2] = { LocFormatArg::fromString("%s %d"), LocFormatArg::fromString("tail") };
        CHECK(FormatLocTemplate("%1.1s", aStr, 1) == "%1.1s");
        CHECK(FormatLocTemplate("[%s|%s]", aStr, 2) == "[%s %d|tail]");
    }

    ++g_passed;
    return 0;
}

int TestLockPersistenceAndBatchSkip() {
    ItemLockSet locks;
    locks.setLocked(10, 26, true);
    locks.setLocked(50, 0, true);
    CHECK(locks.isLocked(10, 26));
    CHECK(!locks.isLocked(10, 0)); // keyed by (item_id, imod)!

    const std::string text = locks.serializeText();
    ItemLockSet reloaded;
    reloaded.deserializeText(text);
    CHECK(reloaded.size() == 2);
    CHECK(reloaded.isLocked(10, 26));
    CHECK(reloaded.isLocked(50, 0));

    std::vector<RawVisualInputEntry> raw = {
        {0, 10, MakeFlags(26, 0), 1, kItemTypeOneHanded, 0, 600, -1, 1.5f, false, 0, "Balanced Sword", "Sword", -1.0f},
        {1, 10, MakeFlags(0, 0),  2, kItemTypeOneHanded, 0, 300, -1, 1.5f, false, 0, "Sword",          "Sword", -1.0f},
        {2, 50, MakeFlags(0, 0),  4, kItemTypeGoods,     0, 30,  -1, 5.0f, false, 50,"Grain",          "Grain", -1.0f},
    };
    const auto rows = BuildVisualRows(raw, &reloaded);
    // Right-pane << batch skips locked rows (indices 0 & 2), keeps only index 1
    const auto rightBatch = CollectBatchTransferableIndices(rows, true, &reloaded);
    CHECK(rightBatch.size() == 1 && rightBatch[0] == 1);
    // Left-pane >> batch never locks
    const auto leftBatch = CollectBatchTransferableIndices(rows, false, &reloaded);
    CHECK(leftBatch.size() == 3);

    // Per-save sibling lock path derivation and empty-state reset
    CHECK(MakeSaveLocksPath("").empty());
    CHECK(MakeSaveLocksPath("C:\\Users\\test\\Documents\\Mount&Blade Warband Savegames\\Native\\sg00.sav") ==
          "C:\\Users\\test\\Documents\\Mount&Blade Warband Savegames\\Native\\sg00.sav.locks");
    CHECK(!reloaded.empty());
    reloaded.clear();
    CHECK(reloaded.empty() && reloaded.size() == 0);

    // toggle() adds then removes
    CHECK(reloaded.toggle(42, 3));
    CHECK(reloaded.isLocked(42, 3));
    CHECK(!reloaded.toggle(42, 3));
    CHECK(!reloaded.isLocked(42, 3));
    CHECK(!reloaded.toggle(-1, 0));

    // Exact (itemId, imod) isolation and lock/unlock round-trip
    ItemLockSet bounds;
    bounds.setLocked(-1, 0, true);
    bounds.setLocked(-100, 5, true);
    CHECK(bounds.empty());
    CHECK(!bounds.isLocked(-1, 0));
    bounds.setLocked(10, 0, true);
    bounds.setLocked(10, kImodMaxCount - 1, true); // imod 42
    CHECK(bounds.size() == 2);
    CHECK(bounds.isLocked(10, 0));
    CHECK(bounds.isLocked(10, 42));
    CHECK(!bounds.isLocked(10, 1));
    CHECK(!bounds.isLocked(11, 0));
    CHECK(!bounds.isLocked(10, 43));
    bounds.setLocked(10, 0, false);
    CHECK(bounds.size() == 1 && !bounds.isLocked(10, 0) && bounds.isLocked(10, 42));

    // Malformed lines, comments, CRLF, INT32_MAX overflow (32-bit/64-bit portable), negative/OOB imod, and trailing junk
    ItemLockSet parsed;
    parsed.deserializeText(
        "# comment line\r\n"
        "; semicolon comment\r\n"
        "   \t  \r\n"
        "  12 : 4  # inline comment\r\n"
        "99:0\r\n"
        "12abc:0\r\n"
        "12:0xyz\r\n"
        "-5:0\r\n"
        "10:-1\r\n"
        "10:43\r\n"
        "10:255\r\n"
        "2147483648:0\r\n"
        "4294967296:0\r\n"
        "9223372036854775807:0\r\n"
        "99999999999999999999:0\r\n"
        "2147483647:42\r\n"
        "nocolon\r\n");
    CHECK(parsed.size() == 3);
    CHECK(parsed.isLocked(12, 4));
    CHECK(parsed.isLocked(99, 0));
    CHECK(parsed.isLocked(INT32_MAX, 42));
    CHECK(!parsed.isLocked(10, 43));
    CHECK(!parsed.isLocked(10, 255));
    CHECK(!parsed.isLocked(-5, 0));

    // Serialize -> deserialize round-trip preserves valid boundary entries only
    ItemLockSet roundTrip;
    roundTrip.deserializeText(parsed.serializeText());
    CHECK(roundTrip.size() == 3);
    CHECK(roundTrip.isLocked(12, 4));
    CHECK(roundTrip.isLocked(99, 0));
    CHECK(roundTrip.isLocked(INT32_MAX, 42));

    ++g_passed;
    return 0;
}

int TestLifoLedgerAntiArbitrageAndSlotUndo() {
    TradeSessionLedger ledger;
    const uint64_t swordKey = (static_cast<uint64_t>(10) << 32) | MakeFlags(0, 0);

    // Buy 2 swords at 300 each (vanilla price) -> totalCost = -600
    auto p1 = ledger.recordBuy(swordKey, 10, 0, kItemTypeOneHanded, 2, 300, false, 0);
    CHECK(!p1.blockedByAntiArbitrage);
    CHECK(p1.freshUnits == 2 && p1.returnUnits == 0 && p1.totalCostDelta == -600);
    CHECK(ledger.totalCost() == -600);

    // Return 1 sword -> LIFO pops exact 300 (even if sell price would be 120!) with isReturn=true
    CHECK(ledger.previewReturnPrice(swordKey, true) == 300);

    auto p2 = ledger.recordSell(swordKey, 10, 0, kItemTypeOneHanded, 1, 120, false, 0);
    CHECK(p2.returnUnits == 1 && p2.freshUnits == 0 && p2.totalCostDelta == 300);
    CHECK(p2.scriptEventsReturn == 1 && p2.scriptEventsFresh == 0);
    CHECK(ledger.totalCost() == -300);

    // Sell 2 more: 1st returns remaining bought @ 300, 2nd is fresh sell @ 120 -> +420, net = +120
    auto p3 = ledger.recordSell(swordKey, 10, 0, kItemTypeOneHanded, 2, 120, false, 0);
    CHECK(p3.returnUnits == 1 && p3.freshUnits == 1 && p3.totalCostDelta == 420);
    CHECK(ledger.totalCost() == 120);

    // itp_type_goods cross-imod anti-arbitrage guard:
    // Buy spice (itemId=70, imod=0), then attempt to sell spice (itemId=70, imod=5) -> BLOCKED!
    const uint64_t spiceNormal = (static_cast<uint64_t>(70) << 32) | MakeFlags(0, 0);
    const uint64_t spiceAltMod = (static_cast<uint64_t>(70) << 32) | MakeFlags(5, 0);
    auto bSpice = ledger.recordBuy(spiceNormal, 70, 0, kItemTypeGoods, 1, 500, false, 0);
    CHECK(!bSpice.blockedByAntiArbitrage);
    auto sSpiceBad = ledger.recordSell(spiceAltMod, 70, 5, kItemTypeGoods, 1, 450, false, 0);
    CHECK(sSpiceBad.blockedByAntiArbitrage);

    // stack_consumables_by_unit == 1: packPrice=10, M=50 -> buying 50 units pays EXACTLY 10 and triggers 1 event!
    TradeSessionLedger consLedger;
    const uint64_t grainKey = (static_cast<uint64_t>(50) << 32) | MakeFlags(0, 0);
    auto cBuy1 = consLedger.recordBuy(grainKey, 50, 0, kItemTypeGoods, 1, 10, true, 50);
    CHECK(cBuy1.totalCostDelta == -1 && cBuy1.scriptEventsFresh == 0); // 1-denar floor!
    auto cBuy49 = consLedger.recordBuy(grainKey, 50, 0, kItemTypeGoods, 49, 10, true, 50);
    CHECK(consLedger.totalCost() == -10 && cBuy49.scriptEventsFresh == 1); // Exact 10 denars + 1 full-pack event!
    auto cRet50 = consLedger.recordSell(grainKey, 50, 0, kItemTypeGoods, 50, 8, true, 50);
    CHECK(cRet50.returnUnits == 50 && cRet50.freshUnits == 0);
    CHECK(cRet50.totalCostDelta == 10 && consLedger.totalCost() == 0);
    CHECK(cRet50.scriptEventsReturn == 1 && cRet50.scriptEventsFresh == 0); // Return triggers 1 rollback event!

    // SlotUndoRecorder: ignores nullptr, isolates distinct slotsObj pointers, keeps first value
    SlotUndoRecorder undo;
    int dummySlotsObj = 0;
    int dummySlotsObj2 = 0;
    std::unordered_map<int32_t, int64_t> fakeSlots = { {100, 1000}, {101, 500} };
    std::unordered_map<int32_t, int64_t> fakeSlots2 = { {100, 777} };
    auto writeSlot = [&](int32_t slotNo, int64_t newVal) {
        undo.recordBeforeWrite(&dummySlotsObj, slotNo, fakeSlots[slotNo]);
        fakeSlots[slotNo] = newVal;
    };
    undo.recordBeforeWrite(nullptr, 100, 999);
    CHECK(undo.size() == 0);
    writeSlot(100, 950);
    writeSlot(100, 100); // clamped at bottom!
    writeSlot(101, 600);
    undo.recordBeforeWrite(&dummySlotsObj2, 100, fakeSlots2[100]);
    fakeSlots2[100] = 123;
    CHECK(undo.size() == 3);
    bool objMatched = true;
    undo.rollbackAll([&](void* obj, int32_t slotNo, int64_t orig) {
        if (obj == &dummySlotsObj) {
            fakeSlots[slotNo] = orig;
        } else if (obj == &dummySlotsObj2) {
            fakeSlots2[slotNo] = orig;
        } else {
            objMatched = false;
        }
    });
    CHECK(objMatched);
    CHECK(fakeSlots[100] == 1000 && fakeSlots[101] == 500 && fakeSlots2[100] == 777);
    CHECK(undo.size() == 0);

    // Reverse cross-imod anti-arbitrage guard + unblock after full return
    {
        TradeSessionLedger rev;
        const uint64_t silk0 = (static_cast<uint64_t>(71) << 32) | MakeFlags(0, 0);
        const uint64_t silk3 = (static_cast<uint64_t>(71) << 32) | MakeFlags(3, 0);
        CHECK(!rev.recordSell(silk0, 71, 0, kItemTypeGoods, 1, 400, false, 0).blockedByAntiArbitrage);
        CHECK(rev.previewReturnPrice(silk0, false) == 400);
        CHECK(rev.previewReturnPrice(silk0, true) == -1);
        CHECK(rev.isCrossImodGoodsBlocked(71, 3, kItemTypeGoods, false));
        CHECK(rev.recordBuy(silk3, 71, 3, kItemTypeGoods, 1, 450, false, 0).blockedByAntiArbitrage);
        // Reclaiming the sold silk clears the opposite stack and lifts the cross-imod guard
        auto rec = rev.recordBuy(silk0, 71, 0, kItemTypeGoods, 1, 450, false, 0);
        CHECK(!rec.blockedByAntiArbitrage && rec.returnUnits == 1 && rec.totalCostDelta == -400);
        CHECK(!rev.isCrossImodGoodsBlocked(71, 3, kItemTypeGoods, false));
        CHECK(!rev.recordBuy(silk3, 71, 3, kItemTypeGoods, 1, 450, false, 0).blockedByAntiArbitrage);
    }

    // Consumable unit-stacked reclaim path (sell first, then buy back across pack boundary) + reset()
    {
        TradeSessionLedger recl;
        const uint64_t breadKey = (static_cast<uint64_t>(51) << 32) | MakeFlags(0, 0);
        auto s60 = recl.recordSell(breadKey, 51, 0, kItemTypeGoods, 60, 10, true, 50);
        CHECK(s60.freshUnits == 60 && s60.scriptEventsFresh == 1 && recl.totalCost() > 0);
        const int32_t soldSum = recl.totalCost();
        CHECK(recl.previewReturnPrice(breadKey, false) >= 0);
        auto b60 = recl.recordBuy(breadKey, 51, 0, kItemTypeGoods, 60, 20, true, 50);
        CHECK(b60.returnUnits == 60 && b60.freshUnits == 0 && b60.scriptEventsReturn == 1);
        CHECK(recl.totalCost() == 0 && (b60.totalCostDelta + soldSum) == 0);
        auto b10 = recl.recordBuy(breadKey, 51, 0, kItemTypeGoods, 10, 20, true, 50);
        CHECK(b10.freshUnits == 10 && recl.totalCost() < 0);
        recl.reset();
        CHECK(recl.totalCost() == 0 && recl.previewReturnPrice(breadKey, true) == -1);
        CHECK(recl.previewReturnPrice(breadKey, false) == -1);
        // After reset, fresh buy starts from cum=0 again (first unit price 1 denar for packPrice=10, M=50)
        auto fresh1 = recl.recordBuy(breadKey, 51, 0, kItemTypeGoods, 1, 10, true, 50);
        CHECK(fresh1.returnUnits == 0 && fresh1.freshUnits == 1 && fresh1.totalCostDelta == -1);
    }

    ++g_passed;
    return 0;
}

int TestImprovedTachengComparison() {
    ItemCompareSpec eq[9]{};

    // Slot 0: 1H Lethal Sword (Cut 32, Pierce 24)
    eq[0].itemId = 1; eq[0].itemType = kItemTypeOneHanded;
    eq[0].swingDamage = 32; eq[0].swingDamageType = kDamageTypeCut;
    eq[0].thrustDamage = 24; eq[0].thrustDamageType = kDamageTypePierce;
    eq[0].speedRating = 98; eq[0].weaponLength = 95; eq[0].weight = 1.5f;

    // Slot 1: 1H Pure Blunt Mace (Blunt 26)
    eq[1].itemId = 2; eq[1].itemType = kItemTypeOneHanded;
    eq[1].swingDamage = 26; eq[1].swingDamageType = kDamageTypeBlunt;
    eq[1].thrustDamage = 0;
    eq[1].speedRating = 95; eq[1].weaponLength = 75; eq[1].weight = 2.0f;

    // Slot 2: Pure 2H Greatsword (type=3 + itp_two_handed)
    eq[2].itemId = 3; eq[2].itemType = kItemTypeTwoHanded;
    eq[2].properties = kItpTwoHanded;
    eq[2].swingDamage = 48; eq[2].swingDamageType = kDamageTypeCut;

    // Slot 3: Thrust-only Spear with itcf_overswing_spear (MUST NOT be treated as slash polearm!)
    eq[3].itemId = 4; eq[3].itemType = kItemTypePolearm;
    eq[3].capabilities = kItcfOverswingSpear; // Critical trap from Spec 4.4!
    eq[3].swingDamage = 20; eq[3].swingDamageType = kDamageTypeBlunt;
    eq[3].thrustDamage = 30; eq[3].thrustDamageType = kDamageTypePierce;

    // Slot 5: Body Armor
    eq[5].itemId = 50; eq[5].itemType = kItemTypeBodyArmor;
    eq[5].bodyArmor = 45; eq[5].legArmor = 14; eq[5].weight = 18.0f;

    // Slot 8: Horse
    eq[8].itemId = 80; eq[8].itemType = kItemTypeHorse;
    eq[8].bodyArmor = 40; eq[8].speedRating = 42; eq[8].hitPoints = 150;

    // 1. Pure blunt vs lethal sword isolation
    ItemCompareSpec newMace = eq[1];
    newMace.itemId = 200; newMace.swingDamage = 30;
    CHECK(IsPureBluntWeapon(newMace));
    CHECK(!IsPureBluntWeapon(eq[0]));
    CHECK(FindCompareTargetSlot(newMace, eq, -1) == 1); // Matches slot 1 (Mace), NOT slot 0 (Sword)!

    // 2. Bastard sword (type=3, !itp_two_handed) must NOT auto-match pure 2H (slot 2)
    ItemCompareSpec bastard{};
    bastard.itemId = 201; bastard.itemType = kItemTypeTwoHanded; bastard.properties = 0;
    bastard.swingDamage = 38; bastard.swingDamageType = kDamageTypeCut;
    CHECK(FindCompareTargetSlot(bastard, eq, -1) == -1);
    // ...UNLESS player explicitly clicked weapon slot 2 as comparison anchor!
    CHECK(FindCompareTargetSlot(bastard, eq, 2) == 2);

    // 3. Polearm 3-way split & itcf_overswing_spear negative test!
    CHECK(ClassifyPolearmSubClass(eq[3]) == PolearmSubClass::ThrustSpear); // NOT SlashPolearm!
    ItemCompareSpec glaive{};
    glaive.itemId = 202; glaive.itemType = kItemTypePolearm;
    glaive.capabilities = kItcfOverswingPolearm | kItcfSlashleftPolearm;
    glaive.swingDamage = 44; glaive.swingDamageType = kDamageTypeCut;
    CHECK(ClassifyPolearmSubClass(glaive) == PolearmSubClass::SlashPolearm);
    CHECK(FindCompareTargetSlot(glaive, eq, -1) == -1); // Does not collide with thrust spear!

    ItemCompareSpec lance{};
    lance.itemId = 203; lance.itemType = kItemTypePolearm;
    lance.properties = kItpCouchable;
    lance.thrustDamage = 34; lance.thrustDamageType = kDamageTypePierce;
    CHECK(ClassifyPolearmSubClass(lance) == PolearmSubClass::Couchable);
    CHECK(FindCompareTargetSlot(lance, eq, -1) == -1);

    // 4. Horseback restriction must NOT split bow comparison
    ItemCompareSpec shortBow{};
    shortBow.itemId = 300; shortBow.itemType = kItemTypeBow; shortBow.properties = 0;
    shortBow.thrustDamage = 22; shortBow.thrustDamageType = kDamageTypePierce;
    ItemCompareSpec longBow = shortBow;
    longBow.itemId = 301; longBow.properties = kItpCantUseHorseback; longBow.thrustDamage = 30;
    CHECK(AreWeaponsSameSubClass(shortBow, longBow));

    // 5. Armor & Horse 1:1 + delta calculation (including weight lowerIsBetter)
    ItemCompareSpec betterPlate = eq[5];
    betterPlate.itemId = 51; betterPlate.bodyArmor = 55; betterPlate.weight = 16.0f;
    CHECK(FindCompareTargetSlot(betterPlate, eq, -1) == 5);
    const auto deltas = ComputeCompareDeltas(betterPlate, eq[5]);
    CHECK(deltas.size() == 2);
    CHECK(deltas[0].kind == CompareDeltaRow::StatKind::BodyArmor && deltas[0].intDelta == 10 && deltas[0].isImprovement());
    CHECK(deltas[1].kind == CompareDeltaRow::StatKind::Weight && deltas[1].floatDelta < -1.9f && deltas[1].isImprovement());

    // 6. RangedDamage (arrows/bows/crossbows/firearms) vs ThrowDamage (thrown) vs melee ThrustDamage split
    ItemCompareSpec eqArrow{};
    eqArrow.itemId = 400; eqArrow.itemType = kItemTypeArrows;
    eqArrow.thrustDamage = 10; eqArrow.maxAmmo = 24; eqArrow.weight = 3.0f;
    ItemCompareSpec hoverArrow = eqArrow;
    hoverArrow.itemId = 401; hoverArrow.thrustDamage = 1; hoverArrow.maxAmmo = 32;
    const auto arrowDeltas = ComputeCompareDeltas(hoverArrow, eqArrow);
    CHECK(arrowDeltas.size() == 2);
    CHECK(arrowDeltas[0].kind == CompareDeltaRow::StatKind::RangedDamage && arrowDeltas[0].intDelta == -9 && arrowDeltas[0].isRegression());
    CHECK(arrowDeltas[1].kind == CompareDeltaRow::StatKind::MaxAmmo && arrowDeltas[1].intDelta == 8 && arrowDeltas[1].isImprovement());

    ItemCompareSpec eqBow{};
    eqBow.itemId = 410; eqBow.itemType = kItemTypeBow;
    eqBow.thrustDamage = 24; eqBow.speedRating = 88; eqBow.missileSpeed = 52; eqBow.weight = 1.5f;
    ItemCompareSpec hoverBow = eqBow;
    hoverBow.itemId = 411; hoverBow.thrustDamage = 30; hoverBow.missileSpeed = 60;
    const auto bowDeltas = ComputeCompareDeltas(hoverBow, eqBow);
    CHECK(bowDeltas.size() == 2);
    CHECK(bowDeltas[0].kind == CompareDeltaRow::StatKind::RangedDamage && bowDeltas[0].intDelta == 6 && bowDeltas[0].isImprovement());
    CHECK(bowDeltas[1].kind == CompareDeltaRow::StatKind::MissileSpeed && bowDeltas[1].intDelta == 8 && bowDeltas[1].isImprovement());

    ItemCompareSpec eqJarid{};
    eqJarid.itemId = 420; eqJarid.itemType = kItemTypeThrown;
    eqJarid.thrustDamage = 35; eqJarid.speedRating = 90; eqJarid.missileSpeed = 28; eqJarid.maxAmmo = 5; eqJarid.weight = 4.0f;
    ItemCompareSpec hoverJarid = eqJarid;
    hoverJarid.itemId = 421; hoverJarid.thrustDamage = 42; hoverJarid.maxAmmo = 7;
    const auto throwDeltas = ComputeCompareDeltas(hoverJarid, eqJarid);
    CHECK(throwDeltas.size() == 2);
    CHECK(throwDeltas[0].kind == CompareDeltaRow::StatKind::ThrowDamage && throwDeltas[0].intDelta == 7 && throwDeltas[0].isImprovement());
    CHECK(throwDeltas[1].kind == CompareDeltaRow::StatKind::MaxAmmo && throwDeltas[1].intDelta == 2 && throwDeltas[1].isImprovement());

    // Melee spear thrust remains ThrustDamage
    ItemCompareSpec hoverSpear = eq[3];
    hoverSpear.itemId = 430; hoverSpear.thrustDamage = 36;
    const auto spearDeltas = ComputeCompareDeltas(hoverSpear, eq[3]);
    CHECK(spearDeltas.size() == 1);
    CHECK(spearDeltas[0].kind == CompareDeltaRow::StatKind::ThrustDamage && spearDeltas[0].intDelta == 6 && spearDeltas[0].isImprovement());

    // 7. Incompatible selected weapon slot anchor is ignored; subclass mismatch checks
    {
        ItemCompareSpec shieldEq{};
        shieldEq.itemId = 500; shieldEq.itemType = kItemTypeShield;
        shieldEq.hitPoints = 300; shieldEq.bodyArmor = 10; shieldEq.weaponLength = 50;
        shieldEq.speedRating = 90; shieldEq.weight = 3.0f;

        ItemCompareSpec eqWithBow[9]{};
        eqWithBow[0].itemId = 501; eqWithBow[0].itemType = kItemTypeBow; eqWithBow[0].thrustDamage = 25;
        CHECK(FindCompareTargetSlot(shieldEq, eqWithBow, 0) == -1);

        CHECK(!AreWeaponsSameSubClass(glaive, eq[3]));
        CHECK(!AreWeaponsSameSubClass(lance, glaive));
        CHECK(!AreWeaponsSameSubClass(lance, eq[3]));
        CHECK(IsBroadWeaponFamilyCompatible(lance, eq[3]));
        CHECK(!IsBroadWeaponFamilyCompatible(shieldEq, eqWithBow[0]));

        // Head / Foot / Hand 1:1 slots and empty slot -> -1
        ItemCompareSpec head{}; head.itemId = 510; head.itemType = kItemTypeHeadArmor;
        ItemCompareSpec foot{}; foot.itemId = 511; foot.itemType = kItemTypeFootArmor;
        ItemCompareSpec hand{}; hand.itemId = 512; hand.itemType = kItemTypeHandArmor;
        CHECK(FindCompareTargetSlot(head, eqWithBow, -1) == -1);
        eqWithBow[4] = head; eqWithBow[6] = foot; eqWithBow[7] = hand;
        CHECK(FindCompareTargetSlot(head, eqWithBow, -1) == 4);
        CHECK(FindCompareTargetSlot(foot, eqWithBow, -1) == 6);
        CHECK(FindCompareTargetSlot(hand, eqWithBow, -1) == 7);

        // Shield delta coverage + weight threshold (< 0.05f omitted)
        ItemCompareSpec shieldBetter = shieldEq;
        shieldBetter.itemId = 520;
        shieldBetter.hitPoints = 340;
        shieldBetter.bodyArmor = 14;
        shieldBetter.weaponLength = 55;
        shieldBetter.speedRating = 85;
        shieldBetter.weight = 3.04f; // |delta| < 0.05f -> omitted
        const auto shDeltas = ComputeCompareDeltas(shieldBetter, shieldEq);
        CHECK(shDeltas.size() == 4);
        CHECK(shDeltas[0].kind == CompareDeltaRow::StatKind::HitPoints && shDeltas[0].intDelta == 40);
        CHECK(shDeltas[1].kind == CompareDeltaRow::StatKind::ShieldResistance && shDeltas[1].intDelta == 4);
        CHECK(shDeltas[2].kind == CompareDeltaRow::StatKind::ShieldSize && shDeltas[2].intDelta == 5);
        CHECK(shDeltas[3].kind == CompareDeltaRow::StatKind::SpeedRating && shDeltas[3].intDelta == -5);

        // Horse delta coverage
        ItemCompareSpec horseBetter = eq[8];
        horseBetter.itemId = 530;
        horseBetter.bodyArmor = 50;
        horseBetter.speedRating = 45;
        horseBetter.missileSpeed = 40;
        horseBetter.thrustDamage = 28;
        horseBetter.hitPoints = 165;
        const auto hDeltas = ComputeCompareDeltas(horseBetter, eq[8]);
        CHECK(hDeltas.size() == 5);
        CHECK(hDeltas[0].kind == CompareDeltaRow::StatKind::HorseArmor);
        CHECK(hDeltas[1].kind == CompareDeltaRow::StatKind::HorseSpeed);
        CHECK(hDeltas[2].kind == CompareDeltaRow::StatKind::HorseManeuver);
        CHECK(hDeltas[3].kind == CompareDeltaRow::StatKind::HorseCharge);
        CHECK(hDeltas[4].kind == CompareDeltaRow::StatKind::HitPoints);

        // Firearms & bullets coverage
        ItemCompareSpec pistolEq{};
        pistolEq.itemId = 540; pistolEq.itemType = kItemTypePistol;
        pistolEq.thrustDamage = 40; pistolEq.speedRating = 60; pistolEq.missileSpeed = 120; pistolEq.weight = 2.0f;
        ItemCompareSpec musketHover = pistolEq;
        musketHover.itemId = 541; musketHover.itemType = kItemTypeMusket; musketHover.thrustDamage = 65;
        const auto gunDeltas = ComputeCompareDeltas(musketHover, pistolEq);
        CHECK(gunDeltas.size() == 1 && gunDeltas[0].kind == CompareDeltaRow::StatKind::RangedDamage && gunDeltas[0].intDelta == 25);

        ItemCompareSpec bulletsEq{};
        bulletsEq.itemId = 542; bulletsEq.itemType = kItemTypeBullets; bulletsEq.thrustDamage = 2; bulletsEq.maxAmmo = 20;
        ItemCompareSpec bulletsHover = bulletsEq;
        bulletsHover.itemId = 543; bulletsHover.maxAmmo = 30;
        const auto bulDeltas = ComputeCompareDeltas(bulletsHover, bulletsEq);
        CHECK(bulDeltas.size() == 1 && bulDeltas[0].kind == CompareDeltaRow::StatKind::MaxAmmo && bulDeltas[0].intDelta == 10);

        // Fix 1: Cross-subtype ranged weapons and zero-maxAmmo arrows suppress bogus MaxAmmo delta
        auto hasKind = [](const std::vector<CompareDeltaRow>& rows, CompareDeltaRow::StatKind kind) {
            for (const auto& r : rows) {
                if (r.kind == kind) return true;
            }
            return false;
        };

        ItemCompareSpec jaridHover{};
        jaridHover.itemId = 550; jaridHover.itemType = kItemTypeThrown;
        jaridHover.thrustDamage = 40; jaridHover.speedRating = 95; jaridHover.missileSpeed = 30;
        jaridHover.maxAmmo = 5; jaridHover.weight = 4.5f;

        struct CrossLauncherCase {
            uint8_t itemType;
            int32_t maxAmmo;
        };
        const CrossLauncherCase kCrossLaunchers[] = {
            { kItemTypeBow,      0 },
            { kItemTypeCrossbow, 1 },
            { kItemTypeMusket,   1 },
        };
        for (const auto& tc : kCrossLaunchers) {
            ItemCompareSpec eqLauncher{};
            eqLauncher.itemId = 551; eqLauncher.itemType = tc.itemType;
            eqLauncher.thrustDamage = 25; eqLauncher.speedRating = 80; eqLauncher.missileSpeed = 55;
            eqLauncher.maxAmmo = tc.maxAmmo; eqLauncher.weight = 2.0f;

            const auto crossDeltas = ComputeCompareDeltas(jaridHover, eqLauncher);
            CHECK(!hasKind(crossDeltas, CompareDeltaRow::StatKind::MaxAmmo));
            CHECK(crossDeltas.size() == 4);
            CHECK(crossDeltas[0].kind == CompareDeltaRow::StatKind::ThrowDamage);
            CHECK(crossDeltas[1].kind == CompareDeltaRow::StatKind::SpeedRating);
            CHECK(crossDeltas[2].kind == CompareDeltaRow::StatKind::MissileSpeed);
            CHECK(crossDeltas[3].kind == CompareDeltaRow::StatKind::Weight);
        }

        // Thrown vs Thrown with maxAmmo == 0 omits MaxAmmo; Thrown vs Thrown with maxAmmo > 0 emits MaxAmmo
        {
            ItemCompareSpec eqThrownZero = jaridHover;
            eqThrownZero.itemId = 552; eqThrownZero.maxAmmo = 0; eqThrownZero.thrustDamage = 30;
            const auto zeroThrown = ComputeCompareDeltas(jaridHover, eqThrownZero);
            CHECK(!hasKind(zeroThrown, CompareDeltaRow::StatKind::MaxAmmo));
            CHECK(zeroThrown.size() == 1 && zeroThrown[0].kind == CompareDeltaRow::StatKind::ThrowDamage);

            ItemCompareSpec eqThrownPos = jaridHover;
            eqThrownPos.itemId = 553; eqThrownPos.maxAmmo = 3; eqThrownPos.thrustDamage = 35;
            const auto posThrown = ComputeCompareDeltas(jaridHover, eqThrownPos);
            CHECK(hasKind(posThrown, CompareDeltaRow::StatKind::MaxAmmo));
            CHECK(posThrown.size() == 2 && posThrown[1].intDelta == 2);
        }

        // Arrows with maxAmmo == 0 on either side omit MaxAmmo while preserving RangedDamage & Weight
        {
            ItemCompareSpec arrEq{};
            arrEq.itemId = 554; arrEq.itemType = kItemTypeArrows;
            arrEq.thrustDamage = 4; arrEq.maxAmmo = 24; arrEq.weight = 3.0f;
            ItemCompareSpec arrHoverZero = arrEq;
            arrHoverZero.itemId = 555; arrHoverZero.thrustDamage = 8; arrHoverZero.maxAmmo = 0; arrHoverZero.weight = 2.5f;

            const auto arrD1 = ComputeCompareDeltas(arrHoverZero, arrEq);
            CHECK(!hasKind(arrD1, CompareDeltaRow::StatKind::MaxAmmo));
            CHECK(arrD1.size() == 2);
            CHECK(arrD1[0].kind == CompareDeltaRow::StatKind::RangedDamage && arrD1[0].intDelta == 4);
            CHECK(arrD1[1].kind == CompareDeltaRow::StatKind::Weight);

            const auto arrD2 = ComputeCompareDeltas(arrEq, arrHoverZero);
            CHECK(!hasKind(arrD2, CompareDeltaRow::StatKind::MaxAmmo));
            CHECK(arrD2.size() == 2);
            CHECK(arrD2[0].kind == CompareDeltaRow::StatKind::RangedDamage && arrD2[0].intDelta == -4);
            CHECK(arrD2[1].kind == CompareDeltaRow::StatKind::Weight);
        }
    }

    ++g_passed;
    return 0;
}

int TestBaseNameModifierTierAndConsumableCharges() {
    // 1. ClassifyModifierTier: 7-tier rarity progression (offline default table + live priceFactor)
    // Negative tiers: Broken (red) / Worn (orange-brown)
    CHECK(ClassifyModifierTier(41) == ModifierTier::Broken);      // rotten (0.05)
    CHECK(ClassifyModifierTier(30) == ModifierTier::Broken);      // lame (0.40)
    CHECK(ClassifyModifierTier(40) == ModifierTier::Broken);      // smelling (0.40)
    CHECK(ClassifyModifierTier(1) == ModifierTier::Broken);       // cracked (0.50)
    CHECK(ClassifyModifierTier(21) == ModifierTier::Broken);      // tattered (0.50)
    CHECK(ClassifyModifierTier(2) == ModifierTier::Broken);       // rusty (0.55)
    CHECK(ClassifyModifierTier(31) == ModifierTier::Worn);        // swaybacked (0.60)
    CHECK(ClassifyModifierTier(3) == ModifierTier::Worn);         // bent (0.65)
    CHECK(ClassifyModifierTier(5) == ModifierTier::Worn);         // battered (0.75)
    CHECK(ClassifyModifierTier(32) == ModifierTier::Worn);        // stubborn (0.90)
    CHECK(ClassifyModifierTier(39) == ModifierTier::Worn);        // two_day_old (0.90)

    // Neutral tier: Plain
    CHECK(ClassifyModifierTier(0) == ModifierTier::Plain);        // plain (1.00)
    CHECK(ClassifyModifierTier(37) == ModifierTier::Plain);       // fresh (1.00)
    CHECK(ClassifyModifierTier(38) == ModifierTier::Plain);       // day_old (1.00)

    // Weapons progression: Good -> Fine -> Rare -> Masterwork
    CHECK(ClassifyModifierTier(10) == ModifierTier::Good);        // fine (1.90)
    CHECK(ClassifyModifierTier(18) == ModifierTier::Good);        // heavy (1.90)
    CHECK(ClassifyModifierTier(13) == ModifierTier::Fine);        // balanced (3.50)
    CHECK(ClassifyModifierTier(19) == ModifierTier::Fine);        // strong (4.90)
    CHECK(ClassifyModifierTier(14) == ModifierTier::Rare);        // tempered (6.70)
    CHECK(ClassifyModifierTier(15) == ModifierTier::Rare);        // deadly (8.50)
    CHECK(ClassifyModifierTier(16) == ModifierTier::Masterwork);  // exquisite (14.50)
    CHECK(ClassifyModifierTier(17) == ModifierTier::Masterwork);  // masterwork (17.50)

    // Armor & shield progression: Good -> Fine -> Rare -> Masterwork
    CHECK(ClassifyModifierTier(24) == ModifierTier::Good);        // sturdy (1.70)
    CHECK(ClassifyModifierTier(25) == ModifierTier::Good);        // thick (2.60)
    CHECK(ClassifyModifierTier(28) == ModifierTier::Good);        // superb (2.50, no longer misclassified as Masterwork)
    CHECK(ClassifyModifierTier(26) == ModifierTier::Fine);        // hardened (3.90)
    CHECK(ClassifyModifierTier(27) == ModifierTier::Rare);        // reinforced (6.50)
    CHECK(ClassifyModifierTier(29) == ModifierTier::Masterwork);  // lordly (11.50)

    // Horse progression: Broken (lame) -> Worn (swaybacked/stubborn) -> Rare (spirited) -> Masterwork (champion)
    CHECK(ClassifyModifierTier(35) == ModifierTier::Rare);        // spirited (6.50)
    CHECK(ClassifyModifierTier(36) == ModifierTier::Masterwork);  // champion (14.50)

    // Ammo special case: large_bag stays Good regardless of priceFactor override
    CHECK(ClassifyModifierTier(42) == ModifierTier::Good);        // large_bag (1.90)
    CHECK(ClassifyModifierTier(42, 4.00f) == ModifierTier::Good);
    CHECK(ClassifyModifierTier(37, 2.00f) == ModifierTier::Plain); // fresh stays Plain

    // Live priceFactor boundary thresholds
    CHECK(ClassifyModifierTier(12, 0.55f) == ModifierTier::Broken);
    CHECK(ClassifyModifierTier(12, 0.70f) == ModifierTier::Worn);
    CHECK(ClassifyModifierTier(12, 1.00f) == ModifierTier::Plain);
    CHECK(ClassifyModifierTier(12, 2.20f) == ModifierTier::Good);
    CHECK(ClassifyModifierTier(12, 3.60f) == ModifierTier::Fine);
    CHECK(ClassifyModifierTier(12, 6.50f) == ModifierTier::Rare);
    CHECK(ClassifyModifierTier(12, 12.0f) == ModifierTier::Masterwork);

    // 2. baseName display vs full displayName search (prefix + base name), plus consumableRemaining/Max
    std::vector<RawVisualInputEntry> raw = {
        {0, 600, MakeFlags(17, 0),  1, kItemTypeOneHanded, 0,
         5000, -1, 1.5f, false, 0,   "极 品 的 长 剑", "长 剑", 17.5f},
        {1, 601, MakeFlags(0, 0),   1, kItemTypeGoods, kItpFood | kItpConsumable,
         1, -1, 36.0f, false, 250,   "辎 重 车", "辎 重 车", 1.0f},
        {2, 601, MakeFlags(0, 67),  1, kItemTypeGoods, kItpFood | kItpConsumable,
         1, -1, 36.0f, false, 250,   "辎 重 车", "辎 重 车", 1.0f},
        {3, 602, MakeFlags(0, 0),   12, kItemTypeGoods, kItpFood | kItpConsumable,
         2, -1, 0.3f, true, 50,      "面 包", "面 包", 1.0f},
    };
    const auto rows = BuildVisualRows(raw, nullptr);
    CHECK(rows.size() == 4);

    // Masterwork sword: list shows baseName, search matches both prefix and base name
    CHECK(rows[0].baseName == "长 剑");
    CHECK(rows[0].displayName == "极 品 的 长 剑");
    CHECK(rows[0].modifierTier == ModifierTier::Masterwork);
    CHECK(FilterAndSortRows(rows, UiCategory::All, "极品", UiSortKey::Type, true).size() == 1);
    CHECK(FilterAndSortRows(rows, UiCategory::All, "长剑", UiSortKey::Type, true).size() == 1);
    CHECK(FilterAndSortRows(rows, UiCategory::All, "极品的长剑", UiSortKey::Type, true).size() == 1);

    // Two baggage trains with different consumed charges remain separate and expose remaining/max
    CHECK(rows[1].consumableRemaining == 250 && rows[1].consumableMax == 250);
    CHECK(rows[2].consumableRemaining == 183 && rows[2].consumableMax == 250);

    // Unit-stacked consumable does not report per-pack remaining/max
    CHECK(rows[3].consumableRemaining == 0 && rows[3].consumableMax == 0);

    ++g_passed;
    return 0;
}

int TestBidirectionalCapacityClamping() {
    // Vanilla96 player right pane: only 4 free slots -> clamp 10 -> 4 with PlayerFull
    auto r1 = ComputeMaxTransferable(10, false, true, 4, true);
    CHECK(r1.maxCount == 4 && r1.reason == CapacityLimitReason::PlayerFull);

    // Vanilla96 finite chest on left pane: only 2 free slots -> clamp 7 -> 2 with ContainerFull
    auto r2 = ComputeMaxTransferable(7, false, true, 2, false);
    CHECK(r2.maxCount == 2 && r2.reason == CapacityLimitReason::ContainerFull);

    // Dynamic mode: never clamped
    auto r3 = ComputeMaxTransferable(250, true, false, 0, true);
    CHECK(r3.maxCount == 250 && r3.reason == CapacityLimitReason::None);

    // Zero/negative availableQty and zero free slots on finite player/container targets
    auto rZeroQty = ComputeMaxTransferable(0, false, true, 4, true);
    CHECK(rZeroQty.maxCount == 0 && rZeroQty.reason == CapacityLimitReason::None);
    auto rNegQty = ComputeMaxTransferable(-3, false, true, 4, false);
    CHECK(rNegQty.maxCount == 0 && rNegQty.reason == CapacityLimitReason::None);
    auto rFullPlayer = ComputeMaxTransferable(5, false, true, 0, true);
    CHECK(rFullPlayer.maxCount == 0 && rFullPlayer.reason == CapacityLimitReason::PlayerFull);
    auto rFullContainer = ComputeMaxTransferable(5, false, true, 0, false);
    CHECK(rFullContainer.maxCount == 0 && rFullContainer.reason == CapacityLimitReason::ContainerFull);

    // Fix 4: Full-capacity notification helper + localization key/fallback contract
    CHECK(!ShouldNotifyCapacityFull(r1));
    CHECK(!ShouldNotifyCapacityFull(r2));
    CHECK(!ShouldNotifyCapacityFull(r3));
    CHECK(!ShouldNotifyCapacityFull(rZeroQty));
    CHECK(!ShouldNotifyCapacityFull(rNegQty));
    CHECK(ShouldNotifyCapacityFull(rFullPlayer));
    CHECK(ShouldNotifyCapacityFull(rFullContainer));
    CHECK(std::string(CapacityLimitLocKey(CapacityLimitReason::PlayerFull)) == "ui_inv_player_full");
    CHECK(std::string(CapacityLimitLocKey(CapacityLimitReason::ContainerFull)) == "ui_inv_container_full");
    CHECK(std::string(CapacityLimitLocKey(CapacityLimitReason::None)).empty());
    CHECK(std::string(CapacityLimitFallback(CapacityLimitReason::PlayerFull)) == "Inventory is full");
    CHECK(std::string(CapacityLimitFallback(CapacityLimitReason::ContainerFull)) == "Target container is full");
    CHECK(std::string(CapacityLimitFallback(CapacityLimitReason::None)).empty());

    // Blur auto-clamp drawer input
    CHECK(ClampDrawerQuantity(0, 12) == 1);
    CHECK(ClampDrawerQuantity(-5, 12) == 1);
    CHECK(ClampDrawerQuantity(999, 12) == 12);
    CHECK(ClampDrawerQuantity(7, 12) == 7);

    // Verified rglSlider_getPercentage (0..100) -> [1..maxQty] mapping + maxQty==1 guard
    CHECK(SliderPercentToQuantity(0.0f, 10) == 1);
    CHECK(SliderPercentToQuantity(50.0f, 11) == 6);
    CHECK(SliderPercentToQuantity(100.0f, 10) == 10);
    CHECK(SliderPercentToQuantity(10.0f, 11) == 2); // Not clamped to maxQty like old 0..1 bug!
    CHECK(SliderPercentToQuantity(75.0f, 1) == 1);  // Div-by-zero safe!

    ++g_passed;
    return 0;
}

int TestFormatExactListPrice() {
    CHECK(FormatExactListPrice(0) == "0");
    CHECK(FormatExactListPrice(29) == "29");
    CHECK(FormatExactListPrice(13450) == "13450");
    CHECK(FormatExactListPrice(99999) == "99999");
    CHECK(FormatExactListPrice(100000) == "100000");
    CHECK(FormatExactListPrice(125999) == "125999");
    CHECK(FormatExactListPrice(12500000) == "12500000");
    CHECK(FormatExactListPrice(INT32_MAX) == "2147483647");
    CHECK(FormatExactListPrice(-1) == "-1");
    CHECK(FormatExactListPrice(-1290000) == "-1290000");

    ++g_passed;
    return 0;
}

int TestSessionIncomingSplitLockPinningAndCategoryCounts() {
    SessionIncomingTracker incoming;
    const uint64_t appleKey = (static_cast<uint64_t>(50) << 32) | MakeFlags(0, 0);
    const uint64_t swordKey = (static_cast<uint64_t>(10) << 32) | MakeFlags(0, 0);

    // Move 2 apples (left -> right), then 3 more apples (accumulates to 5), then 1 sword (arrival order 2)
    incoming.recordTransfer(false, appleKey, 2);
    incoming.recordTransfer(false, appleKey, 3);
    incoming.recordTransfer(false, swordKey, 1);
    CHECK(incoming.getEntry(true, appleKey).qty == 5);
    CHECK(incoming.getEntry(true, swordKey).qty == 1);
    CHECK(incoming.getEntry(true, appleKey).order < incoming.getEntry(true, swordKey).order);

    // Returning 2 apples back (right -> left) reduces right incoming to 3 and does NOT mark left incoming
    incoming.recordTransfer(true, appleKey, 2);
    CHECK(incoming.getEntry(true, appleKey).qty == 3);
    CHECK(!incoming.hasAny(false));

    // Player right pane has: 8 apples total (5 original + 3 incoming), 1 sword (all incoming), 1 locked helm (normal)
    ItemLockSet locks;
    locks.setLocked(20, 0, true);
    std::vector<RawVisualInputEntry> rawRight = {
        {0, 50, MakeFlags(0, 0), 8, kItemTypeGoods,    kItpFood | kItpConsumable, 20, 45, 5.0f, false, 50, "Apple", "Apple", 1.0f},
        {1, 10, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0,                        300, 620, 1.5f, false, 0, "Sword", "Sword", 1.0f},
        {2, 20, MakeFlags(0, 0), 1, kItemTypeHeadArmor, 0,                        100, -1, 2.0f, false, 0,  "Helm",  "Helm",  1.0f},
    };

    const auto built = BuildVisualRows(rawRight, &locks, &incoming, /*isRightPane=*/true);
    // 3 incoming apples split from 5 normal apples + 1 incoming sword + 1 normal locked helm = 4 rows
    CHECK(built.size() == 4);

    // Category counts across built rows (distinct rows AND total item quantities)
    const auto counts = ComputeCategoryCounts(built);
    CHECK(counts.get(UiCategory::All) == 4);
    CHECK(counts.get(UiCategory::Weapons) == 1);
    CHECK(counts.get(UiCategory::Armor) == 1);
    CHECK(counts.get(UiCategory::Mounts) == 0);
    CHECK(counts.get(UiCategory::Misc) == 2); // normal apple + incoming apple
    CHECK(counts.getTotalItems(UiCategory::All) == 10); // 5 + 3 apples + 1 sword + 1 helm
    CHECK(counts.getTotalItems(UiCategory::Weapons) == 1);
    CHECK(counts.getTotalItems(UiCategory::Armor) == 1);
    CHECK(counts.getTotalItems(UiCategory::Mounts) == 0);
    CHECK(counts.getTotalItems(UiCategory::Misc) == 8); // 5 + 3 apples

    // Sort right pane by Price DESC with pinLockedToTop = true:
    //   1. Helm (normal, locked, price 100) -> pinned FIRST despite lower price
    //   2. Apple normal (qty 5, price 20)
    //   3. Apple incoming (qty 3, return price 45, order 1) -> docked at bottom in arrival order
    //   4. Sword incoming (qty 1, return price 620, order 2) -> docked AFTER apple despite higher price!
    const auto sorted = FilterAndSortRows(built, UiCategory::All, "", UiSortKey::Price, false, /*pinLockedToTop=*/true);
    CHECK(sorted.size() == 4);
    CHECK(sorted[0].itemId == 20 && !sorted[0].isSessionIncoming && sorted[0].locked);
    CHECK(sorted[1].itemId == 50 && !sorted[1].isSessionIncoming && sorted[1].quantity == 5 && sorted[1].unitPrice == 20);
    CHECK(sorted[2].itemId == 50 && sorted[2].isSessionIncoming && sorted[2].quantity == 3 && sorted[2].unitPrice == 45);
    CHECK(sorted[3].itemId == 10 && sorted[3].isSessionIncoming && sorted[3].quantity == 1 && sorted[3].unitPrice == 620);

    // Returning the remaining 3 apples eliminates the incoming apple row completely
    incoming.recordTransfer(true, appleKey, 3);
    CHECK(incoming.getEntry(true, appleKey).qty == 0);
    // Returning 1 more apple (player's original stock) makes it incoming on the LEFT pane
    incoming.recordTransfer(true, appleKey, 1);
    CHECK(incoming.getEntry(false, appleKey).qty == 1);

    // Full-incoming row override, inc.qty > row.quantity clamp, invalid row skip, imod sanitize, baseName fallback
    {
        SessionIncomingTracker incEdge;
        const uint64_t kFull = (static_cast<uint64_t>(77) << 32) | MakeFlags(0, 0);
        incEdge.addToPane(false, kFull, 99);
        std::vector<RawVisualInputEntry> edgeRaw = {
            {0, -1, 0,                  1, kItemTypeOneHanded, 0, 10, -1,  1.0f, false, 0, "Invalid", "", 1.0f},
            {1, 77, MakeFlags(0, 0),    0, kItemTypeOneHanded, 0, 10, -1,  1.0f, false, 0, "ZeroQty", "", 1.0f},
            {2, 77, MakeFlags(0, 0),    2, kItemTypeOneHanded, 0, 10, 250, 1.0f, false, 0, "Blade",   "", 1.0f},
            {3, 78, MakeFlags(99, 0),   1, kItemTypeOneHanded, 0, 20, -1,  1.0f, false, 0, "BadMod",  "", 1.0f},
        };
        const auto edgeRows = BuildVisualRows(edgeRaw, nullptr, &incEdge, false);
        CHECK(edgeRows.size() == 2);
        CHECK(edgeRows[0].itemId == 77 && edgeRows[0].isSessionIncoming && edgeRows[0].quantity == 2 && edgeRows[0].unitPrice == 250);
        CHECK(edgeRows[0].baseName == "Blade");
        CHECK(edgeRows[1].itemId == 78 && edgeRows[1].imod == 0);
    }

    // Locked incoming row must remain docked at the bottom even with pinLockedToTop=true
    {
        SessionIncomingTracker incLock;
        const uint64_t kLockedInc = (static_cast<uint64_t>(90) << 32) | MakeFlags(0, 0);
        incLock.addToPane(true, kLockedInc, 1);
        ItemLockSet lockSet;
        lockSet.setLocked(90, 0, true);
        std::vector<RawVisualInputEntry> rawMix = {
            {0, 90, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 500, -1, 1.0f, false, 0, "Alpha", "Alpha", 1.0f},
            {1, 91, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 100, -1, 1.0f, false, 0, "Zeta",  "Zeta",  1.0f},
        };
        const auto builtMix = BuildVisualRows(rawMix, &lockSet, &incLock, true);
        const auto sortedMix = FilterAndSortRows(builtMix, UiCategory::All, "", UiSortKey::Name, true, true);
        CHECK(sortedMix.size() == 2);
        CHECK(sortedMix[0].itemId == 91 && !sortedMix[0].isSessionIncoming);
        CHECK(sortedMix[1].itemId == 90 && sortedMix[1].isSessionIncoming && sortedMix[1].locked);

        // Type-sort tie-break: same category & itemType puts higher unitPrice first under ascending
        const auto byTypeAsc = FilterAndSortRows(builtMix, UiCategory::All, "", UiSortKey::Type, true, false);
        CHECK(byTypeAsc[0].itemId == 91); // normal before incoming
        std::vector<RawVisualInputEntry> rawSameType = {
            {0, 92, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 100, -1, 1.0f, false, 0, "Cheap", "Cheap", 1.0f},
            {1, 93, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 800, -1, 1.0f, false, 0, "Rich",  "Rich",  1.0f},
        };
        const auto sameType = FilterAndSortRows(BuildVisualRows(rawSameType, nullptr), UiCategory::All, "", UiSortKey::Type, true);
        CHECK(sameType[0].itemId == 93 && sameType[1].itemId == 92);
        const auto sameTypeDesc = FilterAndSortRows(BuildVisualRows(rawSameType, nullptr), UiCategory::All, "", UiSortKey::Type, false);
        CHECK(sameTypeDesc[0].itemId == 92 && sameTypeDesc[1].itemId == 93);
    }

    // Companion switch callback policy contract (Spec 2.5):
    // cf_ fail or reg0 == 0 -> Hidden; reg0 == -1 -> Restricted; positive -> Allowed
    CHECK(ResolveCompanionSwitchPolicy(false, 1)  == CompanionSwitchPolicy::Hidden);
    CHECK(ResolveCompanionSwitchPolicy(false, -1) == CompanionSwitchPolicy::Hidden);
    CHECK(ResolveCompanionSwitchPolicy(true,  0)  == CompanionSwitchPolicy::Hidden);
    CHECK(ResolveCompanionSwitchPolicy(true, -1)  == CompanionSwitchPolicy::Restricted);
    CHECK(ResolveCompanionSwitchPolicy(true,  1)  == CompanionSwitchPolicy::Allowed);

    ++g_passed;
    return 0;
}

int TestPaneScrollMetricsWithIncomingDividerAndDrawer() {
    constexpr int32_t kViewport = 8;
    constexpr float kListH      = 0.544f;
    constexpr float kRowStep    = 0.0680f;
    constexpr float kRowH       = 0.0660f;
    constexpr float kIncGap     = 0.016f;
    constexpr float kDrawerH    = 0.044f;

    auto makeRows = [](int32_t normalCount, int32_t incomingCount) {
        std::vector<VisualItemRow> rows;
        for (int32_t i = 0; i < normalCount; ++i) {
            VisualItemRow r{};
            r.itemId = 100 + i;
            r.exactKey64 = static_cast<uint64_t>(r.itemId) << 32;
            r.isSessionIncoming = false;
            rows.push_back(r);
        }
        for (int32_t i = 0; i < incomingCount; ++i) {
            VisualItemRow r{};
            r.itemId = 200 + i;
            r.exactKey64 = static_cast<uint64_t>(r.itemId) << 32;
            r.isSessionIncoming = true;
            r.incomingOrder = i + 1;
            rows.push_back(r);
        }
        return rows;
    };

    // 1. 8 normal rows fit exactly without overflow
    {
        const auto rows = makeRows(8, 0);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 0 && !m.hasOverflow);
    }

    // 2. 7 normal + 1 incoming (8 total): divider gap pushes 8th row past bottom -> maxTop == 1, hasOverflow == true
    {
        const auto rows = makeRows(7, 1);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 1 && m.hasOverflow && m.visibleForBar == 7);
    }

    // 3. 6 normal + 1 incoming (7 total): fits with divider -> maxTop == 0, no overflow
    {
        const auto rows = makeRows(6, 1);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 0 && !m.hasOverflow);
    }

    // 4. 0 normal + 8 incoming (8 total): no divider -> fits without overflow
    {
        const auto rows = makeRows(0, 8);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 0 && !m.hasOverflow);
    }

    // 5. 7 normal + 2 incoming (9 total): topIdx=1 still has 8 rows + divider (overflows), so maxTop == 2
    {
        const auto rows = makeRows(7, 2);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 2 && m.hasOverflow && m.visibleForBar == 7);
    }

    // 6. 1 normal + 8 incoming (9 total): topIdx=1 starts directly on incoming row (no top divider) -> maxTop == 1
    {
        const auto rows = makeRows(1, 8);
        const auto m = ComputePaneScrollMetrics(rows, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 1 && m.hasOverflow && m.visibleForBar == 8);
    }

    // 7. 8 normal rows with inline batch drawer open on the 8th row -> requires scrolling by 1
    {
        const auto rows = makeRows(8, 0);
        const auto m = ComputePaneScrollMetrics(rows, true, rows[7].exactKey64, false,
                                                kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(m.maxTop == 1 && m.hasOverflow && m.visibleForBar == 7);
    }

    // 8. Empty list, zero viewport, and oversized drawer fallback
    {
        const std::vector<VisualItemRow> empty;
        const auto mEmpty = ComputePaneScrollMetrics(empty, false, 0, false, kViewport, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(mEmpty.maxTop == 0 && !mEmpty.hasOverflow && mEmpty.visibleForBar == kViewport);

        const auto rows = makeRows(3, 0);
        const auto mZeroVp = ComputePaneScrollMetrics(rows, false, 0, false, 0, kListH, kRowStep, kRowH, kIncGap, kDrawerH);
        CHECK(mZeroVp.maxTop == 0 && !mZeroVp.hasOverflow && mZeroVp.visibleForBar == 1);

        const auto mHugeDrawer = ComputePaneScrollMetrics(rows, true, rows[2].exactKey64, false,
                                                          kViewport, 0.050f, kRowStep, kRowH, kIncGap, 0.100f);
        CHECK(mHugeDrawer.maxTop == 2 && mHugeDrawer.hasOverflow && mHugeDrawer.visibleForBar == 1);
    }

    ++g_passed;
    return 0;
}

int TestCategoryAndEquipSlotClassification() {
    CHECK(ClassifyItemCategory(kItemTypeOneHanded) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeTwoHanded) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypePolearm) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeArrows) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeBolts) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeShield) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeBow) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeCrossbow) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeThrown) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypePistol) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeMusket) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeBullets) == UiCategory::Weapons);
    CHECK(ClassifyItemCategory(kItemTypeHeadArmor) == UiCategory::Armor);
    CHECK(ClassifyItemCategory(kItemTypeBodyArmor) == UiCategory::Armor);
    CHECK(ClassifyItemCategory(kItemTypeFootArmor) == UiCategory::Armor);
    CHECK(ClassifyItemCategory(kItemTypeHandArmor) == UiCategory::Armor);
    CHECK(ClassifyItemCategory(kItemTypeHorse) == UiCategory::Mounts);
    CHECK(ClassifyItemCategory(kItemTypeGoods) == UiCategory::Misc);
    CHECK(ClassifyItemCategory(kItemTypeBook) == UiCategory::Misc);
    CHECK(ClassifyItemCategory(kItemTypeAnimal) == UiCategory::Misc);

    CHECK(GetDefaultEquipSlotForItemType(kItemTypeShield) == 0);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypePistol) == 0);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeMusket) == 0);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeBullets) == 0);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeThrown) == 0);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeHeadArmor) == 4);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeBodyArmor) == 5);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeFootArmor) == 6);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeHandArmor) == 7);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeHorse) == 8);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeGoods) == -1);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeBook) == -1);
    CHECK(GetDefaultEquipSlotForItemType(kItemTypeAnimal) == -1);

    ++g_passed;
    return 0;
}

int TestWheelNotchNormalization() {
    int32_t accum = 0;

    // 1. Standard 120 WHEEL_DELTA -> 3 rows/notch on main list, 2 rows/notch on dropdown
    CHECK(ConsumeWheelNotches(accum, 120, 3) == 3 && accum == 0);
    CHECK(ConsumeWheelNotches(accum, -120, 3) == -3 && accum == 0);
    CHECK(ConsumeWheelNotches(accum, 240, 2) == 4 && accum == 0);

    // 2. High-res touchpad / fractional deltas accumulate across frames
    CHECK(ConsumeWheelNotches(accum, 40, 3) == 0 && accum == 40);
    CHECK(ConsumeWheelNotches(accum, 40, 3) == 0 && accum == 80);
    CHECK(ConsumeWheelNotches(accum, 60, 3) == 3 && accum == 20);

    // 3. Reversing direction clears stale remainder immediately
    CHECK(ConsumeWheelNotches(accum, -60, 3) == 0 && accum == -60);
    CHECK(ConsumeWheelNotches(accum, -60, 3) == -3 && accum == 0);

    // 4. Zero delta or invalid step is a no-op
    accum = 50;
    CHECK(ConsumeWheelNotches(accum, 0, 3) == 0 && accum == 50);

    ++g_passed;
    return 0;
}

int TestFittedFontHeightInvariant() {
    // Fits within maxWidth -> exact baseFontH (zero drift)
    CHECK(std::fabs(ComputeFittedFontHeight(0.040f, 0.054f, 0.0155f, 0.68f) - 0.0155f) < 1e-6f);
    CHECK(std::fabs(ComputeFittedFontHeight(0.054f, 0.054f, 0.0155f, 0.68f) - 0.0155f) < 1e-6f);

    // Moderate overflow -> proportional shrink strictly inside (minScale, 1.0)
    const float shrunk = ComputeFittedFontHeight(0.0675f, 0.054f, 0.0155f, 0.68f);
    CHECK(std::fabs(shrunk - 0.0155f * 0.80f) < 1e-5f);

    // Extreme overflow -> clamps at minScale floor
    const float floored = ComputeFittedFontHeight(0.200f, 0.054f, 0.0155f, 0.68f);
    CHECK(std::fabs(floored - 0.0155f * 0.68f) < 1e-6f);

    // Degenerate zero inputs -> safe baseFontH
    CHECK(std::fabs(ComputeFittedFontHeight(0.0f, 0.054f, 0.0155f, 0.68f) - 0.0155f) < 1e-6f);
    CHECK(std::fabs(ComputeFittedFontHeight(0.050f, 0.0f, 0.0155f, 0.68f) - 0.0155f) < 1e-6f);

    ++g_passed;
    return 0;
}

int TestDrawerWheelStepAndReturnOffsetInvariants() {
    // 1. Batch drawer wheel step (+/-1 normal, +/-10 Shift) clamped to [1, maxQty]
    int32_t accum = 0;
    int32_t curQty = 5;
    const int32_t maxQty = 20;
    curQty = ClampDrawerQuantity(curQty + ConsumeWheelNotches(accum, 120, 1), maxQty);
    CHECK(curQty == 6);
    curQty = ClampDrawerQuantity(curQty + ConsumeWheelNotches(accum, 120, 10), maxQty);
    CHECK(curQty == 16);
    curQty = ClampDrawerQuantity(curQty + ConsumeWheelNotches(accum, 120, 10), maxQty);
    CHECK(curQty == 20);
    curQty = ClampDrawerQuantity(curQty + ConsumeWheelNotches(accum, -120, 10), maxQty);
    CHECK(curQty == 10);
    curQty = ClampDrawerQuantity(curQty + ConsumeWheelNotches(accum, -240, 10), maxQty);
    CHECK(curQty == 1);

    // 2. Direct-buy-to-equip followed by unequip-back-to-merchant offsets bought stack (freshUnits == 0)
    TradeSessionLedger ledger;
    const uint64_t swordKey = (static_cast<uint64_t>(77U) << 32) | 0U;
    const TradeStepPlan buyPlan = ledger.recordBuy(swordKey, 77, 0, kItemTypeOneHanded, 1, 500, false, 0);
    CHECK(buyPlan.freshUnits == 1 && buyPlan.returnUnits == 0 && ledger.totalCost() == -500);
    const TradeStepPlan retPlan = ledger.recordSell(swordKey, 77, 0, kItemTypeOneHanded, 1, 120, false, 0);
    CHECK(retPlan.returnUnits == 1 && retPlan.freshUnits == 0 && ledger.totalCost() == 0);

    // 3. Selling an owned equipped item records freshUnits == 1 (eligible for left-pane incoming highlight)
    const TradeStepPlan sellPlan = ledger.recordSell(swordKey, 77, 0, kItemTypeOneHanded, 1, 120, false, 0);
    CHECK(sellPlan.freshUnits == 1 && sellPlan.returnUnits == 0 && ledger.totalCost() == 120);

    ++g_passed;
    return 0;
}

int TestOrderedSlotModeBuildFilterAndScroll() {
    // 1. BuildVisualRows with orderedSlotMode=true:
    //    - NEVER merges identical (itemId, itemFlags) entries
    //    - Sorts strictly ascending by slotIdx regardless of input order
    //    - Assigns 1-based orderedRank (1, 2, 3, ...) and sourceSlots = { slotIdx }
    //    - Skips SessionIncomingTracker splitting completely
    SessionIncomingTracker incoming;
    const uint64_t swordKey = (static_cast<uint64_t>(10) << 32) | MakeFlags(0, 0);
    incoming.addToPane(false, swordKey, 1);

    ItemLockSet locks;
    locks.setLocked(20, 0, true);

    std::vector<RawVisualInputEntry> raw = {
        {5, 10, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 300, -1, 1.5f, false, 0, "Sword B", "Sword B", 1.0f},
        {2, 20, MakeFlags(0, 0), 1, kItemTypeHeadArmor, 0, 100, -1, 2.0f, false, 0, "Helm",    "Helm",    1.0f},
        {0, 10, MakeFlags(0, 0), 1, kItemTypeOneHanded, 0, 300, -1, 1.5f, false, 0, "Sword A", "Sword A", 1.0f},
        {9, 50, MakeFlags(0, 0), 3, kItemTypeGoods,     kItpFood | kItpConsumable, 20, -1, 1.0f, true, 50, "Grain", "Grain", 1.0f},
    };

    const auto built = BuildVisualRows(raw, &locks, &incoming, /*isRightPane=*/false, /*orderedSlotMode=*/true);
    CHECK(built.size() == 4);
    CHECK(built[0].sourceSlots.size() == 1 && built[0].sourceSlots[0] == 0 && built[0].orderedRank == 1 && built[0].itemId == 10 && !built[0].isSessionIncoming);
    CHECK(built[1].sourceSlots.size() == 1 && built[1].sourceSlots[0] == 2 && built[1].orderedRank == 2 && built[1].itemId == 20 && built[1].locked);
    CHECK(built[2].sourceSlots.size() == 1 && built[2].sourceSlots[0] == 5 && built[2].orderedRank == 3 && built[2].itemId == 10 && !built[2].isSessionIncoming);
    CHECK(built[3].sourceSlots.size() == 1 && built[3].sourceSlots[0] == 9 && built[3].orderedRank == 4 && built[3].itemId == 50 && built[3].quantity == 3);

    // 2. FilterAndSortRows with orderedSlotMode=true:
    //    - Strictly ignores all SortKeys, ascending/descending, locked pinning, and session-incoming docking
    const UiSortKey allKeys[] = { UiSortKey::Type, UiSortKey::Price, UiSortKey::Quantity, UiSortKey::Weight, UiSortKey::Name };
    for (UiSortKey key : allKeys) {
        for (bool asc : {true, false}) {
            const auto res = FilterAndSortRows(built, UiCategory::All, "", key, asc, /*pinLockedToTop=*/true, /*orderedSlotMode=*/true);
            CHECK(res.size() == 4);
            CHECK(res[0].sourceSlots[0] == 0 && res[0].orderedRank == 1);
            CHECK(res[1].sourceSlots[0] == 2 && res[1].orderedRank == 2);
            CHECK(res[2].sourceSlots[0] == 5 && res[2].orderedRank == 3);
            CHECK(res[3].sourceSlots[0] == 9 && res[3].orderedRank == 4);
        }
    }

    // 3. Category & search filtering preserves true orderedRank (#1, #3)
    const auto weaponsOnly = FilterAndSortRows(built, UiCategory::Weapons, "", UiSortKey::Price, false, false, true);
    CHECK(weaponsOnly.size() == 2);
    CHECK(weaponsOnly[0].sourceSlots[0] == 0 && weaponsOnly[0].orderedRank == 1);
    CHECK(weaponsOnly[1].sourceSlots[0] == 5 && weaponsOnly[1].orderedRank == 3);

    const auto searchB = FilterAndSortRows(built, UiCategory::All, "sword b", UiSortKey::Name, true, false, true);
    CHECK(searchB.size() == 1);
    CHECK(searchB[0].sourceSlots[0] == 5 && searchB[0].orderedRank == 3);

    // 4. ComputePaneScrollMetrics with explicit drawerSlotIdx distinguishes duplicate exactKey64 rows
    std::vector<VisualItemRow> dupRows;
    for (int32_t i = 0; i < 8; ++i) {
        VisualItemRow r{};
        r.itemId = 10;
        r.exactKey64 = swordKey;
        r.orderedRank = i + 1;
        r.sourceSlots.push_back(i);
        dupRows.push_back(r);
    }
    const auto mSlot7 = ComputePaneScrollMetrics(dupRows, true, swordKey, false,
                                                 8, 0.544f, 0.0680f, 0.0660f, 0.016f, 0.044f, /*drawerSlotIdx=*/7);
    CHECK(mSlot7.maxTop == 1 && mSlot7.hasOverflow);
    const auto mSlot0 = ComputePaneScrollMetrics(dupRows, true, swordKey, false,
                                                 8, 0.544f, 0.0680f, 0.0660f, 0.016f, 0.044f, /*drawerSlotIdx=*/0);
    CHECK(mSlot0.maxTop == 1 && mSlot0.hasOverflow);

    // Matching slotIdx with a DIFFERENT exactKey64 must NOT match as drawer owner
    const uint64_t wrongKey = (static_cast<uint64_t>(999) << 32) | MakeFlags(0, 0);
    const auto mWrongKey = ComputePaneScrollMetrics(dupRows, true, wrongKey, false,
                                                    8, 0.544f, 0.0680f, 0.0660f, 0.016f, 0.044f, /*drawerSlotIdx=*/7);
    CHECK(mWrongKey.maxTop == 0 && !mWrongKey.hasOverflow);

    // 5. ResolveOrderedListDropTarget: viewport bounds, zero inter-row gap, direction & tail no-op
    constexpr float kVX = 0.016f;
    constexpr float kVW = 0.314f;
    constexpr float kTop = 0.619f;
    constexpr float kBot = 0.049f;
    constexpr float kStep = 0.07125f;
    constexpr float kH = 0.0694f;
    const std::vector<OrderedDropRowBand> bands = {
        {0, kTop - 1.0f * kStep + 0.001f, kH},
        {2, kTop - 2.0f * kStep + 0.001f, kH},
        {5, kTop - 3.0f * kStep + 0.001f, kH},
    };
    const float midX = kVX + kVW * 0.5f;

    // Header / search / tabs above viewport and footer below viewport -> rejected
    const auto above = ResolveOrderedListDropTarget(midX, kTop + 0.010f, kVX, kVW, kBot, kTop, bands, true, 0, 5);
    CHECK(!above.inViewport && !above.showBar);
    const auto below = ResolveOrderedListDropTarget(midX, kBot - 0.010f, kVX, kVW, kBot, kTop, bands, true, 0, 5);
    CHECK(!below.inViewport && !below.showBar);
    const auto outsideLeft = ResolveOrderedListDropTarget(kVX - 0.005f, bands[0].y + 0.02f, kVX, kVW, kBot, kTop, bands, true, 0, 5);
    CHECK(!outsideLeft.inViewport && !outsideLeft.showBar);

    // Right inside the inter-row gap between row 0 and row 1 -> MUST NOT jump to -1 tail!
    const float gapMidY = 0.5f * (bands[0].y + (bands[1].y + bands[1].h));
    const auto inGap = ResolveOrderedListDropTarget(midX, gapMidY, kVX, kVW, kBot, kTop, bands, true, 5, 5);
    CHECK(inGap.inViewport && inGap.targetSlotIdx == 0 && inGap.showBar);
    // Slightly below gap midpoint -> cleanly selects row 1 (slot 2)
    const auto justBelowGap = ResolveOrderedListDropTarget(midX, gapMidY - 0.0002f, kVX, kVW, kBot, kTop, bands, true, 5, 5);
    CHECK(justBelowGap.inViewport && justBelowGap.targetSlotIdx == 2 && justBelowGap.showBar);

    // Same-pane drag onto self -> showBar=false
    const auto onSelf = ResolveOrderedListDropTarget(midX, bands[1].y + 0.03f, kVX, kVW, kBot, kTop, bands, true, 2, 5);
    CHECK(onSelf.inViewport && onSelf.targetSlotIdx == 2 && !onSelf.showBar);

    // Same-pane downward vs upward bar placement
    const auto down = ResolveOrderedListDropTarget(midX, bands[2].y + 0.03f, kVX, kVW, kBot, kTop, bands, true, 0, 5);
    CHECK(down.inViewport && down.targetSlotIdx == 5 && down.showBar && std::fabs(down.barY - bands[2].y) < 1e-5f);
    const auto up = ResolveOrderedListDropTarget(midX, bands[0].y + 0.03f, kVX, kVW, kBot, kTop, bands, true, 5, 5);
    CHECK(up.inViewport && up.targetSlotIdx == 0 && up.showBar && std::fabs(up.barY - (bands[0].y + bands[0].h)) < 1e-5f);

    // Tail empty area below last row: no-op when dragging last item, valid when dragging earlier item
    const float tailY = bands[2].y - 0.05f;
    const auto tailNoOp = ResolveOrderedListDropTarget(midX, tailY, kVX, kVW, kBot, kTop, bands, true, 5, 5);
    CHECK(tailNoOp.inViewport && tailNoOp.targetSlotIdx == -1 && !tailNoOp.showBar);
    const auto tailMove = ResolveOrderedListDropTarget(midX, tailY, kVX, kVW, kBot, kTop, bands, true, 0, 5);
    CHECK(tailMove.inViewport && tailMove.targetSlotIdx == -1 && tailMove.showBar && std::fabs(tailMove.barY - bands[2].y) < 1e-5f);

    // Empty list: cross-pane shows bar, same-pane hides bar
    const std::vector<OrderedDropRowBand> emptyBands;
    const auto emptyCross = ResolveOrderedListDropTarget(midX, kTop - 0.1f, kVX, kVW, kBot, kTop, emptyBands, false, -1, -1);
    CHECK(emptyCross.inViewport && emptyCross.targetSlotIdx == -1 && emptyCross.showBar);
    const auto emptySame = ResolveOrderedListDropTarget(midX, kTop - 0.1f, kVX, kVW, kBot, kTop, emptyBands, true, 0, -1);
    CHECK(emptySame.inViewport && emptySame.targetSlotIdx == -1 && !emptySame.showBar);

    ++g_passed;
    return 0;
}

int TestUnitConsumableTooltipRewriting() {
    std::string out;
    // EN / CNS / FR buying & selling price rewrites
    CHECK(RewriteLocSingleNumberLine("Buying price: 50", "Buying price: %d", "1", out));
    CHECK(out == "Buying price: 1");
    CHECK(RewriteLocSingleNumberLine("Sell price: 240", "Sell price: %d", "5", out));
    CHECK(out == "Sell price: 5");
    CHECK(RewriteLocSingleNumberLine("购 买 价 格 ： 50", "购 买 价 格 ： %d", "1", out));
    CHECK(out == "购 买 价 格 ： 1");
    CHECK(RewriteLocSingleNumberLine("Prix d'achat : 120", "Prix d'achat : %d", "2", out));
    CHECK(out == "Prix d'achat : 2");

    // Non-numeric text (e.g. Buying price: Free) must NOT be rewritten
    CHECK(!RewriteLocSingleNumberLine("Buying price: Free", "Buying price: %d", "1", out));
    CHECK(!RewriteLocSingleNumberLine("Return price: 1", "Buying price: %d", "2", out));

    // Weight rewrite preserves localized template suffix (including CNS trailing space)
    CHECK(RewriteLocSingleNumberLine("Weight: 30.0", "Weight: %2.1f", FormatUnitConsumableWeight(0.6f), out));
    CHECK(out == "Weight: 0.6");
    CHECK(RewriteLocSingleNumberLine("重 量 ： 30.0 ", "重 量 ： %2.1f ", FormatUnitConsumableWeight(0.6f), out));
    CHECK(out == "重 量 ： 0.6 ");
    CHECK(RewriteLocSingleNumberLine("Weight: 1.0", "Weight: %2.1f", FormatUnitConsumableWeight(0.02f), out));
    CHECK(out == "Weight: 0.02");
    CHECK(FormatUnitConsumableWeight(0.001f) == "0.01");

    ++g_passed;
    return 0;
}

int TestResolveChestDisplayTitle() {
    const std::string fallback = "箱 子";
    CHECK(ResolveChestDisplayTitle("", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("   \t ", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("{!}", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("{!}household possessions", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("{!}Town 1 Seneschal", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("  {!}Bonus Chest", fallback) == fallback);
    CHECK(ResolveChestDisplayTitle("领 主 管 家 莱 斯 · 布 拉 尼 加", fallback) == "领 主 管 家 莱 斯 · 布 拉 尼 加");
    CHECK(ResolveChestDisplayTitle("Storage Chest", fallback) == "Storage Chest");
    CHECK(ResolveChestDisplayTitle("{! Custom", fallback) == "{! Custom");

    ++g_passed;
    return 0;
}

int TestWeightSortStrictWeakOrdering() {
    // Close fractional weights within 1e-4f must still preserve strict weak ordering
    // (transitivity) even when itemIds decrease, and NaN/Inf weights must not cause UB.
    const float kNaN = std::numeric_limits<float>::quiet_NaN();
    const float kInf = std::numeric_limits<float>::infinity();
    std::vector<RawVisualInputEntry> raw = {
        {0, 3, 0, 1, kItemTypeGoods, 0, 10, -1, 1.00000f, false, 0, "A", "A", 1.0f},
        {1, 2, 0, 1, kItemTypeGoods, 0, 10, -1, 1.00008f, false, 0, "B", "B", 1.0f},
        {2, 1, 0, 1, kItemTypeGoods, 0, 10, -1, 1.00016f, false, 0, "C", "C", 1.0f},
        {3, 4, 0, 1, kItemTypeGoods, 0, 10, -1, kNaN,     false, 0, "D", "D", 1.0f},
        {4, 5, 0, 1, kItemTypeGoods, 0, 10, -1, kInf,     false, 0, "E", "E", 1.0f},
    };
    const auto rows = BuildVisualRows(raw, nullptr);
    const auto asc = FilterAndSortRows(rows, UiCategory::All, "", UiSortKey::Weight, true);
    CHECK(asc.size() == 5);
    CHECK(asc[0].itemId == 4); // NaN quantized to LLONG_MIN
    CHECK(asc[1].itemId == 3); // 1.00000 -> 10000
    CHECK(asc[2].itemId == 2); // 1.00008 -> 10001
    CHECK(asc[3].itemId == 1); // 1.00016 -> 10002
    CHECK(asc[4].itemId == 5); // +Inf -> LLONG_MAX

    const auto desc = FilterAndSortRows(rows, UiCategory::All, "", UiSortKey::Weight, false);
    CHECK(desc.size() == 5);
    CHECK(desc[0].itemId == 5);
    CHECK(desc[1].itemId == 1);
    CHECK(desc[2].itemId == 2);
    CHECK(desc[3].itemId == 3);
    CHECK(desc[4].itemId == 4);

    ++g_passed;
    return 0;
}

} // namespace

int main() {
    if (TestVisual64BitMerging() != 0) return 1;
    if (TestFiveCategoryMiscSubOrderAndSorting() != 0) return 1;
    if (TestBidirectionalSpaceStrippingSearch() != 0) return 1;
    if (TestLockPersistenceAndBatchSkip() != 0) return 1;
    if (TestLifoLedgerAntiArbitrageAndSlotUndo() != 0) return 1;
    if (TestImprovedTachengComparison() != 0) return 1;
    if (TestBaseNameModifierTierAndConsumableCharges() != 0) return 1;
    if (TestBidirectionalCapacityClamping() != 0) return 1;
    if (TestFormatExactListPrice() != 0) return 1;
    if (TestSessionIncomingSplitLockPinningAndCategoryCounts() != 0) return 1;
    if (TestPaneScrollMetricsWithIncomingDividerAndDrawer() != 0) return 1;
    if (TestWheelNotchNormalization() != 0) return 1;
    if (TestFittedFontHeightInvariant() != 0) return 1;
    if (TestDrawerWheelStepAndReturnOffsetInvariants() != 0) return 1;
    if (TestCategoryAndEquipSlotClassification() != 0) return 1;
    if (TestFormatLocTemplate() != 0) return 1;
    if (TestOrderedSlotModeBuildFilterAndScroll() != 0) return 1;
    if (TestUnitConsumableTooltipRewriting() != 0) return 1;
    if (TestResolveChestDisplayTitle() != 0) return 1;
    if (TestWeightSortStrictWeakOrdering() != 0) return 1;

    std::printf("[test_ui_session] All %d UI session model test suites PASSED!\n", g_passed);
    return 0;
}
