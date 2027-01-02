#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

#include "core/config.hpp"
#include "core/csv_table.hpp"
#include "core/inv_core_logic.hpp"
#include "core/rva.hpp"
#include "core/x64_decode.hpp"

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

// Mock item catalog covering every category from Spec 3.2
ItemMeta MockMeta(int32_t itemId, uint32_t itemFlags) {
    const uint8_t imod = static_cast<uint8_t>((itemFlags >> 24) & 0xFFU);
    ItemMeta m{};
    switch (itemId) {
        case 10: // Longsword (melee)
            m.itemType = kItemTypeOneHanded;
            m.properties = kItemTypeOneHanded | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 0;
            m.value = (imod == 26) ? 600 : 300;
            m.weight = 1.5f;
            break;
        case 20: // Heater Shield (type 7, non-zero maxHP!)
            m.itemType = kItemTypeShield;
            m.properties = kItemTypeShield | kItpMerchandise;
            m.maxHitPoints = (imod == 18 /*reinforced*/) ? 440 : 360;
            m.maxAmmo = 0;
            m.value = 400;
            m.weight = 3.5f;
            break;
        case 30: // Warhorse (type 1, non-zero maxHP!)
            m.itemType = kItemTypeHorse;
            m.properties = kItemTypeHorse | kItpMerchandise;
            m.maxHitPoints = (imod == kImodLame) ? 130 : 165;
            m.maxAmmo = 0;
            m.value = (imod == kImodLame) ? 300 : 1200;
            m.weight = 0.0f;
            break;
        case 35: // Animal (type 19, non-zero maxHP!)
            m.itemType = kItemTypeAnimal;
            m.properties = kItemTypeAnimal;
            m.maxHitPoints = 100;
            m.maxAmmo = 0;
            m.value = 100;
            m.weight = 0.0f;
            break;
        case 40: // Bodkin Arrows (type 5, providesAmmo, NOT consumable)
            m.itemType = kItemTypeArrows;
            m.properties = kItemTypeArrows | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = (imod == 42 /*large bag*/) ? 37 : 34;
            m.value = 350;
            m.weight = 3.0f;
            break;
        case 45: // Siege Crossbow (type 9, isOrChargesAmmo)
            m.itemType = kItemTypeCrossbow;
            m.properties = kItemTypeCrossbow | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 1;
            m.value = 650;
            m.weight = 3.7f;
            break;
        case 46: // Steel Bolts (type 6, providesAmmo)
            m.itemType = kItemTypeBolts;
            m.properties = kItemTypeBolts | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 29;
            m.value = 320;
            m.weight = 2.5f;
            break;
        case 47: // Javelins (type 10, providesAmmo)
            m.itemType = kItemTypeThrown;
            m.properties = kItemTypeThrown | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 5;
            m.value = 280;
            m.weight = 4.0f;
            break;
        case 48: // Flintlock Pistol (type 16, isOrChargesAmmo)
            m.itemType = kItemTypePistol;
            m.properties = kItemTypePistol | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 1;
            m.value = 900;
            m.weight = 1.5f;
            break;
        case 49: // Cartridges (type 18, providesAmmo)
            m.itemType = kItemTypeBullets;
            m.properties = kItemTypeBullets | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 50;
            m.value = 200;
            m.weight = 2.0f;
            break;
        case 41: // Special Arrows with kItpNoPlayerRefill (bit 34)
            m.itemType = kItemTypeArrows;
            m.properties = kItemTypeArrows | kItpNoPlayerRefill;
            m.maxHitPoints = 0;
            m.maxAmmo = 30;
            m.value = 500;
            m.weight = 3.0f;
            break;
        case 50: // Grain (type 11 goods + itp_consumable, M = 50)
            m.itemType = kItemTypeGoods;
            m.properties = kItemTypeGoods | kItpConsumable | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 50;
            m.value = 30;
            m.weight = 30.0f;
            break;
        case 51: // Baggage Train (type 11 goods + itp_consumable, M = 250)
            m.itemType = kItemTypeGoods;
            m.properties = kItemTypeGoods | kItpConsumable | kItpFood;
            m.maxHitPoints = 0;
            m.maxAmmo = 250;
            m.value = 500;
            m.weight = 50.0f;
            break;
        case 60: // Velvet (non-consumable trade goods)
            m.itemType = kItemTypeGoods;
            m.properties = kItemTypeGoods | kItpMerchandise;
            m.maxHitPoints = 0;
            m.maxAmmo = 0;
            m.value = 900;
            m.weight = 10.0f;
            break;
        case 70: // Quest Boss Trophy (itp_always_loot)
            m.itemType = kItemTypeOneHanded;
            m.properties = kItemTypeOneHanded | kItpAlwaysLoot;
            m.maxHitPoints = 0;
            m.maxAmmo = 0;
            m.value = 5000;
            m.weight = 2.0f;
            break;
        case 71: // Unique Quest Relic (itp_unique | itp_always_loot -> still looted in Loop 1!)
            m.itemType = kItemTypeHeadArmor;
            m.properties = kItemTypeHeadArmor | kItpUnique | kItpAlwaysLoot;
            m.maxHitPoints = 0;
            m.maxAmmo = 0;
            m.value = 8000;
            m.weight = 2.5f;
            break;
        case 72: // Unique Unlootable Sword (itp_unique only -> NEVER looted)
            m.itemType = kItemTypeOneHanded;
            m.properties = kItemTypeOneHanded | kItpUnique;
            m.maxHitPoints = 0;
            m.maxAmmo = 0;
            m.value = 100;
            m.weight = 1.5f;
            break;
        case 73: // Always-Loot Ration (itp_consumable | itp_always_loot, M = 50)
            m.itemType = kItemTypeGoods;
            m.properties = kItemTypeGoods | kItpConsumable | kItpAlwaysLoot;
            m.maxHitPoints = 0;
            m.maxAmmo = 50;
            m.value = 40;
            m.weight = 10.0f;
            break;
        default:
            break;
    }
    return m;
}

uint32_t MakeFlags(uint8_t imod, uint32_t low24) {
    return (static_cast<uint32_t>(imod) << 24) | (low24 & 0x00FFFFFFU);
}

int TestConfigResolutionAndCoupling() {
    // 1) Defaults all 0 (including enable_log = 0)
    {
        InvConfig cfg = ResolveConfig({}, {});
        CHECK(!cfg.enable_log);
        CHECK(!cfg.use_list_inventory);
        CHECK(!cfg.use_dynamic_inventory);
        CHECK(!cfg.stack_consumables_by_unit);
        CHECK(!cfg.can_stash_horses);
        CHECK(cfg.disable_inventory_speed_penalty == 0);
    }

    // 2) Priority & scope isolation: <game_dir>/wse2_inv.ini (GlobalRoot) < <Module>/wse2_inv.ini (Module)
    {
        const char* rootText =
            "\xEF\xBB\xBF"
            "enable_log = 1\n"
            "use_list_inventory = 1\n"
            "can_stash_horses = 1\n"
            // Module-only keys MUST be ignored in GlobalRoot scope
            "use_dynamic_inventory = 1\n"
            "stack_consumables_by_unit = 1\n"
            "disable_inventory_speed_penalty = 2\n"
            "root_custom_key = 999\n";

        ConfigLayer rootLayer{};
        ParseConfigText(rootText, std::strlen(rootText), rootLayer, ConfigScope::GlobalRoot);
        CHECK(rootLayer.has_enable_log && rootLayer.enable_log);
        CHECK(rootLayer.has_use_list_inventory && rootLayer.use_list_inventory);
        CHECK(rootLayer.has_can_stash_horses && rootLayer.can_stash_horses);
        CHECK(!rootLayer.has_use_dynamic_inventory);
        CHECK(!rootLayer.has_stack_consumables_by_unit);
        CHECK(!rootLayer.has_disable_inventory_speed_penalty);
        CHECK(rootLayer.customInts.empty());

        // Without <Module>/wse2_inv.ini, only save-safe global keys take effect
        InvConfig rootOnly = ResolveConfig(rootLayer, {});
        CHECK(rootOnly.enable_log == true);
        CHECK(rootOnly.use_list_inventory == true);
        CHECK(rootOnly.can_stash_horses == true);
        CHECK(rootOnly.use_dynamic_inventory == false);
        CHECK(rootOnly.stack_consumables_by_unit == false);
        CHECK(rootOnly.disable_inventory_speed_penalty == 0);
        CHECK(GetConfigInt(rootOnly, "root_custom_key", -1) == -1);

        // Module wse2_inv.ini overrides root and enables module-integration switches
        const char* modText =
            "use_dynamic_inventory = 1\n"
            "stack_consumables_by_unit = 1\n"
            "can_stash_horses = 0\n"
            "disable_inventory_speed_penalty = 2 ; comment\n"
            "mod_custom_key = 42\n";

        ConfigLayer modLayer{};
        ParseConfigText(modText, std::strlen(modText), modLayer, ConfigScope::Module);

        InvConfig cfg = ResolveConfig(rootLayer, modLayer);
        CHECK(cfg.enable_log == true);                     // inherited from root
        CHECK(cfg.use_dynamic_inventory == true);          // enabled by module
        CHECK(cfg.use_list_inventory == true);             // auto-enabled by dynamic=1
        CHECK(cfg.stack_consumables_by_unit == true);      // enabled by module
        CHECK(cfg.can_stash_horses == false);              // overridden by module
        CHECK(cfg.disable_inventory_speed_penalty == 2);   // enabled by module
        CHECK(GetConfigInt(cfg, "mod_custom_key", 0) == 42);
    }

    // 3) Coupling: use_dynamic_inventory == 0 forces stack_consumables_by_unit = 0
    {
        ConfigLayer modLayer{};
        ParseConfigKeyValueLine("use_list_inventory = 1", 22, modLayer, ConfigScope::Module);
        ParseConfigKeyValueLine("use_dynamic_inventory = 0", 25, modLayer, ConfigScope::Module);
        ParseConfigKeyValueLine("stack_consumables_by_unit = 1", 29, modLayer, ConfigScope::Module);
        InvConfig cfg = ResolveConfig({}, modLayer);
        CHECK(cfg.use_list_inventory == true);
        CHECK(cfg.use_dynamic_inventory == false);
        CHECK(cfg.stack_consumables_by_unit == false);
    }

    // 4) Module explicit use_list_inventory = 0 overrides root use_list_inventory = 1 when dynamic = 0
    {
        ConfigLayer rootLayer{}, modLayer{};
        ParseConfigKeyValueLine("use_list_inventory = 1", 22, rootLayer, ConfigScope::GlobalRoot);
        ParseConfigKeyValueLine("use_list_inventory = 0", 22, modLayer, ConfigScope::Module);
        InvConfig cfg = ResolveConfig(rootLayer, modLayer);
        CHECK(cfg.use_list_inventory == false);
    }

    ++g_passed;
    return 0;
}

int TestCanonicalFullAndMergeRules() {
    // Shield (type 7): full has low24 == maxHP (NON-ZERO!), damaged has low24 < maxHP
    const uint32_t shieldFull    = MakeFlags(0, 360);
    const uint32_t shieldDamaged = MakeFlags(0, 180);
    const uint32_t shieldZeroHp  = MakeFlags(0, 0);
    const uint32_t shieldReinf   = MakeFlags(18, 440);

    CHECK(IsCanonicalFull(20, shieldFull, MockMeta(20, shieldFull)));
    CHECK(!IsCanonicalFull(20, shieldDamaged, MockMeta(20, shieldDamaged)));
    CHECK(!IsCanonicalFull(20, shieldZeroHp, MockMeta(20, shieldZeroHp)));
    CHECK(IsCanonicalFull(20, shieldReinf, MockMeta(20, shieldReinf)));
    CHECK(CanMergeInStorage(20, shieldFull, MockMeta(20, shieldFull), false));
    CHECK(!CanMergeInStorage(20, shieldDamaged, MockMeta(20, shieldDamaged), false));
    CHECK(NormalizeFlagsForStorage(20, shieldFull, MockMeta(20, shieldFull), true) == shieldFull);

    // Horse (type 1) & Animal (type 19): full has low24 == maxHP
    const uint32_t horseFull = MakeFlags(0, 165);
    const uint32_t horseLame = MakeFlags(kImodLame, 130);
    const uint32_t animalFull = MakeFlags(0, 100);
    CHECK(IsCanonicalFull(30, horseFull, MockMeta(30, horseFull)));
    CHECK(IsCanonicalFull(30, horseLame, MockMeta(30, horseLame)));
    CHECK(!IsCanonicalFull(30, MakeFlags(0, 0), MockMeta(30, MakeFlags(0, 0))));
    CHECK(IsCanonicalFull(35, animalFull, MockMeta(35, animalFull)));

    // Arrows (type 5) & Crossbow (type 9): full has byte0 == 0, partial/empty has byte0 > 0
    const uint32_t arrowFull    = MakeFlags(0, 0);
    const uint32_t arrowPartial = MakeFlags(0, 8);  // 26/34
    const uint32_t arrowEmpty   = MakeFlags(0, 34); // 0/34
    CHECK(IsCanonicalFull(40, arrowFull, MockMeta(40, arrowFull)));
    CHECK(!IsCanonicalFull(40, arrowPartial, MockMeta(40, arrowPartial)));
    CHECK(!IsCanonicalFull(40, arrowEmpty, MockMeta(40, arrowEmpty)));
    CHECK(CanMergeInStorage(40, arrowFull, MockMeta(40, arrowFull), true));
    CHECK(!CanMergeInStorage(40, arrowPartial, MockMeta(40, arrowPartial), true));
    CHECK(IsCanonicalFull(45, MakeFlags(0, 0), MockMeta(45, 0)));
    CHECK(!IsCanonicalFull(45, MakeFlags(0, 1), MockMeta(45, 1)));

    // Consumable (type 11 + itp_consumable):
    //   stack=0 -> NEVER merges in storage (keeps qty=1 per bag + byte0)
    //   stack=1 -> ALWAYS merges in storage (normalizes byte0=0)
    const uint32_t grainFull = MakeFlags(0, 0);
    const uint32_t grainHalf = MakeFlags(0, 25);
    CHECK(!CanMergeInStorage(50, grainFull, MockMeta(50, grainFull), false));
    CHECK(!CanMergeInStorage(50, grainHalf, MockMeta(50, grainHalf), false));
    CHECK(NormalizeFlagsForStorage(50, grainHalf, MockMeta(50, grainHalf), false) == grainHalf);

    CHECK(CanMergeInStorage(50, grainFull, MockMeta(50, grainFull), true));
    CHECK(CanMergeInStorage(50, grainHalf, MockMeta(50, grainHalf), true));
    CHECK(NormalizeFlagsForStorage(50, MakeFlags(3, 25), MockMeta(50, MakeFlags(3, 25)), true) == MakeFlags(3, 0));

    ++g_passed;
    return 0;
}

