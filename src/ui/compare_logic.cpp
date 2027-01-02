#include "ui/compare_logic.hpp"

#include <cmath>

namespace wse2inv {

bool IsPureBluntWeapon(const ItemCompareSpec& spec) {
    const int32_t sw = spec.swingDamage;
    const int32_t th = spec.thrustDamage;
    if (sw <= 0 && th <= 0) return false;
    const bool swOk = (sw == 0) || (spec.swingDamageType == kDamageTypeBlunt);
    const bool thOk = (th == 0) || (spec.thrustDamageType == kDamageTypeBlunt);
    return swOk && thOk;
}

PolearmSubClass ClassifyPolearmSubClass(const ItemCompareSpec& spec) {
    if (spec.itemType != kItemTypePolearm) return PolearmSubClass::None;
    if ((spec.properties & kItpCouchable) != 0ULL) {
        return PolearmSubClass::Couchable;
    }
    // Strictly exclude itcf_overswing_spear (0x20000000000000ULL)!
    if (spec.swingDamage > 0 && (spec.capabilities & kItcfPolearmSlashMask) != 0ULL) {
        return PolearmSubClass::SlashPolearm;
    }
    return PolearmSubClass::ThrustSpear;
}

bool AreWeaponsSameSubClass(const ItemCompareSpec& a, const ItemCompareSpec& b) {
    if (!a.isValid() || !b.isValid()) return false;
    // 1. Exact item_type must match (explicitly does NOT split on itp_cant_use_on_horseback!)
    if (a.itemType != b.itemType) return false;

    // 2. Pure blunt isolation (mace/prisoner club vs lethal blade)
    if (IsPureBluntWeapon(a) != IsPureBluntWeapon(b)) return false;

    // 3. Two-handed isolation (bastard 1H/2H vs pure 2H, shieldable spear vs pure 2H polearm)
    const bool a2h = (a.properties & kItpTwoHanded) != 0ULL;
    const bool b2h = (b.properties & kItpTwoHanded) != 0ULL;
    if (a2h != b2h) return false;

    // 4. Polearm 3-way split (Couchable vs SlashPolearm vs ThrustSpear)
    if (a.itemType == kItemTypePolearm) {
        if (ClassifyPolearmSubClass(a) != ClassifyPolearmSubClass(b)) return false;
    }
    return true;
}

namespace {
int BroadWeaponFamily(uint8_t t) {
    switch (t) {
        case kItemTypeOneHanded:
        case kItemTypeTwoHanded:
        case kItemTypePolearm:
            return 1; // Melee
        case kItemTypeBow:
        case kItemTypeCrossbow:
        case kItemTypeThrown:
        case kItemTypePistol:
        case kItemTypeMusket:
            return 2; // Ranged
        case kItemTypeArrows:
        case kItemTypeBolts:
        case kItemTypeBullets:
            return 3; // Ammo
        case kItemTypeShield:
            return 4; // Shield
        default:
            return 0;
    }
}
} // namespace

bool IsBroadWeaponFamilyCompatible(const ItemCompareSpec& a, const ItemCompareSpec& b) {
    if (!a.isValid() || !b.isValid()) return false;
    if (AreWeaponsSameSubClass(a, b)) return true;
    const int fa = BroadWeaponFamily(a.itemType);
    const int fb = BroadWeaponFamily(b.itemType);
    return fa != 0 && fa == fb;
}

int32_t FindCompareTargetSlot(const ItemCompareSpec& hoverSpec,
                              const ItemCompareSpec equipped[9],
                              int32_t selectedWeaponSlot) {
    if (!hoverSpec.isValid()) return -1;

    // Armor 4..7 & Mount 8: strict 1-to-1 matching
    switch (hoverSpec.itemType) {
        case kItemTypeHeadArmor: return equipped[4].isValid() ? 4 : -1;
        case kItemTypeBodyArmor: return equipped[5].isValid() ? 5 : -1;
        case kItemTypeFootArmor: return equipped[6].isValid() ? 6 : -1;
        case kItemTypeHandArmor: return equipped[7].isValid() ? 7 : -1;
        case kItemTypeHorse:     return equipped[8].isValid() ? 8 : -1;
        default: break;
    }

    if (BroadWeaponFamily(hoverSpec.itemType) == 0) return -1;

    // Weapon/Shield/Ammo 0..3:
    // Priority 1: explicit selected weapon slot anchor (if compatible)
    if (selectedWeaponSlot >= 0 && selectedWeaponSlot <= 3 &&
        equipped[selectedWeaponSlot].isValid() &&
        IsBroadWeaponFamilyCompatible(hoverSpec, equipped[selectedWeaponSlot])) {
        return selectedWeaponSlot;
    }

    // Priority 2: first slot in 0..3 matching exact weapon/equipment subclass
    for (int32_t s = 0; s <= 3; ++s) {
        if (equipped[s].isValid() && AreWeaponsSameSubClass(hoverSpec, equipped[s])) {
            return s;
        }
    }
    return -1;
}

std::vector<CompareDeltaRow> ComputeCompareDeltas(const ItemCompareSpec& h,
                                                  const ItemCompareSpec& eq) {
    std::vector<CompareDeltaRow> out;
    if (!h.isValid() || !eq.isValid()) return out;

    auto pushInt = [&](CompareDeltaRow::StatKind kind, int32_t hv, int32_t ev, bool lowerBetter = false) {
        const int32_t d = hv - ev;
        if (d != 0) {
            CompareDeltaRow r{};
            r.kind = kind;
            r.intDelta = d;
            r.isFloat = false;
            r.lowerIsBetter = lowerBetter;
            out.push_back(r);
        }
    };

    auto pushWeight = [&]() {
        const float d = h.weight - eq.weight;
        if (std::fabs(d) >= 0.05f) {
            CompareDeltaRow r{};
            r.kind = CompareDeltaRow::StatKind::Weight;
            r.floatDelta = d;
            r.isFloat = true;
            r.lowerIsBetter = true; // lighter gear is better
            out.push_back(r);
        }
    };

    switch (h.itemType) {
        case kItemTypeHeadArmor:
        case kItemTypeBodyArmor:
        case kItemTypeFootArmor:
        case kItemTypeHandArmor:
            pushInt(CompareDeltaRow::StatKind::HeadArmor, h.headArmor, eq.headArmor);
            pushInt(CompareDeltaRow::StatKind::BodyArmor, h.bodyArmor, eq.bodyArmor);
            pushInt(CompareDeltaRow::StatKind::LegArmor,  h.legArmor,  eq.legArmor);
            pushWeight();
            break;

        case kItemTypeHorse:
            pushInt(CompareDeltaRow::StatKind::HorseArmor,    h.bodyArmor,   eq.bodyArmor);
            pushInt(CompareDeltaRow::StatKind::HorseSpeed,    h.speedRating, eq.speedRating);
            pushInt(CompareDeltaRow::StatKind::HorseManeuver, h.missileSpeed,eq.missileSpeed);
            pushInt(CompareDeltaRow::StatKind::HorseCharge,   h.thrustDamage,eq.thrustDamage);
            pushInt(CompareDeltaRow::StatKind::HitPoints,     h.hitPoints,   eq.hitPoints);
            break;

        case kItemTypeShield:
            pushInt(CompareDeltaRow::StatKind::HitPoints,        h.hitPoints,    eq.hitPoints);
            pushInt(CompareDeltaRow::StatKind::ShieldResistance, h.bodyArmor,    eq.bodyArmor);
            pushInt(CompareDeltaRow::StatKind::ShieldSize,       h.weaponLength, eq.weaponLength);
            pushInt(CompareDeltaRow::StatKind::SpeedRating,      h.speedRating,  eq.speedRating);
            pushWeight();
            break;

        case kItemTypeArrows:
        case kItemTypeBolts:
        case kItemTypeBullets:
            pushInt(CompareDeltaRow::StatKind::RangedDamage, h.thrustDamage, eq.thrustDamage);
            if (h.maxAmmo > 0 && eq.maxAmmo > 0) {
                pushInt(CompareDeltaRow::StatKind::MaxAmmo,  h.maxAmmo,      eq.maxAmmo);
            }
            pushWeight();
            break;

        case kItemTypeBow:
        case kItemTypeCrossbow:
        case kItemTypePistol:
        case kItemTypeMusket:
            pushInt(CompareDeltaRow::StatKind::RangedDamage, h.thrustDamage, eq.thrustDamage);
            pushInt(CompareDeltaRow::StatKind::SpeedRating,  h.speedRating,  eq.speedRating);
            pushInt(CompareDeltaRow::StatKind::MissileSpeed, h.missileSpeed, eq.missileSpeed);
            pushWeight();
            break;

        case kItemTypeThrown:
            pushInt(CompareDeltaRow::StatKind::ThrowDamage,  h.thrustDamage, eq.thrustDamage);
            pushInt(CompareDeltaRow::StatKind::SpeedRating,  h.speedRating,  eq.speedRating);
            pushInt(CompareDeltaRow::StatKind::MissileSpeed, h.missileSpeed, eq.missileSpeed);
            if (eq.itemType == kItemTypeThrown && h.maxAmmo > 0 && eq.maxAmmo > 0) {
                pushInt(CompareDeltaRow::StatKind::MaxAmmo,  h.maxAmmo,      eq.maxAmmo);
            }
            pushWeight();
            break;

        case kItemTypeOneHanded:
        case kItemTypeTwoHanded:
        case kItemTypePolearm:
            if (h.swingDamage > 0 || eq.swingDamage > 0) {
                pushInt(CompareDeltaRow::StatKind::SwingDamage, h.swingDamage, eq.swingDamage);
            }
            if (h.thrustDamage > 0 || eq.thrustDamage > 0) {
                pushInt(CompareDeltaRow::StatKind::ThrustDamage, h.thrustDamage, eq.thrustDamage);
            }
            pushInt(CompareDeltaRow::StatKind::SpeedRating,  h.speedRating,  eq.speedRating);
            pushInt(CompareDeltaRow::StatKind::WeaponLength, h.weaponLength, eq.weaponLength);
            pushWeight();
            break;

        default:
            break;
    }

    return out;
}

} // namespace wse2inv
