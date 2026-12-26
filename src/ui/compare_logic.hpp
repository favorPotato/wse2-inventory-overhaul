#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/game_types.hpp"

namespace wse2inv {

// ---------------------------------------------------------------------------
// Improved Tacheng Single-Card Equipment Comparison Matcher (Spec 4.4)
// ---------------------------------------------------------------------------

enum class PolearmSubClass : int32_t {
    None         = 0,
    Couchable    = 1,
    SlashPolearm = 2,
    ThrustSpear  = 3,
};

struct ItemCompareSpec {
    int32_t     itemId           = -1;
    uint32_t    itemFlags        = 0;
    uint8_t     itemType         = 0;
    uint64_t    properties       = 0;
    uint64_t    capabilities     = 0;
    int32_t     headArmor        = 0;
    int32_t     bodyArmor        = 0; // also shield resistance / horse armor
    int32_t     legArmor         = 0;
    int32_t     hitPoints        = 0; // shield HP / horse HP
    int32_t     speedRating      = 0; // weapon speed / horse speed
    int32_t     missileSpeed     = 0; // bow/xbow/thrown shot speed / horse maneuver
    int32_t     weaponLength     = 0; // weapon reach / shield size
    int32_t     maxAmmo          = 0;
    int32_t     swingDamage      = 0;
    uint8_t     swingDamageType  = 0;
    int32_t     thrustDamage     = 0; // melee thrust / ranged & ammo damage / horse charge
    uint8_t     thrustDamageType = 0;
    float       weight           = 0.0f;
    std::string displayName;

    bool isValid() const { return itemId >= 0; }
};

bool            IsPureBluntWeapon(const ItemCompareSpec& spec);
PolearmSubClass ClassifyPolearmSubClass(const ItemCompareSpec& spec);
bool            AreWeaponsSameSubClass(const ItemCompareSpec& a, const ItemCompareSpec& b);
bool            IsBroadWeaponFamilyCompatible(const ItemCompareSpec& a, const ItemCompareSpec& b);

// Returns equipped slot index (0..8) to compare against, or -1 if no comparable item equipped.
int32_t FindCompareTargetSlot(const ItemCompareSpec& hoverSpec,
                              const ItemCompareSpec equipped[9],
                              int32_t selectedWeaponSlot);

struct CompareDeltaRow {
    enum class StatKind : int32_t {
        HeadArmor = 0,
        BodyArmor,
        LegArmor,
        SwingDamage,
        ThrustDamage,
        RangedDamage,
        ThrowDamage,
        SpeedRating,
        WeaponLength,
        MissileSpeed,
        HitPoints,
        MaxAmmo,
        HorseArmor,
        HorseSpeed,
        HorseManeuver,
        HorseCharge,
        ShieldResistance,
        ShieldSize,
        Weight,
    };

    StatKind kind          = StatKind::HeadArmor;
    int32_t  intDelta      = 0;
    float    floatDelta    = 0.0f;
    bool     isFloat       = false;
    bool     lowerIsBetter = false;

    bool isImprovement() const {
        const float v = isFloat ? floatDelta : static_cast<float>(intDelta);
        return lowerIsBetter ? (v < -0.001f) : (v > 0.001f);
    }
    bool isRegression() const {
        const float v = isFloat ? floatDelta : static_cast<float>(intDelta);
        return lowerIsBetter ? (v > 0.001f) : (v < -0.001f);
    }
};

std::vector<CompareDeltaRow> ComputeCompareDeltas(const ItemCompareSpec& hoverSpec,
                                                  const ItemCompareSpec& equippedSpec);

} // namespace wse2inv