int TestConsumableUnitPricingAndWeight() {
    // 1/M unit weight
    const ItemMeta grain = MockMeta(50, 0);
    CHECK(std::fabs(CalcUnitWeight(grain, false) - 30.0f) < 1e-5f);
    CHECK(std::fabs(CalcUnitWeight(grain, true) - 0.6f) < 1e-5f);
    CHECK(std::fabs(CalcUnitWeight(grain, true) * 50.0f - 30.0f) < 1e-4f);

    // Cumulative rational rounding settlement: packPrice = 10, M = 50
    // Buying 1 unit at a time for 50 units:
    //   - First unit pays 1 denar (floor guarantee!)
    //   - Next units smooth out rounding error
    //   - Total for all 50 units == 10 denars EXACTLY!
    {
        const int32_t packPrice = 10;
        const int32_t M = 50;
        int32_t cum = 0;
        int32_t totalPaid = 0;
        const int32_t firstDelta = CalcCumulativePackShareDelta(0, 1, packPrice, M);
        CHECK(firstDelta == 1); // 1-denar floor!

        for (int i = 0; i < M; ++i) {
            const int32_t d = CalcCumulativePackShareDelta(cum, 1, packPrice, M);
            CHECK(d >= 0);
            totalPaid += d;
            cum += 1;
        }
        CHECK(totalPaid == packPrice);

        // Refund 10 units -> exact symmetric reduction, refund all -> back to 0
        const int32_t refund10 = CalcCumulativePackShareDelta(cum, -10, packPrice, M);
        CHECK(refund10 == -2);
        cum -= 10;
        totalPaid += refund10;
        const int32_t refundRest = CalcCumulativePackShareDelta(cum, -40, packPrice, M);
        totalPaid += refundRest;
        CHECK(totalPaid == 0);
    }

    // Also test packPrice = 137, M = 50 over 3 full packs (150 units)
    {
        int32_t cum = 0;
        int32_t sum = 0;
        for (int i = 0; i < 150; ++i) {
            sum += CalcCumulativePackShareDelta(cum, 1, 137, 50);
            cum += 1;
        }
        CHECK(sum == 137 * 3);
    }

    // TradePriceEventCounter: triggers once per full M = 50 units in both buy and return directions
    {
        TradePriceEventCounter ctr;
        CHECK(ctr.recordUnits(50, true, 10, 50) == 0);
        CHECK(ctr.recordUnits(50, true, 39, 50) == 0);
        CHECK(ctr.recordUnits(50, true, 1, 50) == 1);    // crossed 50
        CHECK(ctr.recordUnits(50, true, 100, 50) == 2);  // crossed 100 & 150 (acc=150)
        CHECK(ctr.recordUnits(50, true, -10, 50) == 1);  // 150 -> 140: dropped from 3 packs to 2 packs
        CHECK(ctr.recordUnits(50, true, -39, 50) == 0);  // 140 -> 101: still 2 packs
        CHECK(ctr.recordUnits(50, true, -101, 50) == 2); // 101 -> 0: dropped 2 packs
        CHECK(ctr.recordUnits(50, true, -20, 50) == 0);  // clamped at 0 -> no spurious trigger
        CHECK(ctr.recordUnits(50, false, 49, 50) == 0);  // sell tracked independently
        CHECK(ctr.recordUnits(50, false, 1, 50) == 1);
        CHECK(ctr.recordUnits(50, false, -50, 50) == 1); // full-pack sell undo triggers 1 rollback event
    }

    ++g_passed;
    return 0;
}

int TestThreeAntiMinefieldInvariants() {
    TroopDynInv inv;

    // Add 3 full shields (merge -> 1 slot qty=3), 2 damaged shields (2 slots qty=1),
    // 2 bags of grain under stack=0 (2 slots qty=1), 5 swords (1 slot qty=5)
    inv.addItems(20, MakeFlags(0, 360), 3, MockMeta, false);
    inv.addItems(20, MakeFlags(0, 180), 2, MockMeta, false);
    inv.addItems(50, MakeFlags(0, 0),   1, MockMeta, false);
    inv.addItems(50, MakeFlags(0, 13),  1, MockMeta, false);
    inv.addItems(10, MakeFlags(0, 0),   5, MockMeta, false);

    CHECK(inv.entries.size() == 6);
    CHECK(inv.entries[0].item_id == 20 && inv.entries[0].quantity == 3 && inv.entries[0].item_flags == MakeFlags(0, 360));
    CHECK(inv.entries[1].item_id == 20 && inv.entries[1].quantity == 1 && inv.entries[1].item_flags == MakeFlags(0, 180));
    CHECK(inv.entries[2].item_id == 20 && inv.entries[2].quantity == 1 && inv.entries[2].item_flags == MakeFlags(0, 180));
    CHECK(inv.entries[3].item_id == 50 && inv.entries[3].quantity == 1 && inv.entries[3].item_flags == MakeFlags(0, 0));
    CHECK(inv.entries[4].item_id == 50 && inv.entries[4].quantity == 1 && inv.entries[4].item_flags == MakeFlags(0, 13));
    CHECK(inv.entries[5].item_id == 10 && inv.entries[5].quantity == 5);

    // Invariant 2: free slots ALWAYS >= 16 even if we add 120 distinct slots
    CHECK(inv.getFreeSlots(30) >= 16);
    TroopDynInv bigInv;
    for (int i = 0; i < 120; ++i) {
        bigInv.setSlot(i, 10, MakeFlags(0, 0));
    }
    CHECK(bigInv.getCapacity(96) == 120 + 16);
    CHECK(bigInv.getFreeSlots(96) == 16);

    // Invariant 3a: forward loop clearing NEVER shifts indices
    int visitedIds[6]{};
    for (int i = 0; i < 6; ++i) {
        visitedIds[i] = inv.getSlot(i).item_id;
        if (visitedIds[i] == 20) {
            inv.clearSlotInPlace(i);
        }
    }
    CHECK(visitedIds[0] == 20 && visitedIds[1] == 20 && visitedIds[2] == 20);
    CHECK(visitedIds[3] == 50 && visitedIds[4] == 50 && visitedIds[5] == 10);
    // Holes remain in place until explicit compact
    CHECK(inv.entries.size() == 6);
    CHECK(inv.entries[0].isEmpty() && inv.entries[1].isEmpty() && inv.entries[2].isEmpty());
    CHECK(inv.entries[5].item_id == 10 && inv.entries[5].quantity == 5);

    // Invariant 3b: setSlot on a qty=5 slot with a new item ALWAYS resets quantity = 1!
    inv.setSlot(5, 60, MakeFlags(0, 0));
    CHECK(inv.entries[5].item_id == 60 && inv.entries[5].quantity == 1);

    // Compact removes holes & preserves non-mergeable grain bags separately
    inv.compactAndMerge(MockMeta, false);
    CHECK(inv.entries.size() == 3);
    CHECK(inv.entries[0].item_id == 50 && inv.entries[1].item_id == 50 && inv.entries[2].item_id == 60);

    // Sort by value descending (Velvet 900 > Grain 30)
    inv.sortByValue(MockMeta, false);
    CHECK(inv.entries[0].item_id == 60);

    ++g_passed;
    return 0;
}

int TestSaveLoadAndLegacyMigration() {
    // Build a legacy 96-slot array:
    //   2 full shields (360 HP), 1 damaged shield (120 HP),
    //   1 full grain (50/50 -> byte0=0), 1 partial grain (37/50 -> byte0=13),
    //   1 full arrows (34/34 -> byte0=0), 1 partial arrows (20/34 -> byte0=14)
    MbItem legacy[kVanillaMaxInvSlots];
    legacy[0] = MbItem{20, MakeFlags(0, 360)};
    legacy[1] = MbItem{20, MakeFlags(0, 360)};
    legacy[2] = MbItem{20, MakeFlags(0, 120)};
    legacy[3] = MbItem{50, MakeFlags(0, 0)};
    legacy[4] = MbItem{50, MakeFlags(0, 13)};
    legacy[5] = MbItem{40, MakeFlags(0, 0)};
    legacy[6] = MbItem{40, MakeFlags(0, 14)};

    // Helper to serialize legacy array into a stream
    auto makeLegacyStream = [&]() {
        std::vector<uint32_t> words;
        for (int i = 0; i < kVanillaMaxInvSlots; ++i) {
            words.push_back(static_cast<uint32_t>(legacy[i].m_itemKindNo));
            words.push_back(legacy[i].m_itemFlags);
        }
        return words;
    };

    // Case A: Migrate legacy with stack_consumables_by_unit = 0
    {
        auto words = makeLegacyStream();
        size_t pos = 0;
        TroopDynInv inv;
        const bool ok = inv.deserializeAuto(
            [&]() { return static_cast<int32_t>(words[pos++]); },
            [&]() { return words[pos++]; },
            MockMeta, false);
        CHECK(ok);
        CHECK(pos == words.size());
        // Expected: shield(360) x2, shield(120) x1, grain(0) x1, grain(13) x1, arrows(0) x1, arrows(14) x1 = 6 entries
        CHECK(inv.entries.size() == 6);
        CHECK(inv.entries[0].item_id == 20 && inv.entries[0].quantity == 2 && inv.entries[0].item_flags == MakeFlags(0, 360));
        CHECK(inv.entries[1].item_id == 20 && inv.entries[1].quantity == 1 && inv.entries[1].item_flags == MakeFlags(0, 120));
        CHECK(inv.entries[2].item_id == 50 && inv.entries[2].quantity == 1 && inv.entries[2].item_flags == MakeFlags(0, 0));
        CHECK(inv.entries[3].item_id == 50 && inv.entries[3].quantity == 1 && inv.entries[3].item_flags == MakeFlags(0, 13));
        CHECK(inv.entries[4].item_id == 40 && inv.entries[4].quantity == 1 && inv.entries[4].item_flags == MakeFlags(0, 0));
        CHECK(inv.entries[5].item_id == 40 && inv.entries[5].quantity == 1 && inv.entries[5].item_flags == MakeFlags(0, 14));
    }

    // Case B: Migrate legacy with stack_consumables_by_unit = 1
    {
        auto words = makeLegacyStream();
        size_t pos = 0;
        TroopDynInv inv;
        const bool ok = inv.deserializeAuto(
            [&]() { return static_cast<int32_t>(words[pos++]); },
            [&]() { return words[pos++]; },
            MockMeta, true);
        CHECK(ok);
        // Expected: shield(360) x2, shield(120) x1, grain(0) x87 (50 + 37!), arrows(0) x1, arrows(14) x1 = 5 entries
        CHECK(inv.entries.size() == 5);
        CHECK(inv.entries[2].item_id == 50 && inv.entries[2].quantity == 87 && inv.entries[2].item_flags == MakeFlags(0, 0));

        // Round-trip V1 serialize -> deserialize
        std::vector<uint32_t> v1Stream;
        inv.serializeV1(
            [&](int32_t v) { v1Stream.push_back(static_cast<uint32_t>(v)); },
            [&](uint32_t v) { v1Stream.push_back(v); },
            MockMeta, true);
        CHECK(static_cast<int32_t>(v1Stream[0]) == kSaveMagicV1);
        CHECK(v1Stream[1] == 5U);

        size_t rpos = 0;
        TroopDynInv reloaded;
        const bool ok2 = reloaded.deserializeAuto(
            [&]() { return static_cast<int32_t>(v1Stream[rpos++]); },
            [&]() { return v1Stream[rpos++]; },
            MockMeta, true);
        CHECK(ok2);
        CHECK(rpos == v1Stream.size());
        CHECK(reloaded.entries.size() == 5);
        CHECK(reloaded.entries[2].item_id == 50 && reloaded.entries[2].quantity == 87);
        CHECK(reloaded.entries[0].item_id == 20 && reloaded.entries[0].item_flags == MakeFlags(0, 360) && reloaded.entries[0].quantity == 2);
    }

    // Case C: Unknown negative magic (< -1) safely rejected
    {
        TroopDynInv inv;
        const bool ok = inv.deserializeAuto(
            []() { return -123456; },
            []() { return 0U; },
            MockMeta, false);
        CHECK(!ok);
    }

    ++g_passed;
    return 0;
}

int TestOpcodes4000To4005() {
    MbTroopEquipment eqA{}, eqB{};
    TroopDynInv invA, invB;

    eqA.m_items[0] = MbItem{10, MakeFlags(26, 0)};      // Balanced Longsword in equip slot 0
    eqA.m_items[1] = MbItem{20, MakeFlags(0, 360)};     // Full Shield in equip slot 1
    invA.addItems(20, MakeFlags(18, 440), 4, MockMeta, true); // slot 10: Reinforced Shield x4
    invA.addItems(50, MakeFlags(0, 0),   87, MockMeta, true); // slot 11: Grain x87
    invA.addItems(40, MakeFlags(0, 14),   1, MockMeta, true); // slot 12: Partial Arrows x1
    invA.addItems(40, MakeFlags(0, 20),   1, MockMeta, true); // slot 13: Partial Arrows x1

    // 4000: SlotGetQuantity
    CHECK(op4000::SlotGetQuantity(eqA, invA, 0) == 1);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 2) == 0);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 10) == 4);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 11) == 87);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 99) == 0);

    // 4001: SlotSetQuantity
    op4000::SlotSetQuantity(eqA, invA, 0, 99); // equip clamps to 1
    CHECK(op4000::SlotGetQuantity(eqA, invA, 0) == 1);
    op4000::SlotSetQuantity(eqA, invA, 11, 50);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 11) == 50);

    // 4002: SlotAddQuantity
    CHECK(op4000::SlotAddQuantity(eqA, invA, 11, -10) == 40);
    CHECK(op4000::SlotAddQuantity(eqA, invA, 11, 5) == 45);
    CHECK(op4000::SlotAddQuantity(eqA, invA, 99, 5) == 0); // empty slot

    // 4005: FindItemSlot (including start_slot continuation & imod matching)
    CHECK(op4000::FindItemSlot(invA, 20, 18, 10) == 10);
    CHECK(op4000::FindItemSlot(invA, 20, 0, 10) == -1);
    CHECK(op4000::FindItemSlot(invA, 20, -1, 10) == 10);
    CHECK(op4000::FindItemSlot(invA, 40, -1, 10) == 12);
    CHECK(op4000::FindItemSlot(invA, 40, -1, 13) == 13);
    CHECK(op4000::FindItemSlot(invA, 40, -1, 14) == -1);

    // 4003: MoveSlotItem edge cases
    // a) Self-move no-op
    CHECK(op4000::MoveSlotItem(eqA, invA, 10, eqA, invA, 10, 2, true, MockMeta, true) == 10);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 10) == 4);

    // b) Partial split into DIFFERENT occupied slot -> REJECTED (-1), zero mutation!
    CHECK(op4000::MoveSlotItem(eqA, invA, 10, eqA, invA, 11, 2, true, MockMeta, true) == -1);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 10) == 4);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 11) == 45);

    // c) Equip 1 Reinforced Shield from slot 10 into equip slot 1 (displaces Full Shield back to invA!)
    CHECK(op4000::MoveSlotItem(eqA, invA, 10, eqA, invA, 1, 1, true, MockMeta, true) == 1);
    CHECK(eqA.m_items[1].m_itemKindNo == 20 && eqA.m_items[1].m_itemFlags == MakeFlags(18, 440));
    CHECK(op4000::SlotGetQuantity(eqA, invA, 10) == 3);
    // Displaced shield (imod=0, 360 HP) landed in invA slot 14 with full 32-bit flags intact!
    CHECK(invA.getSlot(4).item_id == 20 && invA.getSlot(4).item_flags == MakeFlags(0, 360) && invA.getSlot(4).quantity == 1);

    // d) Move partial stack across troops with dstSlot == -1 (auto merge)
    const int32_t landed1 = op4000::MoveSlotItem(eqA, invA, 11, eqB, invB, -1, 20, false, MockMeta, true);
    CHECK(landed1 == 10);
    CHECK(op4000::SlotGetQuantity(eqA, invA, 11) == 25);
    CHECK(op4000::SlotGetQuantity(eqB, invB, 10) == 20);
    const int32_t landed2 = op4000::MoveSlotItem(eqA, invA, 11, eqB, invB, -1, 25, false, MockMeta, true);
    CHECK(landed2 == 10); // merged into same slot!
    CHECK(op4000::SlotGetQuantity(eqA, invA, 11) == 0); // cleared in-place!
    CHECK(invA.entries.size() == 5); // did NOT shift!
    CHECK(op4000::SlotGetQuantity(eqB, invB, 10) == 45);

    // e) Whole-stack swap into different occupied slot
    invB.addItems(60, MakeFlags(0, 0), 3, MockMeta, true); // slot 11: Velvet x3
    CHECK(op4000::MoveSlotItem(eqB, invB, 10, eqB, invB, 11, 0, true, MockMeta, true) == 11);
    CHECK(invB.getSlot(0).item_id == 60 && invB.getSlot(0).quantity == 3);
    CHECK(invB.getSlot(1).item_id == 50 && invB.getSlot(1).quantity == 45);

    // f) Unequip from srcSlot in 0..9 to dstSlot == -1
    const int32_t unqSlot = op4000::MoveSlotItem(eqA, invA, 0, eqA, invA, -1, 1, true, MockMeta, true);
    CHECK(unqSlot == 11); // reused hole at invIdx 1!
    CHECK(!eqA.m_items[0].isValid());
    CHECK(invA.getSlot(1).item_id == 10 && invA.getSlot(1).item_flags == MakeFlags(26, 0));

    // 4004: CopyInventory (modes 0, 1, 2)
    MbTroopEquipment eqC{};
    TroopDynInv invC;
    op4000::CopyInventory(eqC, invC, eqA, invA, 2, MockMeta, true); // replace equip + inv
    CHECK(eqC.m_items[1].m_itemKindNo == 20 && eqC.m_items[1].m_itemFlags == MakeFlags(18, 440));
    CHECK(invC.countByItemId(20) == 4); // 3 reinforced + 1 normal
    op4000::CopyInventory(eqC, invC, eqB, invB, 1, MockMeta, true); // append invB into invC
    CHECK(invC.countByItemId(50) == 45);
    CHECK(invC.countByItemId(60) == 3);
    op4000::CopyInventory(eqC, invC, eqB, invB, 0, MockMeta, true); // replace inv only, preserve eqC
    CHECK(eqC.m_items[1].m_itemKindNo == 20);
    CHECK(invC.countByItemId(20) == 0);
    CHECK(invC.countByItemId(50) == 45);

    ++g_passed;
    return 0;
}

int TestSaveLoadConsumableCrossToggle() {
    // 1) Save V1 with stack_consumables_by_unit = 0 (bag mode), then load with = 1 (unit mode):
    //    Includes untouched full bag (byte0 == 0), partial bag (byte0 == 13), empty bag (byte0 == 50),
    //    modified full bag (imod=3, byte0 == 0), and non-consumable full shield.
    TroopDynInv bagInv;
    bagInv.addItems(20, MakeFlags(0, 360), 2, MockMeta, false); // Shield x2
    bagInv.addItems(50, MakeFlags(0, 0),   1, MockMeta, false); // Untouched full Grain bag (50/50)
    bagInv.addItems(50, MakeFlags(0, 13),  1, MockMeta, false); // Partial Grain bag (37/50)
    bagInv.addItems(50, MakeFlags(0, 50),  1, MockMeta, false); // Empty Grain bag (0/50)
    bagInv.addItems(50, MakeFlags(3, 0),   1, MockMeta, false); // Modified full Grain bag (50/50, imod=3)

    std::vector<uint32_t> stream0;
    bagInv.serializeV1(
        [&](int32_t v) { stream0.push_back(static_cast<uint32_t>(v)); },
        [&](uint32_t v) { stream0.push_back(v); },
        MockMeta, false);

    // Verify exact V1 binary layout: magic + count + 3*uint32 per entry (12B)
    CHECK(static_cast<int32_t>(stream0[0]) == kSaveMagicV1);
    CHECK(stream0[1] == 5U);
    CHECK(stream0.size() == 2U + 5U * 3U);
    // Bit 23 MUST NOT be set when serialized under stack=0
    for (uint32_t i = 0; i < 5U; ++i) {
        CHECK((stream0[2U + i * 3U + 1U] & kSaveV1FlagUnitStacked) == 0U);
    }

    // Load stream0 under stack_consumables_by_unit = 1:
    // Untouched full Grain bag MUST expand to 50 (NOT 1!), plus 37 = 87 units!
    TroopDynInv unitInv;
    {
        size_t pos = 0;
        CHECK(unitInv.deserializeAuto(
            [&]() { return static_cast<int32_t>(stream0[pos++]); },
            [&]() { return stream0[pos++]; },
            MockMeta, true));
        CHECK(pos == stream0.size());
    }
    CHECK(unitInv.entries.size() == 3); // Shield x2, Grain(imod=0) x87, Grain(imod=3) x50
    CHECK(unitInv.entries[0].item_id == 20 && unitInv.entries[0].quantity == 2 &&
          unitInv.entries[0].item_flags == MakeFlags(0, 360));
    CHECK(unitInv.entries[1].item_id == 50 && unitInv.entries[1].quantity == 87 &&
          unitInv.entries[1].item_flags == MakeFlags(0, 0));
    CHECK(unitInv.entries[2].item_id == 50 && unitInv.entries[2].quantity == 50 &&
          unitInv.entries[2].item_flags == MakeFlags(3, 0));

    // Also add 100 units of Grain(imod=5) and 1 unit of Baggage Train (M=250)
    unitInv.addItems(50, MakeFlags(5, 0), 100, MockMeta, true);
    unitInv.addItems(51, MakeFlags(0, 0), 1, MockMeta, true);

    // 2) Save V1 with stack_consumables_by_unit = 1 -> verify wire flag bit 23 set ONLY on consumables
    std::vector<uint32_t> stream1;
    unitInv.serializeV1(
        [&](int32_t v) { stream1.push_back(static_cast<uint32_t>(v)); },
        [&](uint32_t v) { stream1.push_back(v); },
        MockMeta, true);
    CHECK(static_cast<int32_t>(stream1[0]) == kSaveMagicV1);
    CHECK(stream1[1] == 5U);
    CHECK(stream1.size() == 2U + 5U * 3U);
    // Entry 0 is Shield (non-consumable): bit 23 MUST NOT be set
    CHECK((stream1[2U + 0U * 3U + 1U] & kSaveV1FlagUnitStacked) == 0U);
    // Entries 1..4 are consumables: bit 23 MUST be set on wire
    for (uint32_t i = 1; i < 5U; ++i) {
        CHECK((stream1[2U + i * 3U + 1U] & kSaveV1FlagUnitStacked) != 0U);
    }

    // 3) Load stream1 under stack_consumables_by_unit = 0 (1 -> 0 lossless split back to bags!)
    TroopDynInv backToBags;
    {
        size_t pos = 0;
        CHECK(backToBags.deserializeAuto(
            [&]() { return static_cast<int32_t>(stream1[pos++]); },
            [&]() { return stream1[pos++]; },
            MockMeta, false));
        CHECK(pos == stream1.size());
    }
    // Verify bit 23 is NEVER left in memory!
    for (const auto& e : backToBags.entries) {
        CHECK((e.item_flags & kSaveV1FlagUnitStacked) == 0U);
    }
    // Expected entries:
    // - Shield x2 (360 HP)
    // - Grain(imod=0): 87 units -> 1 full bag (byte0=0) + 1 partial bag (byte0=13, 37/50)
    // - Grain(imod=3): 50 units -> 1 full bag (byte0=0)
    // - Grain(imod=5): 100 units -> 2 full bags (byte0=0)
    // - Baggage Train: 1 unit (M=250) -> 1 partial bag (byte0=249, 1/250)
    CHECK(backToBags.entries.size() == 7);
    CHECK(backToBags.entries[0].item_id == 20 && backToBags.entries[0].quantity == 2);
    CHECK(backToBags.entries[1].item_id == 50 && backToBags.entries[1].quantity == 1 &&
          backToBags.entries[1].item_flags == MakeFlags(0, 0));
    CHECK(backToBags.entries[2].item_id == 50 && backToBags.entries[2].quantity == 1 &&
          backToBags.entries[2].item_flags == MakeFlags(0, 13));
    CHECK(backToBags.entries[3].item_id == 50 && backToBags.entries[3].quantity == 1 &&
          backToBags.entries[3].item_flags == MakeFlags(3, 0));
    CHECK(backToBags.entries[4].item_id == 50 && backToBags.entries[4].quantity == 1 &&
          backToBags.entries[4].item_flags == MakeFlags(5, 0));
    CHECK(backToBags.entries[5].item_id == 50 && backToBags.entries[5].quantity == 1 &&
          backToBags.entries[5].item_flags == MakeFlags(5, 0));
    CHECK(backToBags.entries[6].item_id == 51 && backToBags.entries[6].quantity == 1 &&
          backToBags.entries[6].item_flags == MakeFlags(0, 249));

    // 4) Round-trip back 0 -> 1 again: exact unit counts recovered losslessly!
    std::vector<uint32_t> stream0b;
    backToBags.serializeV1(
        [&](int32_t v) { stream0b.push_back(static_cast<uint32_t>(v)); },
        [&](uint32_t v) { stream0b.push_back(v); },
        MockMeta, false);
    TroopDynInv backToUnits;
    {
        size_t pos = 0;
        CHECK(backToUnits.deserializeAuto(
            [&]() { return static_cast<int32_t>(stream0b[pos++]); },
            [&]() { return stream0b[pos++]; },
            MockMeta, true));
        CHECK(pos == stream0b.size());
    }
    CHECK(backToUnits.entries.size() == 5);
    CHECK(backToUnits.entries[0].item_id == 20 && backToUnits.entries[0].quantity == 2);
    CHECK(backToUnits.entries[1].item_id == 50 && backToUnits.entries[1].item_flags == MakeFlags(0, 0) &&
          backToUnits.entries[1].quantity == 87);
    CHECK(backToUnits.entries[2].item_id == 50 && backToUnits.entries[2].item_flags == MakeFlags(3, 0) &&
          backToUnits.entries[2].quantity == 50);
    CHECK(backToUnits.entries[3].item_id == 50 && backToUnits.entries[3].item_flags == MakeFlags(5, 0) &&
          backToUnits.entries[3].quantity == 100);
    CHECK(backToUnits.entries[4].item_id == 51 && backToUnits.entries[4].item_flags == MakeFlags(0, 0) &&
          backToUnits.entries[4].quantity == 1);

    ++g_passed;
    return 0;
}

int TestFindSuitableItemDualBranch() {
    // 3 matching items with distinct base values: item 10 (300), item 60 (900), item 20 (400)
    TroopDynInv inv;
    inv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 2});
    inv.entries.push_back(InvEntry{60, MakeFlags(0, 0), 1});
    inv.entries.push_back(InvEntry{20, MakeFlags(0, 360), 3});

    auto matchAll = [](const InvEntry& e, int32_t& outVal) -> bool {
        outVal = MockMeta(e.item_id, 0).value;
        return true;
    };

    // Branch A (default): canEquipExtraFlag == false, Hero -> MUST pick highest-value item (slot 1, value 900)
    {
        uint32_t randState = 0;
        for (int32_t seed = 0; seed < 20; ++seed) {
            const int32_t idx = SelectSuitableItemSlot(inv, true, false, seed, true, matchAll, &randState);
            CHECK(idx == 1);
            // Last candidate in loop is item 20 -> h = 20*3 + 7 + seed*157
            CHECK(randState == static_cast<uint32_t>(20) * 3U + 7U + static_cast<uint32_t>(seed) * 157U);
        }
    }

    // Branch A (default): canEquipExtraFlag == false, Non-Hero -> deterministic hash & guaranteed cheapest fallback
    {
        // Construct a large-count pool so chance = 1.7 / (count + 3) is small, then find a seed where
        // none of the items passes the roll: guaranteed=false -> -1, guaranteed=true -> cheapest (slot 0, val 300)!
        TroopDynInv bigPool;
        bigPool.entries.push_back(InvEntry{60, MakeFlags(0, 0), 10}); // val 900
        bigPool.entries.push_back(InvEntry{10, MakeFlags(0, 0), 10}); // val 300 (cheapest!)
        bigPool.entries.push_back(InvEntry{20, MakeFlags(0, 360), 10}); // val 400

        bool foundAllMissSeed = false;
        bool foundHitSeed = false;
        for (int32_t seed = 1; seed < 500; ++seed) {
            uint32_t rsNoG = 0, rsG = 0;
            const int32_t pickNoG = SelectSuitableItemSlot(bigPool, false, false, seed, false, matchAll, &rsNoG);
            const int32_t pickG   = SelectSuitableItemSlot(bigPool, false, false, seed, true, matchAll, &rsG);
            // Check exact native randState writeback for last candidate (item 20)
            const uint32_t expectedH = 20U * 3U + 7U + static_cast<uint32_t>(seed) * 157U;
            const uint32_t expectedR = expectedH * 0x1ddcf5fU + 0x1cf5af52U;
            CHECK(rsNoG == expectedR);
            CHECK(rsG == expectedR);

            if (pickNoG == -1 && pickG == 1) {
                foundAllMissSeed = true;
            }
            if (pickNoG >= 0) {
                foundHitSeed = true;
            }
        }
        CHECK(foundAllMissSeed);
        CHECK(foundHitSeed);
    }

    // Branch B: canEquipExtraFlag == true -> weighted draw using seed * 0x25082d43 + 0x2a065aeb
    {
        uint32_t randState = 0;
        const int32_t seed = 42;
        const uint32_t expectedH = static_cast<uint32_t>(seed) * 0x25082d43U + 0x2a065aebU;
        const int32_t idxG = SelectSuitableItemSlot(inv, false, true, seed, true, matchAll, &randState);
        CHECK(randState == expectedH);
        // totalWeight = 2 + 1 + 3 = 6; check exact weighted bucket
        const uint32_t bucket = expectedH % 6U;
        const int32_t expectedIdx = (bucket < 2U) ? 0 : (bucket < 3U ? 1 : 2);
        CHECK(idxG == expectedIdx);

        // With guaranteed=false, poolSize = 7; verify some seed lands on bucket 6 -> returns -1
        bool sawEmpty = false;
        for (int32_t s = 0; s < 50; ++s) {
            const uint32_t h = static_cast<uint32_t>(s) * 0x25082d43U + 0x2a065aebU;
            const int32_t res = SelectSuitableItemSlot(inv, false, true, s, false, matchAll, &randState);
            CHECK(randState == h);
            if ((h % 7U) == 6U) {
                CHECK(res == -1);
                sawEmpty = true;
            }
        }
        CHECK(sawEmpty);
    }

    ++g_passed;
    return 0;
}

int TestPlayerRefillItemsFilter() {
    // Player post-battle refill (playerOnlyFilter = true):
    // MUST ONLY refill types {5(arrows), 6(bolts), 7(shield), 10(thrown)} without bit 34 (kItpNoPlayerRefill).
    // MUST NOT refill horse(1), animal(19), crossbow(9), pistol(16), bullets(18)!
    {
        // Wounded Warhorse (type 1, 50/165 HP) -> MUST NOT heal!
        uint32_t horseFlags = MakeFlags(0, 50);
        CHECK(!RefillItemFlagsInPlace(30, horseFlags, MockMeta(30, horseFlags), true));
        CHECK(horseFlags == MakeFlags(0, 50));

        // Wounded Animal (type 19, 30/100 HP) -> MUST NOT heal!
        uint32_t animalFlags = MakeFlags(0, 30);
        CHECK(!RefillItemFlagsInPlace(35, animalFlags, MockMeta(35, animalFlags), true));
        CHECK(animalFlags == MakeFlags(0, 30));

        // Unloaded Crossbow (type 9, byte0=1) -> MUST NOT reload!
        uint32_t xbowFlags = MakeFlags(0, 1);
        CHECK(!RefillItemFlagsInPlace(45, xbowFlags, MockMeta(45, xbowFlags), true));
        CHECK(xbowFlags == MakeFlags(0, 1));

        // Fired Pistol (type 16, byte0=1) & partial Bullets (type 18, byte0=12) -> MUST NOT refill!
        uint32_t pistolFlags = MakeFlags(0, 1);
        uint32_t bulletFlags = MakeFlags(0, 12);
        CHECK(!RefillItemFlagsInPlace(48, pistolFlags, MockMeta(48, pistolFlags), true));
        CHECK(!RefillItemFlagsInPlace(49, bulletFlags, MockMeta(49, bulletFlags), true));
        CHECK(pistolFlags == MakeFlags(0, 1));
        CHECK(bulletFlags == MakeFlags(0, 12));

        // Arrows with bit 34 (kItpNoPlayerRefill) -> MUST NOT refill!
        uint32_t noRefillArrows = MakeFlags(0, 10);
        CHECK(!RefillItemFlagsInPlace(41, noRefillArrows, MockMeta(41, noRefillArrows), true));
        CHECK(noRefillArrows == MakeFlags(0, 10));

        // Normal Arrows(5), Bolts(6), Thrown(10), Shield(7) -> MUST refill!
        uint32_t arrowsFlags = MakeFlags(42, 12);
        uint32_t boltsFlags  = MakeFlags(0, 9);
        uint32_t thrownFlags = MakeFlags(0, 3);
        uint32_t shieldFlags = MakeFlags(18, 100);
        CHECK(RefillItemFlagsInPlace(40, arrowsFlags, MockMeta(40, arrowsFlags), true));
        CHECK(arrowsFlags == MakeFlags(42, 0));
        CHECK(RefillItemFlagsInPlace(46, boltsFlags, MockMeta(46, boltsFlags), true));
        CHECK(boltsFlags == MakeFlags(0, 0));
        CHECK(RefillItemFlagsInPlace(47, thrownFlags, MockMeta(47, thrownFlags), true));
        CHECK(thrownFlags == MakeFlags(0, 0));
        CHECK(RefillItemFlagsInPlace(20, shieldFlags, MockMeta(20, shieldFlags), true));
        CHECK(shieldFlags == MakeFlags(18, 440));
    }

    // Non-player troop refill (playerOnlyFilter = false):
    // Refills horse, animal, crossbow, pistol, bullets, and bit-34 arrows too; skips item_id == 0!
    {
        uint32_t horseFlags = MakeFlags(0, 50);
        uint32_t xbowFlags  = MakeFlags(0, 1);
        uint32_t zeroIdFlags = MakeFlags(0, 5);
        CHECK(RefillItemFlagsInPlace(30, horseFlags, MockMeta(30, horseFlags), false));
        CHECK(horseFlags == MakeFlags(0, 165));
        CHECK(RefillItemFlagsInPlace(45, xbowFlags, MockMeta(45, xbowFlags), false));
        CHECK(xbowFlags == MakeFlags(0, 0));
        CHECK(!RefillItemFlagsInPlace(0, zeroIdFlags, MockMeta(40, zeroIdFlags), false));
        CHECK(zeroIdFlags == MakeFlags(0, 5));
    }

    ++g_passed;
    return 0;
}

int TestMissionReplaceAmmoByte0Matching() {
    // Two quivers of Bodkin Arrows (id=40, imod=0): 34/34 (byte0=0) and 26/34 (byte0=8)
    const MbItem oldPartial{40, MakeFlags(0, 8)};
    const bool arrowsProvidesAmmo = ProvidesAmmoType(kItemTypeArrows);
    CHECK(arrowsProvidesAmmo);

    CHECK(!MatchesMissionReplaceTarget(40, MakeFlags(0, 0), oldPartial, arrowsProvidesAmmo));
    CHECK(MatchesMissionReplaceTarget(40, MakeFlags(0, 8), oldPartial, arrowsProvidesAmmo));
    CHECK(!MatchesMissionReplaceTarget(40, MakeFlags(42, 8), oldPartial, arrowsProvidesAmmo)); // different imod

    // Same check for Bolts(6), Thrown(10), Bullets(18)
    CHECK(ProvidesAmmoType(kItemTypeBolts));
    CHECK(ProvidesAmmoType(kItemTypeThrown));
    CHECK(ProvidesAmmoType(kItemTypeBullets));
    CHECK(!ProvidesAmmoType(kItemTypeGoods)); // Consumables unaffected!

    // Non-ammo item (Shield type 7): matches by (itemId, imod) regardless of low HP byte
    const MbItem oldShield{20, MakeFlags(0, 150)};
    CHECK(!ProvidesAmmoType(kItemTypeShield));
    CHECK(MatchesMissionReplaceTarget(20, MakeFlags(0, 360), oldShield, false));
    CHECK(!MatchesMissionReplaceTarget(20, MakeFlags(18, 440), oldShield, false));

    ++g_passed;
    return 0;
}

int TestOpcode1531Reg0And1539LootConstants() {
    TroopDynInv inv;
    MbTroopEquipment eq{};
    inv.addItems(10, MakeFlags(0, 0), 3, MockMeta, false); // 3x Longsword (val 300 each)
    eq.m_items[0] = MbItem{10, MakeFlags(26, 0)};          // 1x Balanced Longsword (val 600)

    // 1531 (troop_remove_item): removes 1 item and MUST NOT pollute reg0!
    int64_t reg0 = 0x123456789ABCDEF0LL;
    const int32_t rem1 = ExecuteRemoveItemOpcode(1531U, inv, eq, 10, 1, MockMeta, reg0);
    CHECK(rem1 == 1);
    CHECK(reg0 == 0x123456789ABCDEF0LL);
    CHECK(inv.countByItemId(10) == 2);

    // 1536 (troop_remove_items): removes remaining 2 from inv + 1 from equip and writes totalValue (300*2 + 600 = 1200) to reg0!
    const int32_t rem3 = ExecuteRemoveItemOpcode(1536U, inv, eq, 10, 3, MockMeta, reg0);
    CHECK(rem3 == 3);
    CHECK(reg0 == 1200);
    CHECK(inv.countByItemId(10) == 0);
    CHECK(!eq.m_items[0].isValid());

    // 1539 (troop_loot_troop): verify exact IEEE754 constants 0.8f / 20.0f / 0.1f
    CHECK(std::fabs(kLootCurveExponent - 0.8f) < 1e-6f);
    CHECK(std::fabs(kLootCurveOffset - 20.0f) < 1e-6f);
    CHECK(std::fabs(kLootModifierQuality - 0.1f) < 1e-6f);
    const float expected1000 = std::min(1.0f, 20.0f / (std::pow(1000.0f, 0.8f) + 20.0f)) * 50.0f * 0.01f;
    CHECK(std::fabs(CalcTroopLootChance(1000, 50) - expected1000) < 1e-6f);
    // Low-value item caps min(1.0f, 20 / (1 + 20)) -> < 1.0f
    const float expected1 = (20.0f / 21.0f) * 100.0f * 0.01f;
    CHECK(std::fabs(CalcTroopLootChance(1, 100) - expected1) < 1e-6f);

    ++g_passed;
    return 0;
}

int TestConfigEdgeCases() {
    // 1) ParseConfigKeyValueLine: true/false, mixed case, comments, malformed & trailing junk
    {
        ConfigLayer layer{};
        CHECK(ParseConfigKeyValueLine("  USE_LIST_INVENTORY = TrUe # comment", 37, layer));
        CHECK(layer.has_use_list_inventory && layer.use_list_inventory);
        CHECK(ParseConfigKeyValueLine("enable_log = FALSE ; inline", 27, layer));
        CHECK(layer.has_enable_log && !layer.enable_log);

        // Trailing junk / non-integers MUST be rejected
        ConfigLayer bad{};
        CHECK(!ParseConfigKeyValueLine("use_list_inventory = 1abc", 25, bad));
        CHECK(!ParseConfigKeyValueLine("use_list_inventory = 0xyz", 25, bad));
        CHECK(!ParseConfigKeyValueLine("use_list_inventory =", 20, bad));
        CHECK(!ParseConfigKeyValueLine("not_a_kv_line", 13, bad));
        CHECK(!ParseConfigKeyValueLine("unknown_str = Native", 20, bad));
        CHECK(!ParseConfigKeyValueLine("unknown_float = 0.25", 20, bad));
        CHECK(!ParseConfigKeyValueLine("[global]", 8, bad));
        CHECK(!ParseConfigKeyValueLine("use_list_inventory = 111111111111111111111111111111111111", 57, bad));
        CHECK(!bad.has_use_list_inventory);
        CHECK(bad.customInts.empty());

        // Unknown valid integer key is captured into customInts (lowercased)
        CHECK(ParseConfigKeyValueLine("Unknown_Key = 1", 15, bad));
        CHECK(bad.customInts.size() == 1);
        CHECK(bad.customInts.at("unknown_key") == 1);
    }

    // 2) ApplyConfigLayer & NormalizeConfig directly
    {
        InvConfig cfg{};
        ConfigLayer l1{};
        l1.has_use_dynamic_inventory = true;
        l1.use_dynamic_inventory = true;
        l1.has_stack_consumables_by_unit = true;
        l1.stack_consumables_by_unit = true;
        ApplyConfigLayer(cfg, l1);
        CHECK(!cfg.use_list_inventory); // before normalize
        NormalizeConfig(cfg);
        CHECK(cfg.use_list_inventory);
        CHECK(cfg.stack_consumables_by_unit);

        cfg.use_dynamic_inventory = false;
        NormalizeConfig(cfg);
        CHECK(!cfg.stack_consumables_by_unit);
    }

    // 3) ParseConfigText: CRLF, BOM, flat lines, legacy [global], skipping stale [module:...]
    {
        ConfigLayer rootLayer{}, modLayer{};
        ParseConfigText("", 0, rootLayer, ConfigScope::GlobalRoot);
        CHECK(!rootLayer.has_use_list_inventory);

        const char* crlfRoot =
            "\xEF\xBB\xBF"
            "[ GLOBAL ]\r\n"
            "enable_log = 1\r\n"
            "use_list_inventory = true # ok\r\n"
            "[module:OldMod]\r\n"
            "can_stash_horses = 1\r\n";
        ParseConfigText(crlfRoot, std::strlen(crlfRoot), rootLayer, ConfigScope::GlobalRoot);
        CHECK(rootLayer.has_enable_log && rootLayer.enable_log);
        CHECK(rootLayer.has_use_list_inventory && rootLayer.use_list_inventory);
        CHECK(!rootLayer.has_can_stash_horses); // stale [module:...] ignored

        const char* crlfMod =
            "\xEF\xBB\xBF"
            "can_stash_horses = 1\r\n"
            "use_dynamic_inventory = 1\r\n";
        ParseConfigText(crlfMod, std::strlen(crlfMod), modLayer, ConfigScope::Module);
        CHECK(modLayer.has_can_stash_horses && modLayer.can_stash_horses);
        CHECK(modLayer.has_use_dynamic_inventory && modLayer.use_dynamic_inventory);
        const InvConfig resolved = ResolveConfig(rootLayer, modLayer);
        CHECK(resolved.enable_log && resolved.use_list_inventory &&
              resolved.use_dynamic_inventory && resolved.can_stash_horses);
    }

    ++g_passed;
    return 0;
}

int TestOverflowAndBoundsSafety() {
    constexpr int32_t kMaxI32 = std::numeric_limits<int32_t>::max();

    // 1) Corrupted V1 save with absurd count MUST fail cleanly without OOM
    {
        TroopDynInv inv;
        int i32Calls = 0;
        const bool okHuge = inv.deserializeAuto(
            [&]() { ++i32Calls; return kSaveMagicV1; },
            []() { return 0xFFFFFFFFU; },
            MockMeta, true);
        CHECK(!okHuge);
        CHECK(i32Calls == 1);

        const bool okJustOver = inv.deserializeAuto(
            []() { return kSaveMagicV1; },
            []() { return kMaxSaveEntriesPerTroop + 1U; },
            MockMeta, false);
        CHECK(!okJustOver);
    }

    // 2) Saturating quantity arithmetic prevents negative-wrap item deletion
    {
        TroopDynInv inv;
        MbTroopEquipment eq{};
        inv.addItems(10, MakeFlags(0, 0), kMaxI32 - 5, MockMeta, true);
        inv.addItems(10, MakeFlags(0, 0), 100, MockMeta, true);
        CHECK(inv.entries.size() == 1);
        CHECK(inv.entries[0].quantity == kMaxI32);

        // 4002 SlotAddQuantity overflow saturates instead of wrapping negative & wiping slot!
        CHECK(op4000::SlotAddQuantity(eq, inv, 10, 50) == kMaxI32);
        CHECK(!inv.entries[0].isEmpty());
        CHECK(inv.entries[0].quantity == kMaxI32);

        // compactAndMerge saturation across two huge entries
        inv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 500});
        inv.compactAndMerge(MockMeta, true);
        CHECK(inv.entries.size() == 1);
        CHECK(inv.entries[0].quantity == kMaxI32);

        // 4003 MoveSlotItem merge saturation
        TroopDynInv inv2;
        inv2.addItems(10, MakeFlags(0, 0), 10, MockMeta, true);
        CHECK(op4000::MoveSlotItem(eq, inv2, 10, eq, inv, 10, 10, false, MockMeta, true) == 10);
        CHECK(inv.entries[0].quantity == kMaxI32);
        CHECK(inv2.getSlot(0).isEmpty());
    }

    // 3) deserializeAuto 0->1 bag-to-unit multiplication overflow saturates
    {
        std::vector<uint32_t> stream = {
            static_cast<uint32_t>(kSaveMagicV1),
            1U,
            50U, // Grain (M = 50)
            0U,  // bag mode (bit 23 clear, byte0 = 0 -> rem = 50)
            static_cast<uint32_t>(kMaxI32 / 10),
        };
        size_t pos = 0;
        TroopDynInv inv;
        CHECK(inv.deserializeAuto(
            [&]() { return static_cast<int32_t>(stream[pos++]); },
            [&]() { return stream[pos++]; },
            MockMeta, true));
        CHECK(inv.entries.size() == 1);
        CHECK(inv.entries[0].quantity == kMaxI32);
    }

    // 4) Out-of-range huge slot indices in setSlot & MoveSlotItem are safely ignored/rejected
    {
        TroopDynInv inv;
        MbTroopEquipment eq{};
        inv.setSlot(kMaxDynamicSlotIndex, 10, 0);
        inv.setSlot(kMaxDynamicSlotIndex + 999999, 10, 0);
        CHECK(inv.entries.empty());

        inv.addItems(10, 0, 2, MockMeta, true);
        CHECK(op4000::MoveSlotItem(eq, inv, 10, eq, inv, kNumEquipSlots + kMaxDynamicSlotIndex, 1, true, MockMeta, true) == -1);
        CHECK(inv.entries.size() == 1 && inv.entries[0].quantity == 2);
    }

    ++g_passed;
    return 0;
}

int TestMoveAndCopyEdgeCases() {
    MbTroopEquipment eqA{};
    TroopDynInv invA;
    eqA.m_items[0] = MbItem{10, MakeFlags(26, 0)};
    eqA.m_items[1] = MbItem{20, MakeFlags(0, 360)};

    // 1) Self-move on valid non-empty equipment slot is safe no-op returning slot
    CHECK(op4000::MoveSlotItem(eqA, invA, 0, eqA, invA, 0, 1, true, MockMeta, true) == 0);
    CHECK(eqA.m_items[0].m_itemKindNo == 10);

    // 1b) Self-move (sameTroop && srcSlot == dstSlot) on empty, negative, or OOB srcSlot MUST return -1
    CHECK(op4000::MoveSlotItem(eqA, invA, 2, eqA, invA, 2, 1, true, MockMeta, true) == -1); // empty equip slot
    CHECK(op4000::MoveSlotItem(eqA, invA, kNumEquipSlots + 0, eqA, invA, kNumEquipSlots + 0, 1, true, MockMeta, true) == -1); // empty inv slot
    CHECK(op4000::MoveSlotItem(eqA, invA, kNumEquipSlots + kMaxDynamicSlotIndex, eqA, invA, kNumEquipSlots + kMaxDynamicSlotIndex, 1, true, MockMeta, true) == -1);
    CHECK(op4000::MoveSlotItem(eqA, invA, -1, eqA, invA, -1, 1, true, MockMeta, true) == -1);
    CHECK(op4000::MoveSlotItem(eqA, invA, -5, eqA, invA, -5, 1, true, MockMeta, true) == -1);

    // 1c) Self-move on an explicit hole inside entries[] also returns -1, while valid inv slot returns dstSlot
    invA.entries.push_back(InvEntry{-1, 0, 0}); // slot 10 (hole)
    invA.entries.push_back(InvEntry{60, 0, 2}); // slot 11 (Velvet x2)
    CHECK(op4000::MoveSlotItem(eqA, invA, kNumEquipSlots + 0, eqA, invA, kNumEquipSlots + 0, 1, true, MockMeta, true) == -1);
    CHECK(op4000::MoveSlotItem(eqA, invA, kNumEquipSlots + 1, eqA, invA, kNumEquipSlots + 1, 1, true, MockMeta, true) == kNumEquipSlots + 1);
    CHECK(invA.getSlot(1).item_id == 60 && invA.getSlot(1).quantity == 2);
    invA.entries.clear();

    // 2) Equip-to-equip displacement returns displaced item to srcInv
    CHECK(op4000::MoveSlotItem(eqA, invA, 0, eqA, invA, 1, 1, true, MockMeta, true) == 1);
    CHECK(!eqA.m_items[0].isValid());
    CHECK(eqA.m_items[1].m_itemKindNo == 10 && eqA.m_items[1].m_itemFlags == MakeFlags(26, 0));
    CHECK(invA.getSlot(0).item_id == 20 && invA.getSlot(0).item_flags == MakeFlags(0, 360));

    // 3) Equip-to-inv swap rejected when target inv slot has quantity > 1
    invA.addItems(60, 0, 4, MockMeta, true); // slot 11: Velvet x4
    CHECK(op4000::MoveSlotItem(eqA, invA, 1, eqA, invA, 11, 1, true, MockMeta, true) == -1);
    CHECK(eqA.m_items[1].m_itemKindNo == 10);
    CHECK(invA.getSlot(1).item_id == 60 && invA.getSlot(1).quantity == 4);

    // 4) Non-mergeable actualMove > 1 into explicit empty slot rejected
    invA.entries.push_back(InvEntry{50, MakeFlags(0, 0), 3}); // artificially stacked non-mergeable under stack=0
    const int32_t grainSlot = kNumEquipSlots + 2;
    CHECK(op4000::MoveSlotItem(eqA, invA, grainSlot, eqA, invA, kNumEquipSlots + 5, 2, true, MockMeta, false) == -1);
    CHECK(invA.getSlot(2).quantity == 3);
    CHECK(invA.getSlot(5).isEmpty());

    // 5) CopyInventory mode 1 self-append (dstInv == srcInv) doubles quantities safely
    TroopDynInv selfInv;
    MbTroopEquipment selfEq{};
    selfInv.addItems(10, 0, 3, MockMeta, true);
    selfInv.addItems(60, 0, 2, MockMeta, true);
    op4000::CopyInventory(selfEq, selfInv, selfEq, selfInv, 1, MockMeta, true);
    CHECK(selfInv.countByItemId(10) == 6);
    CHECK(selfInv.countByItemId(60) == 4);

    ++g_passed;
    return 0;
}

int TestCompactAndSortScaleAndOrder() {
    // Exercise >16-entry hash-indexed compactAndMerge path across holes + mixed mergeable/non-mergeable
    TroopDynInv inv;
    for (int i = 0; i < 20; ++i) {
        inv.entries.push_back(InvEntry{-1, 0, 0}); // scattered holes
        inv.entries.push_back(InvEntry{10, MakeFlags(static_cast<uint8_t>(i % 10), 0), 1});
    }
    // Non-mergeable grain bags (stack=0) interleaved
    inv.entries.push_back(InvEntry{50, MakeFlags(0, 5), 1});
    inv.entries.push_back(InvEntry{50, MakeFlags(0, 5), 1});
    // Additional duplicate of imod=0 sword at end
    inv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 4});

    inv.compactAndMerge(MockMeta, false);
    // 10 distinct sword imods (0..9) in exact first-seen order + 2 separate grain bags = 12 entries
    CHECK(inv.entries.size() == 12);
    CHECK(inv.entries[0].item_id == 10 && inv.entries[0].getModifier() == 0 && inv.entries[0].quantity == 6);
    for (int m = 1; m < 10; ++m) {
        CHECK(inv.entries[static_cast<size_t>(m)].item_id == 10);
        CHECK(inv.entries[static_cast<size_t>(m)].getModifier() == static_cast<uint8_t>(m));
        CHECK(inv.entries[static_cast<size_t>(m)].quantity == 2);
    }
    CHECK(inv.entries[10].item_id == 50 && inv.entries[10].quantity == 1);
    CHECK(inv.entries[11].item_id == 50 && inv.entries[11].quantity == 1);

    // Non-mergeable addItems forward cursor fills scattered holes in order then appends
    TroopDynInv holeInv;
    holeInv.entries = {
        InvEntry{10, 0, 1},
        InvEntry{-1, 0, 0},
        InvEntry{60, 0, 1},
        InvEntry{-1, 0, 0},
    };
    const int32_t last = holeInv.addItems(50, MakeFlags(0, 0), 4, MockMeta, false);
    CHECK(last == 5);
    CHECK(holeInv.entries.size() == 6);
    CHECK(holeInv.entries[1].item_id == 50 && holeInv.entries[1].quantity == 1);
    CHECK(holeInv.entries[3].item_id == 50 && holeInv.entries[3].quantity == 1);
    CHECK(holeInv.entries[4].item_id == 50 && holeInv.entries[4].quantity == 1);
    CHECK(holeInv.entries[5].item_id == 50 && holeInv.entries[5].quantity == 1);

    // sortByValue: descending value, then item_id asc, then item_flags asc
    TroopDynInv sortInv;
    sortInv.addItems(10, MakeFlags(0, 0), 1, MockMeta, false);   // value 300
    sortInv.addItems(60, MakeFlags(0, 0), 2, MockMeta, false);   // value 900
    sortInv.addItems(10, MakeFlags(26, 0), 1, MockMeta, false);  // value 600
    sortInv.addItems(20, MakeFlags(0, 360), 1, MockMeta, false); // value 400
    sortInv.sortByValue(MockMeta, false);
    CHECK(sortInv.entries.size() == 4);
    CHECK(sortInv.entries[0].item_id == 60);
    CHECK(sortInv.entries[1].item_id == 10 && sortInv.entries[1].getModifier() == 26);
    CHECK(sortInv.entries[2].item_id == 20);
    CHECK(sortInv.entries[3].item_id == 10 && sortInv.entries[3].getModifier() == 0);

    ++g_passed;
    return 0;
}

int TestRemoveMigrateAndMetaEdgeCases() {
    // 1) InvEntry::getModifier sanitizes invalid imod >= 43 to 0
    InvEntry badMod{10, MakeFlags(99, 0), 1};
    CHECK(badMod.getModifier() == 0);

    // 2) IsCanonicalFull edge cases: itemId < 0, maxHitPoints == 0
    ItemMeta zeroHpShield{};
    zeroHpShield.itemType = kItemTypeShield;
    zeroHpShield.maxHitPoints = 0;
    CHECK(!IsCanonicalFull(-1, 0, zeroHpShield));
    CHECK(IsCanonicalFull(20, MakeFlags(0, 0), zeroHpShield));
    CHECK(!IsCanonicalFull(20, MakeFlags(0, 1), zeroHpShield));

    // 3) CalcCumulativePackShareDelta edge cases: M == 0, packPrice == 0, delta == 0
    CHECK(CalcCumulativePackShareDelta(0, 1, 0, 50) == 0);
    CHECK(CalcCumulativePackShareDelta(5, 0, 100, 50) == 0);
    CHECK(CalcCumulativePackShareDelta(0, 3, 25, 0) == 75);

    // 4) TradePriceEventCounter::reset
    TradePriceEventCounter ctr;
    CHECK(ctr.recordUnits(50, true, 40, 50) == 0);
    ctr.reset();
    CHECK(ctr.recordUnits(50, true, 10, 50) == 0);

    // 5) Direct removeByItemId & removeByExactKey
    TroopDynInv inv;
    inv.addItems(10, MakeFlags(0, 0), 3, MockMeta, true);
    inv.addItems(10, MakeFlags(26, 0), 2, MockMeta, true);
    CHECK(inv.removeByExactKey(10, MakeFlags(26, 0), 1) == 1);
    CHECK(inv.entries[1].quantity == 1);
    int32_t val = 0;
    CHECK(inv.removeByItemId(10, 4, MockMeta, val) == 4);
    CHECK(val == 3 * 300 + 1 * 600);
    CHECK(inv.countByItemId(10) == 0);
    CHECK(inv.entries.size() == 2 && inv.entries[0].isEmpty() && inv.entries[1].isEmpty());

    ++g_passed;
    return 0;
}

int TestX64PrologueDecoder() {
    // Verify all 60 prologues in src/core/rva.hpp decode cleanly for at least 5 bytes (or exact size if 5B)
    struct PrologEntry {
        const char*    name;
        const uint8_t* bytes;
        size_t         len;
    };
    const PrologEntry kAllPrologs[] = {
        {"WinMain", prolog::WinMain, sizeof(prolog::WinMain)},
        {"mbCoreGame_initialize", prolog::mbCoreGame_initialize, sizeof(prolog::mbCoreGame_initialize)},
        {"mbGame_readTroops", prolog::mbGame_readTroops, sizeof(prolog::mbGame_readTroops)},
        {"mbGame_unload", prolog::mbGame_unload, sizeof(prolog::mbGame_unload)},
        {"mbTroop_readStream", prolog::mbTroop_readStream, sizeof(prolog::mbTroop_readStream)},
        {"mbGame_saveTroops_invLoop", prolog::mbGame_saveTroops_invLoop, sizeof(prolog::mbGame_saveTroops_invLoop)},
        {"mbGame_loadTroops_errorCall", prolog::mbGame_loadTroops_errorCall, sizeof(prolog::mbGame_loadTroops_errorCall)},
        {"mbGame_loadTroops_invLoop", prolog::mbGame_loadTroops_invLoop, sizeof(prolog::mbGame_loadTroops_invLoop)},
        {"mbTroopInventory_clear", prolog::mbTroopInventory_clear, sizeof(prolog::mbTroopInventory_clear)},
        {"mbTroopInventory_getFirstFree", prolog::mbTroopInventory_getFirstFree, sizeof(prolog::mbTroopInventory_getFirstFree)},
        {"mbTroopInventory_compactSort", prolog::mbTroopInventory_compactSort, sizeof(prolog::mbTroopInventory_compactSort)},
        {"mbTroop_getNumInventorySlots", prolog::mbTroop_getNumInventorySlots, sizeof(prolog::mbTroop_getNumInventorySlots)},
        {"mbTroop_getFirstFreeInvSlot", prolog::mbTroop_getFirstFreeInvSlot, sizeof(prolog::mbTroop_getFirstFreeInvSlot)},
        {"mbTroop_setItem", prolog::mbTroop_setItem, sizeof(prolog::mbTroop_setItem)},
        {"mbTroop_unequipItem", prolog::mbTroop_unequipItem, sizeof(prolog::mbTroop_unequipItem)},
        {"mbTroop_unequipItems", prolog::mbTroop_unequipItems, sizeof(prolog::mbTroop_unequipItems)},
        {"mbTroop_equipItems", prolog::mbTroop_equipItems, sizeof(prolog::mbTroop_equipItems)},
        {"mbTroop_equipItemSlot", prolog::mbTroop_equipItemSlot, sizeof(prolog::mbTroop_equipItemSlot)},
        {"mbTroop_findSuitableItem", prolog::mbTroop_findSuitableItem, sizeof(prolog::mbTroop_findSuitableItem)},
        {"mbTroop_sortInventoryByValue", prolog::mbTroop_sortInventoryByValue, sizeof(prolog::mbTroop_sortInventoryByValue)},
        {"mbGame_addItemToPlayer", prolog::mbGame_addItemToPlayer, sizeof(prolog::mbGame_addItemToPlayer)},
        {"mbGame_addItemsToTroop", prolog::mbGame_addItemsToTroop, sizeof(prolog::mbGame_addItemsToTroop)},
        {"mbGame_removeItemsFromTroop", prolog::mbGame_removeItemsFromTroop, sizeof(prolog::mbGame_removeItemsFromTroop)},
        {"mbGame_ensureTroopInvSpace", prolog::mbGame_ensureTroopInvSpace, sizeof(prolog::mbGame_ensureTroopInvSpace)},
        {"mbGame_addMerchandiseToTroop", prolog::mbGame_addMerchandiseToTroop, sizeof(prolog::mbGame_addMerchandiseToTroop)},
        {"mbGame_countItemsOfTroop", prolog::mbGame_countItemsOfTroop, sizeof(prolog::mbGame_countItemsOfTroop)},
        {"mbMission_storeInventory", prolog::mbMission_storeInventory, sizeof(prolog::mbMission_storeInventory)},
        {"mbMission_synchInventory", prolog::mbMission_synchInventory, sizeof(prolog::mbMission_synchInventory)},
        {"mbMission_replaceInventoryItem", prolog::mbMission_replaceInventoryItem, sizeof(prolog::mbMission_replaceInventoryItem)},
        {"mbMetaMission_prepareEvent", prolog::mbMetaMission_prepareEvent, sizeof(prolog::mbMetaMission_prepareEvent)},
        {"mbInventoryWindow_open", prolog::mbInventoryWindow_open, sizeof(prolog::mbInventoryWindow_open)},
        {"mbParty_updateHour_lameLoop", prolog::mbParty_updateHour_lameLoop, sizeof(prolog::mbParty_updateHour_lameLoop)},
        {"mbGame_refillTroops", prolog::mbGame_refillTroops, sizeof(prolog::mbGame_refillTroops)},
        {"mbTroop_refillItems", prolog::mbTroop_refillItems, sizeof(prolog::mbTroop_refillItems)},
        {"mbTroop_dischargeItems", prolog::mbTroop_dischargeItems, sizeof(prolog::mbTroop_dischargeItems)},
        {"mbParty_calculateSpeed_invLoop", prolog::mbParty_calculateSpeed_invLoop, sizeof(prolog::mbParty_calculateSpeed_invLoop)},
        {"mbInvWindow_chestHorseCheck", prolog::mbInvWindow_chestHorseCheck, sizeof(prolog::mbInvWindow_chestHorseCheck)},
        {"mbStatement_execute", prolog::mbStatement_execute, sizeof(prolog::mbStatement_execute)},
        {"mbStatement_executeWSE", prolog::mbStatement_executeWSE, sizeof(prolog::mbStatement_executeWSE)},
        {"mbInventoryWindow_frameMove", prolog::mbInventoryWindow_frameMove, sizeof(prolog::mbInventoryWindow_frameMove)},
        {"mbInventoryWindow_createInvGrid", prolog::mbInventoryWindow_createInvGrid, sizeof(prolog::mbInventoryWindow_createInvGrid)},
        {"mbInventoryWindow_createEquipGrid", prolog::mbInventoryWindow_createEquipGrid, sizeof(prolog::mbInventoryWindow_createEquipGrid)},
        {"mbInventoryWindow_updateGrids", prolog::mbInventoryWindow_updateGrids, sizeof(prolog::mbInventoryWindow_updateGrids)},
        {"mbInventoryWindow_updateInvGrid", prolog::mbInventoryWindow_updateInvGrid, sizeof(prolog::mbInventoryWindow_updateInvGrid)},
        {"mbInventoryWindow_updateEquipGrid", prolog::mbInventoryWindow_updateEquipGrid, sizeof(prolog::mbInventoryWindow_updateEquipGrid)},
        {"mbInventoryWindow_updateArmor", prolog::mbInventoryWindow_updateArmor, sizeof(prolog::mbInventoryWindow_updateArmor)},
        {"mbInventoryWindow_updateGold", prolog::mbInventoryWindow_updateGold, sizeof(prolog::mbInventoryWindow_updateGold)},
        {"mbInventoryWindow_updateGridActions", prolog::mbInventoryWindow_updateGridActions, sizeof(prolog::mbInventoryWindow_updateGridActions)},
        {"mbInventoryWindow_updateItemAction", prolog::mbInventoryWindow_updateItemAction, sizeof(prolog::mbInventoryWindow_updateItemAction)},
        {"mbInventoryWindow_showItemTooltip", prolog::mbInventoryWindow_showItemTooltip, sizeof(prolog::mbInventoryWindow_showItemTooltip)},
        {"mbSlots_set", prolog::mbSlots_set, sizeof(prolog::mbSlots_set)},
        {"CD3DApplication_MsgProc", prolog::CD3DApplication_MsgProc, sizeof(prolog::CD3DApplication_MsgProc)},
        {"CD3DApplication_RestoreDeviceObjects", prolog::CD3DApplication_RestoreDeviceObjects, sizeof(prolog::CD3DApplication_RestoreDeviceObjects)},
        {"CD3DApplication_DeleteDeviceObjects", prolog::CD3DApplication_DeleteDeviceObjects, sizeof(prolog::CD3DApplication_DeleteDeviceObjects)},
        {"rglWindowManager_clear", prolog::rglWindowManager_clear, sizeof(prolog::rglWindowManager_clear)},
        {"rglWindowManager_adjustTooltipFrame", prolog::rglWindowManager_adjustTooltipFrame, sizeof(prolog::rglWindowManager_adjustTooltipFrame)},
        {"WSELuaManager_onSave", prolog::WSELuaManager_onSave, sizeof(prolog::WSELuaManager_onSave)},
        {"WSELuaManager_onLoadSave", prolog::WSELuaManager_onLoadSave, sizeof(prolog::WSELuaManager_onLoadSave)},
        {"mbLoadSaveWindow_frameMove", prolog::mbLoadSaveWindow_frameMove, sizeof(prolog::mbLoadSaveWindow_frameMove)},
    };

    for (const auto& pe : kAllPrologs) {
        size_t pos = 0;
        while (pos < 5 && pos < pe.len) {
            const DecodedX64Insn d = DecodeX64Insn(pe.bytes + pos, pe.len - pos);
            CHECK(!d.invalid && d.len > 0);
            CHECK(!d.isRet && !d.isPadding);
            pos += d.len;
        }
        CHECK(pos >= 5 && pos <= pe.len);
        CHECK(ComputeX64BoundaryLen(pe.bytes, pe.len, 5) == pos);
    }

    // Specific instruction edge cases: RIP-rel, REX.W + 0x66 override, ret & int3 detection
    {
        // cmp byte ptr [rip+disp32], 0 (2nd insn of CD3DApplication_DeleteDeviceObjects)
        const DecodedX64Insn dRip = DecodeX64Insn(prolog::CD3DApplication_DeleteDeviceObjects + 4, 16);
        CHECK(!dRip.invalid && dRip.len == 7 && dRip.isRipRel && dRip.ripDispOff == 2);

        // 66 81 c0 34 12 (add ax, imm16 -> 5 bytes) vs 66 48 81 c0 78 56 34 12 (REX.W overrides 66 -> 8 bytes)
        const uint8_t addAx16[]  = { 0x66, 0x81, 0xC0, 0x34, 0x12 };
        const uint8_t addRax64[] = { 0x66, 0x48, 0x81, 0xC0, 0x78, 0x56, 0x34, 0x12 };
        CHECK(DecodeX64Insn(addAx16, sizeof(addAx16)).len == 5);
        CHECK(DecodeX64Insn(addRax64, sizeof(addRax64)).len == 8);

        const uint8_t retInsn[] = { 0xC3 };
        const uint8_t padInsn[] = { 0xCC };
        CHECK(DecodeX64Insn(retInsn, 1).isRet && !DecodeX64Insn(retInsn, 1).isPadding);
        CHECK(DecodeX64Insn(padInsn, 1).isPadding && !DecodeX64Insn(padInsn, 1).isRet);

        // 0x0F 0x2C (cvttss2si) & 0x0F 0x2D (cvtsi2ss) in rglWindowManager::clear 14-byte path
        const DecodedX64Insn dCvtt = DecodeX64Insn(prolog::rglWindowManager_clear + 10,
                                                   sizeof(prolog::rglWindowManager_clear) - 10);
        CHECK(!dCvtt.invalid && dCvtt.len == 9 && dCvtt.isRipRel && dCvtt.ripDispOff == 5);
        CHECK(ComputeX64BoundaryLen(prolog::rglWindowManager_clear, sizeof(prolog::rglWindowManager_clear), 14) == 19);

        const uint8_t cvtsi[] = { 0xF3, 0x0F, 0x2D, 0xC0 };
        CHECK(!DecodeX64Insn(cvtsi, sizeof(cvtsi)).invalid && DecodeX64Insn(cvtsi, sizeof(cvtsi)).len == 4);

        // ComputeX64BoundaryLen fails closed (returns 0) on invalid/truncated code
        const uint8_t badOp[] = { 0x90, 0x0F, 0x0B, 0x90, 0x90, 0x90 };
        CHECK(ComputeX64BoundaryLen(badOp, sizeof(badOp), 5) == 0);
        CHECK(ComputeX64BoundaryLen(prolog::WinMain, 3, 5) == 0);
        CHECK(ComputeX64BoundaryLen(nullptr, 16, 5) == 0);
    }

    ++g_passed;
    return 0;
}

int TestTroopLootTroop1539() {
    auto baseValFn = [](int32_t itemId) -> int32_t {
        return MockMeta(itemId, 0).value;
    };

    // 1) prob <= 0 exits immediately (skips BOTH Loop 1 and Loop 2, matching 0x1401d73dc)
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcEq.m_items[0] = MbItem{70, MakeFlags(26, 0)}; // kItpAlwaysLoot
        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 0, MockMeta, false, baseValFn,
                              []() -> uint32_t { return 0; },
                              []() -> float { return 0.0f; },
                              nullptr);
        CHECK(dstInv.entries.empty());
    }

    // 2) Loop 1 guaranteed drops:
    //    - srcEquip kItpAlwaysLoot & (kItpUnique | kItpAlwaysLoot) copied unconditionally with original flags
    //    - srcInv unit-stacked consumable kItpAlwaysLoot preserves exact e.quantity (NOT e.quantity * maxAmmo!)
    //    - applyLootModQualityFn MUST NOT run on Loop 1 items
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcEq.m_items[0] = MbItem{70, MakeFlags(26, 0)}; // Balanced Quest Trophy (kItpAlwaysLoot)
        srcEq.m_items[4] = MbItem{71, MakeFlags(18, 0)}; // Reinforced Unique Relic (kItpUnique | kItpAlwaysLoot)
        srcInv.addItems(73, MakeFlags(0, 0), 37, MockMeta, true); // 37 units of Always-Loot Ration (M=50)

        int qualityCalls = 0;
        // Loop 2 picks 0..9 -> all hit either always_loot (skipped) or >= totalWeight (skipped)
        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 100, MockMeta, true, baseValFn,
                              []() -> uint32_t { return 0; },
                              []() -> float { return 0.0f; },
                              [&](MbItem&) { ++qualityCalls; });
        CHECK(qualityCalls == 0);
        CHECK(dstInv.countByItemId(70) == 1);
        CHECK(dstInv.countByItemId(71) == 1);
        CHECK(dstInv.countByItemId(73) == 37); // exact 37, NOT 37*50!
        // Verify original modifiers preserved intact
        CHECK(dstInv.entries[0].item_id == 70 && dstInv.entries[0].item_flags == MakeFlags(26, 0));
        CHECK(dstInv.entries[1].item_id == 71 && dstInv.entries[1].item_flags == MakeFlags(18, 0));
    }

    // 3) Loop 2 sparse troop: denom = max(50, totalWeight) skips empty slots when pick >= totalWeight,
    //    skips kItpUnique-only items, and calls applyLootModQualityFn on random loot hits
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcEq.m_items[0] = MbItem{10, MakeFlags(0, 0)}; // Longsword (weight 1, index 0)
        srcEq.m_items[1] = MbItem{72, MakeFlags(0, 0)}; // Unique Unlootable Sword (weight 1, index 1)
        // totalWeight = 2 -> denom = 50.
        // Feed 10 deterministic draws: [0, 1, 2, 3, 49, 0, 25, 48, 1, 10]
        // Only draws 0 and 5 land on index 0 (Longsword); draws 1 and 8 hit Unique (skipped);
        // draws 2,3,49,25,48,10 are >= totalWeight(2) -> empty slot misses!
        const uint32_t draws[10] = { 0, 1, 2, 3, 49, 0, 25, 48, 1, 10 };
        int drawIdx = 0;
        int qualityCalls = 0;
        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 1000, MockMeta, false, baseValFn,
                              [&]() -> uint32_t { return draws[drawIdx++]; },
                              []() -> float { return 0.0f; },
                              [&](MbItem& it) {
                                  ++qualityCalls;
                                  it.m_itemFlags = MakeFlags(3, 0);
                              });
        CHECK(drawIdx == 10);
        CHECK(qualityCalls == 2);
        CHECK(dstInv.countByItemId(10) == 2);
        CHECK(dstInv.countByItemId(72) == 0);
        CHECK(dstInv.entries.size() == 1 && dstInv.entries[0].item_flags == MakeFlags(3, 0));
    }

    // 4) Loop 2 dense troop (totalWeight > 50): denom scales to totalWeight (no truncation at 50)
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcInv.addItems(10, MakeFlags(0, 0), 60, MockMeta, false); // weight 0..59
        srcInv.addItems(60, MakeFlags(0, 0), 20, MockMeta, false); // weight 60..79 (totalWeight = 80)

        // Draw 75 % 80 == 75 -> hits Velvet (60..79) on every single attempt!
        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 10000, MockMeta, false, baseValFn,
                              []() -> uint32_t { return 75; },
                              []() -> float { return 0.0f; },
                              nullptr);
        CHECK(dstInv.countByItemId(60) == 10);
        CHECK(dstInv.countByItemId(10) == 0);
    }

    // 5) Self-loot (&dstInv == &srcInv) does not invalidate iterators or crash
    {
        MbTroopEquipment srcEq{};
        TroopDynInv selfInv;
        selfInv.addItems(70, MakeFlags(0, 0), 2, MockMeta, false);
        ExecuteTroopLootTroop(srcEq, selfInv, selfInv, 100, MockMeta, false, baseValFn,
                              []() -> uint32_t { return 49; },
                              []() -> float { return 1.0f; },
                              nullptr);
        CHECK(selfInv.countByItemId(70) == 4);
    }

    // 6) Loop 2 unit-stacked consumable in srcInv yields 1 unit per hit (no maxAmmo double-counting)
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcInv.addItems(50, MakeFlags(0, 0), 50, MockMeta, true); // Grain (kItpConsumable, M=50, weight=50)

        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 10000, MockMeta, true, baseValFn,
                              []() -> uint32_t { return 25; },
                              []() -> float { return 0.0f; },
                              nullptr);
        CHECK(dstInv.countByItemId(50) == 10); // 10 unit hits, NOT 10 * 50 = 500!
    }

    // 7) Loop 2 equipped consumable (weight=1 pack) still expands to maxAmmo when stack_consumables_by_unit=1
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcEq.m_items[0] = MbItem{50, MakeFlags(0, 0)}; // 1 equipped pack of Grain (M=50)

        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 10000, MockMeta, true, baseValFn,
                              []() -> uint32_t { return 0; },
                              []() -> float { return 0.0f; },
                              nullptr);
        CHECK(dstInv.countByItemId(50) == 500); // 10 draws hitting slot 0 -> 10 packs of 50
    }

    // 8) Loop 2 ultra-dense troop (denom > 32768) widens to two 15-bit draws so high-weight tail is reachable
    {
        MbTroopEquipment srcEq{};
        TroopDynInv srcInv, dstInv;
        srcInv.addItems(10, MakeFlags(0, 0), 35000, MockMeta, false); // weight 0..34999
        srcInv.addItems(60, MakeFlags(0, 0), 5000, MockMeta, false);  // weight 35000..39999 (totalWeight=40000)

        // (hi=1, lo=3000) -> (1 << 15) | 3000 = 35768 -> lands inside Velvet (35000..39999)
        int callIdx = 0;
        ExecuteTroopLootTroop(srcEq, srcInv, dstInv, 10000, MockMeta, false, baseValFn,
                              [&]() -> uint32_t { return (callIdx++ % 2 == 0) ? 1U : 3000U; },
                              []() -> float { return 0.0f; },
                              nullptr);
        CHECK(callIdx == 20);
        CHECK(dstInv.countByItemId(60) == 10);
        CHECK(dstInv.countByItemId(10) == 0);
    }

    ++g_passed;
    return 0;
}

int TestTriStateSpeedCustomIntsAndGetConfigInt() {
    // 1) Tri-state disable_inventory_speed_penalty parsing: 0/1/2 + false/true + invalid rejection
    {
        ConfigLayer l{};
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = false", 39, l));
        CHECK(l.has_disable_inventory_speed_penalty && l.disable_inventory_speed_penalty == 0);
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = TrUe", 38, l));
        CHECK(l.has_disable_inventory_speed_penalty && l.disable_inventory_speed_penalty == 1);
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = 2", 35, l));
        CHECK(l.has_disable_inventory_speed_penalty && l.disable_inventory_speed_penalty == 2);
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = 0", 35, l));
        CHECK(l.has_disable_inventory_speed_penalty && l.disable_inventory_speed_penalty == 0);
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = 1", 35, l));
        CHECK(l.has_disable_inventory_speed_penalty && l.disable_inventory_speed_penalty == 1);

        // Out-of-range & non-int values must be rejected without clobbering existing value or leaking to customInts
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = -1", 36, l));
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = 3", 35, l));
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = 99", 36, l));
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = 1.5", 37, l));
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = yes", 37, l));
        CHECK(l.disable_inventory_speed_penalty == 1);
        CHECK(l.customInts.empty());

        // Invalid value in same layer must NOT clobber prior valid value; GlobalRoot rejects speed switch
        ConfigLayer rootLayer{}, modLayer{};
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = 2", 35, rootLayer, ConfigScope::GlobalRoot));
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = 2", 35, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("disable_inventory_speed_penalty = 5", 35, modLayer, ConfigScope::Module));
        InvConfig cfg = ResolveConfig(rootLayer, modLayer);
        CHECK(cfg.disable_inventory_speed_penalty == 2);

        // NormalizeConfig clamps direct out-of-range C++ assignments to 0
        cfg.disable_inventory_speed_penalty = -1;
        NormalizeConfig(cfg);
        CHECK(cfg.disable_inventory_speed_penalty == 0);
        cfg.disable_inventory_speed_penalty = 3;
        NormalizeConfig(cfg);
        CHECK(cfg.disable_inventory_speed_penalty == 0);
        cfg.disable_inventory_speed_penalty = 2;
        NormalizeConfig(cfg);
        CHECK(cfg.disable_inventory_speed_penalty == 2);
    }

    // 2) Custom integer keys strictly from <Module>/wse2_inv.ini & non-int filtering
    {
        ConfigLayer rootLayer{};
        CHECK(!ParseConfigKeyValueLine("inv_carry_pack_horse = 999", 26, rootLayer, ConfigScope::GlobalRoot));
        CHECK(!ParseConfigKeyValueLine("shared_key = 20", 15, rootLayer, ConfigScope::GlobalRoot));
        CHECK(rootLayer.customInts.empty());

        ConfigLayer modLayer{};
        // Strings/floats/overflows silently skipped
        CHECK(!ParseConfigKeyValueLine("module_name = Native", 20, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("time_multiplier = 0.25", 22, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("load_resource = textures_face_gen", 33, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("hex_like = 0x10", 15, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("too_big = 2147483648", 20, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("too_small = -2147483649", 23, modLayer, ConfigScope::Module));
        CHECK(!ParseConfigKeyValueLine("bare_minus = -", 14, modLayer, ConfigScope::Module));
        CHECK(modLayer.customInts.empty());

        const char* modIniText =
            "Mod_Only_Key = 100\n"
            "inv_carry_pack_horse = 100\n"
            "Shared_Key = 10\n"
            "Neg_Key = -42\n"
            "Plus_Key = +7\n"
            "Max_I32 = 2147483647\n"
            "Min_I32 = -2147483648\n"
            "Flag_True = true\n"
            "Flag_False = FALSE\n"
            "mod_only_key = 123\n"
            "ignored_float = 3.14\n"
            "ignored_text = hello world\n"
            "disable_inventory_speed_penalty = 2\n"
            "[other_section]\n"
            "other_only = 777\n";

        ParseConfigText(modIniText, std::strlen(modIniText), modLayer, ConfigScope::Module);

        InvConfig cfg = ResolveConfig(rootLayer, modLayer);
        CHECK(cfg.disable_inventory_speed_penalty == 2);
        CHECK(GetConfigInt(cfg, "mod_only_key") == 123);
        CHECK(GetConfigInt(cfg, "MOD_ONLY_KEY") == 123);
        CHECK(GetConfigInt(cfg, "inv_carry_pack_horse") == 100);
        CHECK(GetConfigInt(cfg, "inv carry pack horse") == 100);
        CHECK(GetConfigInt(cfg, "  INV CARRY PACK HORSE\t\r\n") == 100);
        CHECK(GetConfigInt(cfg, "shared_key") == 10);
        CHECK(GetConfigInt(cfg, "neg_key") == -42);
        CHECK(GetConfigInt(cfg, "plus_key") == 7);
        CHECK(GetConfigInt(cfg, "max_i32") == std::numeric_limits<int32_t>::max());
        CHECK(GetConfigInt(cfg, "min_i32") == std::numeric_limits<int32_t>::min());
        CHECK(GetConfigInt(cfg, "flag_true") == 1);
        CHECK(GetConfigInt(cfg, "flag_false", 99) == 0);

        // Skipped non-ints and non-active-section keys fall back to defaultVal
        CHECK(GetConfigInt(cfg, "module_name", -5) == -5);
        CHECK(GetConfigInt(cfg, "time_multiplier", 77) == 77);
        CHECK(GetConfigInt(cfg, "ignored_float", 88) == 88);
        CHECK(GetConfigInt(cfg, "ignored_text", 99) == 99);
        CHECK(GetConfigInt(cfg, "other_only", 42) == 42);
        CHECK(GetConfigInt(cfg, "missing_key") == 0);
        CHECK(GetConfigInt(cfg, "", -1) == -1);
        CHECK(GetConfigInt(cfg, "   \t\r\n  ", -7) == -7);
    }

    // 3) GetConfigInt precedence: normalized built-in switches always win over customInts
    {
        ConfigLayer modLayer{};
        CHECK(ParseConfigKeyValueLine("enable_log = 1", 14, modLayer, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("use_list_inventory = 0", 22, modLayer, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("use_dynamic_inventory = 1", 25, modLayer, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("stack_consumables_by_unit = 1", 29, modLayer, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("can_stash_horses = 1", 20, modLayer, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("disable_inventory_speed_penalty = 2", 35, modLayer, ConfigScope::Module));
        InvConfig cfg = ResolveConfig({}, modLayer);

        // Even if customInts were manually polluted with built-in names, built-in fields win
        cfg.customInts["use_list_inventory"] = 0;
        cfg.customInts["disable_inventory_speed_penalty"] = 99;

        CHECK(GetConfigInt(cfg, "ENABLE_LOG", 0) == 1);
        CHECK(GetConfigInt(cfg, "use_list_inventory", 0) == 1); // normalized from dynamic=1
        CHECK(GetConfigInt(cfg, "Use_List Inventory", 0) == 1);
        CHECK(GetConfigInt(cfg, "use_dynamic_inventory", 0) == 1);
        CHECK(GetConfigInt(cfg, "use dynamic inventory", 0) == 1);
        CHECK(GetConfigInt(cfg, "stack_consumables_by_unit", 0) == 1);
        CHECK(GetConfigInt(cfg, "stack consumables by unit", 0) == 1);
        CHECK(GetConfigInt(cfg, "can_stash_horses", 0) == 1);
        CHECK(GetConfigInt(cfg, "  \tCan Stash Horses\r\n", 0) == 1);
        CHECK(GetConfigInt(cfg, "Disable_Inventory_Speed_Penalty", 0) == 2);
        CHECK(GetConfigInt(cfg, "  DISABLE INVENTORY SPEED PENALTY  ", 0) == 2);

        // Coupled normalization: dynamic=0 forces stack_consumables_by_unit=0
        ConfigLayer m2{};
        CHECK(ParseConfigKeyValueLine("use_dynamic_inventory = 0", 25, m2, ConfigScope::Module));
        CHECK(ParseConfigKeyValueLine("stack_consumables_by_unit = 1", 29, m2, ConfigScope::Module));
        InvConfig cfg2 = ResolveConfig({}, m2);
        CHECK(GetConfigInt(cfg2, "use_dynamic_inventory", 1) == 0);
        CHECK(GetConfigInt(cfg2, "use dynamic inventory", 1) == 0);
        CHECK(GetConfigInt(cfg2, "stack_consumables_by_unit", 1) == 0);
        CHECK(GetConfigInt(cfg2, "stack consumables by unit", 1) == 0);
    }

    ++g_passed;
    return 0;
}

int TestOrderedSlotHelpersDynAndVanilla() {
    // 1. Dynamic reorder: forward, backward, move-to-end, holes preserved, no merge/compact
    {
        TroopDynInv inv;
        inv.entries = {
            InvEntry{10, MakeFlags(0, 0), 1},  // slot 0: A (sword)
            InvEntry{-1, 0, 0},                // slot 1: hole
            InvEntry{20, MakeFlags(0, 360), 1},// slot 2: B (shield)
            InvEntry{10, MakeFlags(0, 0), 1},  // slot 3: C (duplicate sword, unmerged!)
            InvEntry{60, MakeFlags(0, 0), 2},  // slot 4: D (velvet x2)
        };
        const auto snapshot = inv.entries;

        // Forward move: A (slot 0) -> C (slot 3) position => [B, -, C, A, D]
        int32_t newSlot = -1;
        CHECK(ReorderOrderedDynInv(inv, 0, 3, &newSlot) && newSlot == 3);
        CHECK(inv.entries.size() == 5);
        CHECK(inv.entries[0].item_id == 20);
        CHECK(inv.entries[1].isEmpty());
        CHECK(inv.entries[2].item_id == 10);
        CHECK(inv.entries[3].item_id == 10);
        CHECK(inv.entries[4].item_id == 60 && inv.entries[4].quantity == 2);

        // Backward move: D (slot 4) -> B (slot 0) position => [D, -, B, C, A]
        CHECK(ReorderOrderedDynInv(inv, 4, 0, &newSlot) && newSlot == 0);
        CHECK(inv.entries[0].item_id == 60 && inv.entries[0].quantity == 2);
        CHECK(inv.entries[1].isEmpty());
        CHECK(inv.entries[2].item_id == 20);
        CHECK(inv.entries[3].item_id == 10);
        CHECK(inv.entries[4].item_id == 10);

        // Move to end: D (slot 0) -> -1 => [B, -, C, A, D]
        CHECK(ReorderOrderedDynInv(inv, 0, -1, &newSlot) && newSlot == 4);
        CHECK(inv.entries[0].item_id == 20);
        CHECK(inv.entries[1].isEmpty());
        CHECK(inv.entries[4].item_id == 60 && inv.entries[4].quantity == 2);

        // Boundary / no-op cases
        CHECK(!ReorderOrderedDynInv(inv, -1, 0, &newSlot) && newSlot == -1);
        CHECK(!ReorderOrderedDynInv(inv, 1, 0)); // hole
        CHECK(!ReorderOrderedDynInv(inv, 0, 0)); // same slot
        CHECK(!ReorderOrderedDynInv(inv, 4, -1)); // already at end

        // Cancel/Rollback restores exact original order & holes
        inv.entries = snapshot;
        CHECK(inv.entries[0].item_id == 10 && inv.entries[1].isEmpty() && inv.entries[4].item_id == 60);
    }

    // 2. Dynamic non-merge insert + unpack (<= 96 non-consumable) vs keep stacked (consumable / > 96)
    {
        TroopDynInv inv;
        inv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 1}); // slot 0: existing sword

        // Insert 2 identical swords before slot 0 -> unpacks into 2 separate qty=1 entries, never merges!
        CHECK(InsertOrderedDynInv(inv, 10, MakeFlags(0, 0), 2, 0, MockMeta, false) == 2);
        CHECK(inv.entries.size() == 3);
        CHECK(inv.entries[0].item_id == 10 && inv.entries[0].quantity == 1);
        CHECK(inv.entries[1].item_id == 10 && inv.entries[1].quantity == 1);
        CHECK(inv.entries[2].item_id == 10 && inv.entries[2].quantity == 1);

        // Append 2 identical shields at end -> unpacks into 2 separate qty=1 entries
        CHECK(InsertOrderedDynInv(inv, 20, MakeFlags(0, 300), 2, -1, MockMeta, false) == 2);
        CHECK(inv.entries.size() == 5);
        CHECK(inv.entries[3].item_id == 20 && inv.entries[3].item_flags == MakeFlags(0, 300) && inv.entries[3].quantity == 1);
        CHECK(inv.entries[4].item_id == 20 && inv.entries[4].item_flags == MakeFlags(0, 300) && inv.entries[4].quantity == 1);

        // Append 5 unit-stacked Grain (consumable, maxAmmo=50) -> stays 1 unmerged slot with qty=5
        CHECK(InsertOrderedDynInv(inv, 50, MakeFlags(0, 0), 5, -1, MockMeta, true) == 5);
        CHECK(inv.entries.size() == 6);
        CHECK(inv.entries[5].item_id == 50 && inv.entries[5].quantity == 5);

        // Append 3 Arrows (non-consumable ammo quivers) -> unpacks into 3 separate qty=1 queue entries
        CHECK(InsertOrderedDynInv(inv, 40, MakeFlags(0, 0), 3, -1, MockMeta, true) == 3);
        CHECK(inv.entries.size() == 9);
        CHECK(inv.entries[6].item_id == 40 && inv.entries[6].quantity == 1);
        CHECK(inv.entries[7].item_id == 40 && inv.entries[7].quantity == 1);
        CHECK(inv.entries[8].item_id == 40 && inv.entries[8].quantity == 1);

        // Append 97 swords (> kMaxOrderedUnpackCount=96) -> stays 1 unmerged slot with qty=97
        CHECK(InsertOrderedDynInv(inv, 10, MakeFlags(0, 0), 97, -1, MockMeta, false) == 97);
        CHECK(inv.entries.size() == 10);
        CHECK(inv.entries[9].item_id == 10 && inv.entries[9].quantity == 97);

        // Appending another 5 Grain does NOT merge with slot 5!
        CHECK(InsertOrderedDynInv(inv, 50, MakeFlags(0, 0), 5, -1, MockMeta, true) == 5);
        CHECK(inv.entries.size() == 11);
        CHECK(inv.entries[5].item_id == 50 && inv.entries[5].quantity == 5);
        CHECK(inv.entries[10].item_id == 50 && inv.entries[10].quantity == 5);

        // MoveSlotItem with dstNoMerge=true inserts unmerged single-unit slots instead of merging
        MbTroopEquipment eqSrc{}, eqDst{};
        TroopDynInv srcInv, dstInv;
        srcInv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 2});
        dstInv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 1});
        const int32_t landed = op4000::MoveSlotItem(
            eqSrc, srcInv, kNumEquipSlots + 0,
            eqDst, dstInv, -1, 2, false, MockMeta, true, /*dstNoMerge=*/true);
        CHECK(landed == kNumEquipSlots + 1);
        CHECK(dstInv.entries.size() == 3);
        CHECK(dstInv.entries[0].quantity == 1 && dstInv.entries[1].quantity == 1 && dstInv.entries[2].quantity == 1);
    }

    // 3. Vanilla fixed-capacity reorder & insert (dense writeback + trailing clear + capacity rejection)
    {
        MbItem items[5] = {
            MbItem{10, 0},
            MbItem{-1, 0},
            MbItem{20, 1},
            MbItem{30, 2},
            MbItem{-1, 0},
        };
        // Forward move: 10 (idx 0) -> 30 (idx 3) => dense [20, 30, 10, -1, -1], landed at idx 2
        int32_t newVanillaSlot = -1;
        CHECK(ReorderOrderedVanillaInv(items, 5, 0, 3, &newVanillaSlot) && newVanillaSlot == 2);
        CHECK(items[0].m_itemKindNo == 20 && items[1].m_itemKindNo == 30 && items[2].m_itemKindNo == 10);
        CHECK(!items[3].isValid() && !items[4].isValid());

        // Insert before idx 1 (30) -> [20, 40, 30, 10, -1]
        CHECK(InsertOrderedVanillaInv(items, 5, 40, 3, 1, 1) == 1);
        CHECK(items[0].m_itemKindNo == 20 && items[1].m_itemKindNo == 40 && items[2].m_itemKindNo == 30 && items[3].m_itemKindNo == 10);
        CHECK(!items[4].isValid());

        // Capacity overflow safely rejected with zero mutation
        CHECK(InsertOrderedVanillaInv(items, 5, 50, 0, 2, -1) == 0);
        CHECK(items[0].m_itemKindNo == 20 && items[1].m_itemKindNo == 40 && items[2].m_itemKindNo == 30 && items[3].m_itemKindNo == 10);
        CHECK(!items[4].isValid());

        // Fill final slot via append
        CHECK(InsertOrderedVanillaInv(items, 5, 50, 0, 1, -1) == 1);
        CHECK(items[4].m_itemKindNo == 50);

        // Now full: reject append
        CHECK(InsertOrderedVanillaInv(items, 5, 60, 0, 1, -1) == 0);
        CHECK(items[4].m_itemKindNo == 50);
    }

    ++g_passed;
    return 0;
}

int TestCsvTableAndLuaHelpers() {
    CsvTable table;
    CHECK(table.Size() == 0);
    CHECK(table.Find("k_missing") == nullptr);
    CHECK(table.LoadBuffer("") == 0);
    CHECK(table.Size() == 0);
    CHECK(table.LoadBuffer("\xEF\xBB\xBF") == 0);
    CHECK(table.Size() == 0);

    // BOM stripping, CRLF & LF, comments, empty lines, empty keys, missing separator, \n unescape
    const std::string enBuf =
        "\xEF\xBB\xBF"
        "# comment line\r\n"
        "\r\n"
        "no_separator_line\r\n"
        "|empty_key_value\r\n"
        "k_hello|Hello\r\n"
        "k_multi|Line1\\nLine2\\nLine3\n"
        "k_pipe|left|right\r\n"
        "k_only_en|English Only\r\n";
    CHECK(table.LoadBuffer(enBuf) == 4);
    CHECK(table.Size() == 4);
    CHECK(table.Find("k_hello") && *table.Find("k_hello") == "Hello");
    CHECK(table.Find("k_multi") && *table.Find("k_multi") == "Line1\nLine2\nLine3");
    CHECK(table.Find("k_pipe") && *table.Find("k_pipe") == "left|right");
    CHECK(table.Find("k_only_en") && *table.Find("k_only_en") == "English Only");
    CHECK(table.Find("") == nullptr);

    // Overlay merge overrides existing keys and retains missing keys
    const std::string cnsBuf =
        "k_hello|Ni Hao\r\n"
        "k_new|New Entry";
    CHECK(table.LoadBuffer(cnsBuf) == 2);
    CHECK(table.Size() == 5);
    CHECK(*table.Find("k_hello") == "Ni Hao");
    CHECK(*table.Find("k_only_en") == "English Only");
    CHECK(*table.Find("k_new") == "New Entry");
    CHECK(table.LoadBuffer("") == 0);
    CHECK(table.LoadBuffer("\xEF\xBB\xBF") == 0);
    CHECK(table.Size() == 5);

    table.Clear();
    CHECK(table.Size() == 0);
    CHECK(table.Find("k_hello") == nullptr);

    // Safe relative CSV path validation
    CHECK(IsSafeRelativeCsvPath("languages/en/custom.csv"));
    CHECK(IsSafeRelativeCsvPath("lua\\my_plugin\\en\\ui.csv"));
    CHECK(IsSafeRelativeCsvPath("a/b..c/file.csv")); // ".." is not a standalone segment
    CHECK(!IsSafeRelativeCsvPath(""));
    CHECK(!IsSafeRelativeCsvPath("/etc/passwd"));
    CHECK(!IsSafeRelativeCsvPath("\\windows\\win.ini"));
    CHECK(!IsSafeRelativeCsvPath("C:/foo/bar.csv"));
    CHECK(!IsSafeRelativeCsvPath("foo:bar.csv"));
    CHECK(!IsSafeRelativeCsvPath("../secret.csv"));
    CHECK(!IsSafeRelativeCsvPath("a/../b.csv"));
    CHECK(!IsSafeRelativeCsvPath("a/b/.."));
    CHECK(!IsSafeRelativeCsvPath("a\\..\\b.csv"));
    CHECK(!IsSafeRelativeCsvPath(std::string_view("a/b\0c.csv", 9)));

    // NormalizeLuaHandlerName (trim + ASCII lowercase + ' ' -> '_')
    CHECK(NormalizeLuaHandlerName("  My Handler Name\t\r\n") == "my_handler_name");
    CHECK(NormalizeLuaHandlerName("FooBar_123") == "foobar_123");
    CHECK(NormalizeLuaHandlerName("   ") == "");
    CHECK(NormalizeLuaHandlerName("a b  c") == "a_b__c");

    // Transparent CsvTable::Find with non-null-terminated string_view slice
    {
        CsvTable sliceTbl;
        CHECK(sliceTbl.LoadBuffer("alpha|one\r\nbeta|two\r\n") == 2);
        const std::string compound = "prefix_alpha_suffix";
        const std::string_view keySlice(compound.data() + 7, 5);
        const std::string* hit = sliceTbl.Find(keySlice);
        CHECK(hit != nullptr && *hit == "one");
    }

    ++g_passed;
    return 0;
}

int TestM1EngineeringFixes() {
    constexpr int32_t kMaxI32 = std::numeric_limits<int32_t>::max();
    constexpr int32_t kMinI32 = std::numeric_limits<int32_t>::min();

    // 1) SlotAddQuantity on equipment slot with INT32_MAX / INT32_MIN (no signed overflow UB)
    {
        MbTroopEquipment eq{};
        TroopDynInv inv;
        eq.m_items[0] = MbItem{10, MakeFlags(0, 0)};
        CHECK(op4000::SlotAddQuantity(eq, inv, 0, kMaxI32) == 1);
        CHECK(eq.m_items[0].isValid());
        CHECK(op4000::SlotAddQuantity(eq, inv, 0, kMinI32) == 0);
        CHECK(!eq.m_items[0].isValid());
    }

    // 2) CopyInventory self-copy modes 0 and 2 still compact & merge in-place
    {
        MbTroopEquipment selfEq{};
        TroopDynInv selfInv;
        selfEq.m_items[0] = MbItem{10, MakeFlags(0, 0)};
        selfInv.entries = {
            InvEntry{-1, 0, 0},
            InvEntry{10, MakeFlags(0, 0), 2},
            InvEntry{-1, 0, 0},
            InvEntry{10, MakeFlags(0, 0), 3},
        };
        op4000::CopyInventory(selfEq, selfInv, selfEq, selfInv, 0, MockMeta, false);
        CHECK(selfInv.entries.size() == 1 && selfInv.entries[0].quantity == 5);

        selfInv.entries.push_back(InvEntry{-1, 0, 0});
        selfInv.entries.push_back(InvEntry{10, MakeFlags(0, 0), 4});
        op4000::CopyInventory(selfEq, selfInv, selfEq, selfInv, 2, MockMeta, false);
        CHECK(selfInv.entries.size() == 1 && selfInv.entries[0].quantity == 9);
        CHECK(selfEq.m_items[0].m_itemKindNo == 10);
    }

    // 3) Widened int64_t arithmetic in CalcCumulativePackShareDelta, TradePriceEventCounter,
    //    countByItemId, removeByItemId, RemoveItemsFromTroopStorage
    {
        CHECK(CalcCumulativePackShareDelta(kMaxI32 - 10, 20, 100, 50) >= 0);
        CHECK(CalcCumulativePackShareDelta(0, 1000000, 5000, 1) == kMaxI32);

        TradePriceEventCounter ctr;
        CHECK(ctr.recordUnits(50, true, kMaxI32, 50) == kMaxI32 / 50);
        CHECK(ctr.recordUnits(50, true, kMaxI32, 50) > 0);

        TroopDynInv big;
        big.entries.push_back(InvEntry{70, MakeFlags(0, 0), kMaxI32 - 1});
        big.entries.push_back(InvEntry{70, MakeFlags(0, 0), 100});
        CHECK(big.countByItemId(70) == kMaxI32);

        int32_t outVal = 0;
        CHECK(big.removeByItemId(70, 1000000, MockMeta, outVal) == 1000000);
        CHECK(outVal == kMaxI32);

        MbTroopEquipment eq{};
        eq.m_items[0] = MbItem{70, MakeFlags(0, 0)};
        CHECK(RemoveItemsFromTroopStorage(big, eq, 70, 1000000, MockMeta, outVal) == 1000000);
        CHECK(outVal == kMaxI32);
    }

    // 4) ParseConfigText skips stale [module:...] sections and keeps flat lines / [global]
    {
        const char* ini =
            "use_list_inventory = 1\n"
            "[module:Test Mod]\n"
            "can_stash_horses = 1\n"
            "[global]\n"
            "enable_log = 1\n";
        ConfigLayer layer{};
        ParseConfigText(ini, std::strlen(ini), layer, ConfigScope::GlobalRoot);
        CHECK(layer.has_use_list_inventory && layer.use_list_inventory);
        CHECK(!layer.has_can_stash_horses);
        CHECK(layer.has_enable_log && layer.enable_log);
    }

    // 5) compactAndMerge / serializeV1 / addItems / InsertOrderedDynInv hard cap enforcement
    {
        TroopDynInv capped;
        // Single non-mergeable entry with bogus huge quantity cannot OOM-expand past kMaxSaveEntriesPerTroop
        capped.entries.push_back(InvEntry{50, MakeFlags(0, 0), static_cast<int32_t>(kMaxSaveEntriesPerTroop + 5U)});
        capped.compactAndMerge(MockMeta, false);
        CHECK(capped.entries.size() == kMaxSaveEntriesPerTroop);

        // Even if entries somehow holds > kMaxSaveEntriesPerTroop mergeable entries, serializeV1 matches header count & emitted records
        capped.entries.push_back(InvEntry{50, MakeFlags(0, 1), 1});
        std::vector<uint32_t> stream;
        stream.reserve(2U + kMaxSaveEntriesPerTroop * 3U);
        capped.serializeV1(
            [&](int32_t v) { stream.push_back(static_cast<uint32_t>(v)); },
            [&](uint32_t v) { stream.push_back(v); },
            MockMeta, false);
        CHECK(static_cast<int32_t>(stream[0]) == kSaveMagicV1);
        CHECK(stream[1] == kMaxSaveEntriesPerTroop);
        CHECK(stream.size() == 2U + static_cast<size_t>(stream[1]) * 3U);

        // addItems and InsertOrderedDynInv respect kMaxDynamicSlotIndex
        CHECK(capped.addItems(50, MakeFlags(0, 2), 3, MockMeta, false) == -1);
        CHECK(InsertOrderedDynInv(capped, 50, MakeFlags(0, 2), 1, -1, MockMeta, false) == 0);
        CHECK(capped.entries.size() == static_cast<size_t>(kMaxDynamicSlotIndex));
    }

    // 6) O(N) deserializeAuto scaling on 20,000 non-mergeable entries
    {
        TroopDynInv src;
        constexpr uint32_t kScaleN = 20000U;
        src.entries.reserve(kScaleN);
        for (uint32_t i = 0; i < kScaleN; ++i) {
            src.entries.push_back(InvEntry{50, MakeFlags(static_cast<uint8_t>(i % kImodMaxCount), i & 0xFFU), 1});
        }
        std::vector<uint32_t> stream;
        stream.reserve(2U + kScaleN * 3U);
        src.serializeV1(
            [&](int32_t v) { stream.push_back(static_cast<uint32_t>(v)); },
            [&](uint32_t v) { stream.push_back(v); },
            MockMeta, false);
        CHECK(stream.size() == 2U + kScaleN * 3U);

        TroopDynInv dst;
        size_t pos = 0;
        const bool ok = dst.deserializeAuto(
            [&]() { return static_cast<int32_t>(stream[pos++]); },
            [&]() { return stream[pos++]; },
            MockMeta, false);
        CHECK(ok);
        CHECK(pos == stream.size());
        CHECK(dst.entries.size() == kScaleN);
        CHECK(dst.entries.front().item_id == 50 && dst.entries.front().quantity == 1 &&
              dst.entries.front().item_flags == MakeFlags(0, 0));
        CHECK(dst.entries.back().item_id == 50 && dst.entries.back().quantity == 1 &&
              dst.entries.back().item_flags == MakeFlags(static_cast<uint8_t>((kScaleN - 1U) % kImodMaxCount),
                                                         (kScaleN - 1U) & 0xFFU));
    }

    ++g_passed;
    return 0;
}

} // namespace

int main() {
    if (TestConfigResolutionAndCoupling() != 0) return 1;
    if (TestCanonicalFullAndMergeRules() != 0) return 1;
    if (TestConsumableUnitPricingAndWeight() != 0) return 1;
    if (TestThreeAntiMinefieldInvariants() != 0) return 1;
    if (TestSaveLoadAndLegacyMigration() != 0) return 1;
    if (TestOpcodes4000To4005() != 0) return 1;
    if (TestSaveLoadConsumableCrossToggle() != 0) return 1;
    if (TestFindSuitableItemDualBranch() != 0) return 1;
    if (TestPlayerRefillItemsFilter() != 0) return 1;
    if (TestMissionReplaceAmmoByte0Matching() != 0) return 1;
    if (TestOpcode1531Reg0And1539LootConstants() != 0) return 1;
    if (TestConfigEdgeCases() != 0) return 1;
    if (TestTriStateSpeedCustomIntsAndGetConfigInt() != 0) return 1;
    if (TestOverflowAndBoundsSafety() != 0) return 1;
    if (TestMoveAndCopyEdgeCases() != 0) return 1;
    if (TestCompactAndSortScaleAndOrder() != 0) return 1;
    if (TestRemoveMigrateAndMetaEdgeCases() != 0) return 1;
    if (TestX64PrologueDecoder() != 0) return 1;
    if (TestTroopLootTroop1539() != 0) return 1;
    if (TestOrderedSlotHelpersDynAndVanilla() != 0) return 1;
    if (TestCsvTableAndLuaHelpers() != 0) return 1;
    if (TestM1EngineeringFixes() != 0) return 1;

    std::printf("[test_inv_core] All %d test suites PASSED!\n", g_passed);
    return 0;
}
