#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace wse2inv {

// Item types (mbItemKind::m_properties & 0xFF)
constexpr uint8_t kItemTypeHorse       = 0x01;
constexpr uint8_t kItemTypeOneHanded   = 0x02;
constexpr uint8_t kItemTypeTwoHanded   = 0x03;
constexpr uint8_t kItemTypePolearm     = 0x04;
constexpr uint8_t kItemTypeArrows      = 0x05;
constexpr uint8_t kItemTypeBolts       = 0x06;
constexpr uint8_t kItemTypeShield      = 0x07;
constexpr uint8_t kItemTypeBow         = 0x08;
constexpr uint8_t kItemTypeCrossbow    = 0x09;
constexpr uint8_t kItemTypeThrown      = 0x0A;
constexpr uint8_t kItemTypeGoods       = 0x0B;
constexpr uint8_t kItemTypeHeadArmor   = 0x0C;
constexpr uint8_t kItemTypeBodyArmor   = 0x0D;
constexpr uint8_t kItemTypeFootArmor   = 0x0E;
constexpr uint8_t kItemTypeHandArmor   = 0x0F;
constexpr uint8_t kItemTypePistol      = 0x10;
constexpr uint8_t kItemTypeMusket      = 0x11;
constexpr uint8_t kItemTypeBullets     = 0x12;
constexpr uint8_t kItemTypeAnimal      = 0x13;
constexpr uint8_t kItemTypeBook        = 0x14;

// Item property flags (mbItemKind::m_properties)
constexpr uint64_t kItpUnique          = 0x00001000ULL;
constexpr uint64_t kItpAlwaysLoot      = 0x00002000ULL;
constexpr uint64_t kItpMerchandise     = 0x00010000ULL;
constexpr uint64_t kItpFood            = 0x00080000ULL;
constexpr uint64_t kItpTwoHanded       = 0x00200000ULL;
constexpr uint64_t kItpConsumable      = 0x02000000ULL; // bit 25
constexpr uint64_t kItpCantUseHorseback= 0x10000000ULL; // bit 28
constexpr uint64_t kItpCouchable       = 0x80000000ULL; // bit 31
constexpr uint64_t kItpNoPlayerRefill  = 0x400000000ULL; // bit 34: skipped by mbTroop::refillItems when player

// Item capabilities (mbItemKind::m_capabilities)
// Polearm slash capabilities ONLY — strictly EXCLUDING itcf_overswing_spear (0x20000000000000ULL)!
constexpr uint64_t kItcfOverswingPolearm      = 0x0000000000000200ULL;
constexpr uint64_t kItcfSlashrightPolearm     = 0x0000000000000400ULL;
constexpr uint64_t kItcfSlashleftPolearm      = 0x0000000000000800ULL;
constexpr uint64_t kItcfHorsebackSlashPolearm = 0x0010000000000000ULL;
constexpr uint64_t kItcfPolearmSlashMask      =
    kItcfOverswingPolearm | kItcfSlashrightPolearm | kItcfSlashleftPolearm | kItcfHorsebackSlashPolearm;
constexpr uint64_t kItcfOverswingSpear        = 0x0020000000000000ULL;

// Damage types decoded via (raw >> 8) & 3
constexpr uint8_t kDamageTypeCut       = 0;
constexpr uint8_t kDamageTypePierce    = 1;
constexpr uint8_t kDamageTypeBlunt     = 2;

// 0-based verified skill indices in g_skills (stride 0xE0)
constexpr int32_t kSkillTrade          = 0;
constexpr int32_t kSkillInvManagement  = 12;
constexpr int32_t kSkillRiding         = 24;
constexpr int32_t kSkillShield         = 26;
constexpr int32_t kSkillPowerDraw      = 33;
constexpr int32_t kSkillPowerThrow     = 34;

// Modifiers
constexpr uint8_t kImodLame            = 30;
constexpr uint8_t kImodMaxCount        = 43; // 0..42

// Inventory / Equipment slot counts
constexpr int32_t kNumEquipSlots       = 10; // 0..9
constexpr int32_t kVanillaMaxInvSlots  = 96; // 0..95 (script slots 10..105)
constexpr int32_t kDynamicFreeBuffer   = 16; // Invariant 2: always >= 16 free slots

// Inventory window modes (mbInventoryWindow::m_mode)
constexpr int32_t kInvModeView         = 0;
constexpr int32_t kInvModeLoot         = 1;
constexpr int32_t kInvModeTrade        = 2;
constexpr int32_t kInvModeChest        = 3;
constexpr int32_t kInvModeEquipOther   = 4;

// Mission flags
constexpr uint32_t kMtfBattleMode      = 0x00000002U;
constexpr uint32_t kMtfSynchInventory  = 0x00010000U;

// Exact 8-byte mbItem
struct MbItem {
    int32_t  m_itemKindNo = -1;
    uint32_t m_itemFlags  = 0;

    bool isValid() const { return m_itemKindNo >= 0; }
    uint8_t getModifierRaw() const {
        const uint8_t m = static_cast<uint8_t>((m_itemFlags >> 24) & 0xFFU);
        return (m < kImodMaxCount) ? m : 0U;
    }
    uint32_t getLow24() const { return m_itemFlags & 0x00FFFFFFU; }
    uint8_t getConsumedAmmo() const { return static_cast<uint8_t>(m_itemFlags & 0xFFU); }
    uint16_t getHitPointsRaw() const { return static_cast<uint16_t>(m_itemFlags & 0xFFFFU); }

    uint64_t exactKey64() const {
        return (static_cast<uint64_t>(static_cast<uint32_t>(m_itemKindNo)) << 32) |
               static_cast<uint64_t>(m_itemFlags);
    }
};
static_assert(sizeof(MbItem) == 8, "MbItem must be 8 bytes");

// Exact 0x300-byte mbTroopInventory
struct MbTroopInventory {
    MbItem m_items[kVanillaMaxInvSlots];
};
static_assert(sizeof(MbTroopInventory) == 0x300, "MbTroopInventory must be 0x300 bytes");

// Exact 0x50-byte mbTroopEquipment
struct MbTroopEquipment {
    MbItem m_items[kNumEquipSlots];
};
static_assert(sizeof(MbTroopEquipment) == 0x50, "MbTroopEquipment must be 0x50 bytes");

// Exact 0x48-byte rglString (WSE2 x64)
struct RglString {
    int32_t  m_unk0;           // +0x00
    uint32_t m_pad04;          // +0x04
    char*    m_buffer;         // +0x08
    int32_t  m_capacity;       // +0x10
    int32_t  m_length;         // +0x14
    char     m_staticBuffer[48]; // +0x18..+0x47

    const char* c_str() const { return m_buffer ? m_buffer : ""; }
    int32_t length() const { return m_length; }
};
static_assert(sizeof(RglString) == 0x48, "RglString must be 0x48 bytes");
static_assert(offsetof(RglString, m_buffer) == 0x08, "RglString::m_buffer offset");
static_assert(offsetof(RglString, m_length) == 0x14, "RglString::m_length offset");
static_assert(offsetof(RglString, m_staticBuffer) == 0x18, "RglString::m_staticBuffer offset");

// Exact 0x110-byte mbStatement
struct MbStatement {
    uint32_t m_opcode;         // +0x000
    int32_t  m_numOperands;    // +0x004
    int64_t  m_operands[32];   // +0x008
    int32_t  m_endStatement;   // +0x108
    uint32_t m_pad10c;         // +0x10c
};
static_assert(sizeof(MbStatement) == 0x110, "MbStatement must be 0x110 bytes");

// Exact 0x98-byte mbItemModifier accessor view (g_itemModifiers)
struct MbItemModifier {
    static constexpr size_t kStride = 0x98;
    uint8_t raw[kStride];

    float priceFactor() const { return *reinterpret_cast<const float*>(raw + 0x90); }
    float rarity() const { return *reinterpret_cast<const float*>(raw + 0x94); }
};
static_assert(sizeof(MbItemModifier) == 0x98, "MbItemModifier must be 0x98 bytes");

// Exact 0x770-byte mbItemKind accessor view
struct MbItemKind {
    static constexpr size_t kStride = 0x770;
    uint8_t raw[kStride];

    const RglString& pluralName() const { return *reinterpret_cast<const RglString*>(raw + 0x000); }
    const RglString& name() const { return *reinterpret_cast<const RglString*>(raw + 0x048); }
    const RglString& id() const { return *reinterpret_cast<const RglString*>(raw + 0x090); }
    int32_t  numFactions() const { return *reinterpret_cast<const int32_t*>(raw + 0x118); }
    const int32_t* factions() const { return reinterpret_cast<const int32_t*>(raw + 0x0d8); }
    uint64_t properties() const { return *reinterpret_cast<const uint64_t*>(raw + 0x6c0); }
    uint64_t capabilities() const { return *reinterpret_cast<const uint64_t*>(raw + 0x6c8); }
    uint8_t  itemType() const { return static_cast<uint8_t>(properties() & 0xFFU); }
    int32_t  value() const { return *reinterpret_cast<const int32_t*>(raw + 0x6d0); }
    int32_t  hitPoints() const { return *reinterpret_cast<const int32_t*>(raw + 0x6e0); }
    int32_t  difficulty() const { return *reinterpret_cast<const int32_t*>(raw + 0x6e4); }
    int32_t  speedRating() const { return *reinterpret_cast<const int32_t*>(raw + 0x6e8); }
    int32_t  missileSpeed() const { return *reinterpret_cast<const int32_t*>(raw + 0x6ec); }
    int32_t  headArmor() const { return *reinterpret_cast<const int32_t*>(raw + 0x6f0); }
    int32_t  bodyArmor() const { return *reinterpret_cast<const int32_t*>(raw + 0x6f4); }
    int32_t  legArmor() const { return *reinterpret_cast<const int32_t*>(raw + 0x6f8); }
    float    weight() const { return *reinterpret_cast<const float*>(raw + 0x6fc); }
    int32_t  weaponLength() const { return *reinterpret_cast<const int32_t*>(raw + 0x700); }
    int32_t  maxAmmo() const { return *reinterpret_cast<const int32_t*>(raw + 0x704); }
    int32_t  thrustDamageRaw() const { return *reinterpret_cast<const int32_t*>(raw + 0x708); }
    int32_t  swingDamageRaw() const { return *reinterpret_cast<const int32_t*>(raw + 0x70c); }
    int32_t  abundance() const { return *reinterpret_cast<const int32_t*>(raw + 0x714); }
    float    abundanceFactor() const { return *reinterpret_cast<const float*>(raw + 0x718); }

    static int32_t decodeDamageVal(int32_t rawDmg) { return rawDmg & 0xFF; }
    static uint8_t decodeDamageType(int32_t rawDmg) { return static_cast<uint8_t>((rawDmg >> 8) & 3); }
};
static_assert(sizeof(MbItemKind) == 0x770, "MbItemKind must be 0x770 bytes");

// Exact 0xa28-byte mbTroop accessor view
struct MbTroop {
    static constexpr size_t kStride = 0xa28;
    uint8_t raw[kStride];

    const RglString& name() const { return *reinterpret_cast<const RglString*>(raw + 0x008); }
    uint64_t flags() const { return *reinterpret_cast<const uint64_t*>(raw + 0x128); }
    bool     isHero() const { return (flags() & 0x10ULL) != 0; }
    int32_t  attribute(int32_t idx) const {
        if (idx < 0 || idx >= 4) return 0;
        return reinterpret_cast<const int32_t*>(raw + 0x140)[idx];
    }
    int32_t  skillLevel(int32_t skillIdx) const {
        if (skillIdx < 0 || skillIdx >= 48) return 0;
        const uint32_t word = reinterpret_cast<const uint32_t*>(raw + 0x150)[skillIdx >> 3];
        return static_cast<int32_t>((word >> ((skillIdx & 7) << 2)) & 0xFU);
    }
    int32_t  level() const { return *reinterpret_cast<const int32_t*>(raw + 0x198); }
    int32_t& gold() { return *reinterpret_cast<int32_t*>(raw + 0x4a0); }
    int32_t  gold() const { return *reinterpret_cast<const int32_t*>(raw + 0x4a0); }

    MbTroopInventory& inventory() { return *reinterpret_cast<MbTroopInventory*>(raw + 0x1a0); }
    const MbTroopInventory& inventory() const { return *reinterpret_cast<const MbTroopInventory*>(raw + 0x1a0); }

    MbTroopEquipment& equipment() { return *reinterpret_cast<MbTroopEquipment*>(raw + 0x9b8); }
    const MbTroopEquipment& equipment() const { return *reinterpret_cast<const MbTroopEquipment*>(raw + 0x9b8); }
};
static_assert(sizeof(MbTroop) == 0xa28, "MbTroop must be 0xa28 bytes");

// Exact 0x1c-byte mbPartyStack
struct MbPartyStack {
    int32_t  m_numTroops;      // +0x00
    int32_t  m_troopNo;        // +0x04
    uint32_t m_flags;          // +0x08 (bit 0 = pmf_is_prisoner)
    uint32_t m_unk0c;          // +0x0c
    int32_t  m_numWounded;     // +0x10
    uint32_t m_unk14;          // +0x14
    uint32_t m_unk18;          // +0x18

    bool isPrisoner() const { return (m_flags & 1U) != 0; }
};
static_assert(sizeof(MbPartyStack) == 0x1c, "MbPartyStack must be 0x1c bytes");

// Partial mbParty accessor view (stride 0x5810)
struct MbParty {
    static constexpr size_t kStride = 0x5810;
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    int32_t             no() const { return field<int32_t>(0x00c); }
    const MbPartyStack* stacks() const { return field<const MbPartyStack*>(0x160); }
    int32_t             numStacks() const { return field<int32_t>(0x178); }
};

// Partial mbGame accessor view
struct MbGame {
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    int32_t  mainPartyNo() const { return field<int32_t>(0x418); }
    int32_t& playerTroopNo() { return field<int32_t>(0x42c); }
    int32_t  playerTroopNo() const { return field<int32_t>(0x42c); }
    int32_t  tempTroopNo() const { return field<int32_t>(0x430); }
    void*    partiesHashVector() { return reinterpret_cast<uint8_t*>(this) + 0x4f8; }
    MbTroop* troops() const { return field<MbTroop*>(0x13e70); }
    int32_t  numTroops() const { return field<int32_t>(0x13e78); }
    uint8_t  showPlayerItemGainMessage() const { return field<uint8_t>(0x13e98); }
    float    merchantQuality() const { return field<float>(0x13e9c); }
    int32_t  lootTroopNo() const { return field<int32_t>(0x13fd8); }

    MbTroop* getTroopSafe(int32_t troopNo) const {
        MbTroop* arr = troops();
        const int32_t n = numTroops();
        if (!arr || troopNo < 0 || troopNo >= n) return nullptr;
        return &arr[troopNo];
    }

    int32_t resolveTroopNo(const MbTroop* ptr) const {
        const MbTroop* arr = troops();
        const int32_t n = numTroops();
        if (!arr || !ptr || n <= 0) return -1;
        const uintptr_t base = reinterpret_cast<uintptr_t>(arr);
        const uintptr_t p    = reinterpret_cast<uintptr_t>(ptr);
        const uintptr_t end  = base + static_cast<uintptr_t>(n) * MbTroop::kStride;
        if (p < base || p >= end) return -1;
        const uintptr_t diff = p - base;
        if ((diff % MbTroop::kStride) != 0) return -1;
        return static_cast<int32_t>(diff / MbTroop::kStride);
    }
};

// Partial mbMission accessor view
struct MbMission {
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    int32_t           playerHorseAgentNo() const { return field<int32_t>(0xc4); }
    MbTroopInventory& startingInventory() { return field<MbTroopInventory>(0xc8); }
    MbTroopEquipment& startingEquipment() { return field<MbTroopEquipment>(0x3c8); }
    uint32_t          flags() const { return field<uint32_t>(0xa4d0); }
};

// RGL Vector types
struct RglVector2 {
    float x = 0.0f;
    float y = 0.0f;
};
static_assert(sizeof(RglVector2) == 8, "RglVector2 must be 8 bytes");

struct RglVector4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};
static_assert(sizeof(RglVector4) == 16, "RglVector4 must be 16 bytes");

// Forward declarations for RGL UI / DX9 types (verified runtime sizes from mb_warband_wse2_x64.exe)
struct RglMesh;
struct RglMaterial;
struct RglTexture;
struct RglMetaMesh;
struct RglContainerWidget;
struct RglScrollableWidget;
struct RglScrollbarWidget;
struct RglSliderWidget;
struct RglTextBoxWidget;
struct RglSimpleButtonWidget;

// RGL Widget state bits (m_stateFlags @ +0xd8)
constexpr uint32_t kWidgetStateMouseMove  = 0x00001U;
constexpr uint32_t kWidgetStateHoverEnter = 0x00002U;
constexpr uint32_t kWidgetStateHoverLeave = 0x00004U;
constexpr uint32_t kWidgetStateLmbUp      = 0x00008U;
constexpr uint32_t kWidgetStateLmbDown    = 0x00010U;
constexpr uint32_t kWidgetStateRmbUp      = 0x00020U;
constexpr uint32_t kWidgetStateRmbDown    = 0x00040U;
constexpr uint32_t kWidgetStateKeyInput   = 0x01000U;
constexpr uint32_t kWidgetStateTriggered  = 0x10000U;

// RGL Text flags (verified against mb_warband_wse2_x64.exe)
constexpr uint32_t kTextFlagButtonVCenter  = 0x00000001U;
constexpr uint32_t kTextFlagAutoHeight     = 0x00000002U;
constexpr uint32_t kTextFlagLeftAlign      = 0x00000004U;
constexpr uint32_t kTextFlagRightAlign     = 0x00000008U;
constexpr uint32_t kTextFlagCenterAlign    = 0x00000010U;
constexpr uint32_t kTextFlagMultiline      = 0x00000100U;
constexpr uint32_t kTextFlagVerticalCenter = 0x00001000U;
constexpr uint32_t kTextFlagSingleLine     = 0x00004000U;
constexpr uint32_t kTextFlagSideMargin     = 0x00010000U; // rglFont::makeTextMesh 0.25*textSize.x inner margin (tf_with_outline)

// Verified rglWidget view (runtime size 0x288)
struct RglWidget {
    void** vtbl;

    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    uint32_t&           stateFlags() { return field<uint32_t>(0x0d8); }
    RglVector2&         scale() { return field<RglVector2>(0x14c); }
    const RglVector2&   absPos() const { return field<RglVector2>(0x154); }
    RglVector2&         relPos() { return field<RglVector2>(0x15c); }
    const RglVector2&   upperRight() const { return field<RglVector2>(0x164); }
    const RglVector2&   lowerLeft() const { return field<RglVector2>(0x16c); }
    uint32_t&           flags() { return field<uint32_t>(0x174); } // bit0=hidden, bit1=disabled
    RglMesh**           meshes() { return &field<RglMesh*>(0x178); }
    bool*               meshesInUse() { return &field<bool>(0x1d0); }
    bool                highlighted() const { return field<bool>(0x1db); }
    RglString&          textRef() { return field<RglString>(0x1e8); }
    const RglString&    textRef() const { return field<RglString>(0x1e8); }
    RglVector2&         textPosition() { return field<RglVector2>(0x230); }
    const RglVector2&   textPosition() const { return field<RglVector2>(0x230); }
    RglVector2&         textSize() { return field<RglVector2>(0x23c); }
    const RglVector2&   textSize() const { return field<RglVector2>(0x23c); }
    uint32_t&           textFlags() { return field<uint32_t>(0x248); }
    uint32_t            textFlags() const { return field<uint32_t>(0x248); }
    uint32_t&           textColor() { return field<uint32_t>(0x24c); }
    uint32_t&           textHighlightColor() { return field<uint32_t>(0x250); }
    int32_t&            intValue() { return field<int32_t>(0x268); }
    int32_t&            intValueMin() { return field<int32_t>(0x26c); }
    int32_t&            intValueMax() { return field<int32_t>(0x270); }
    float&              floatValue() { return field<float>(0x274); }
    float&              floatValueMin() { return field<float>(0x278); }
    float&              floatValueMax() { return field<float>(0x27c); }
    float&              zOffset() { return field<float>(0x280); }

    bool isHidden() const { return (field<uint32_t>(0x174) & 1U) != 0; }
    bool isDisabled() const { return (field<uint32_t>(0x174) & 2U) != 0; }

    // Verified vtable wrappers
    void setTooltipText(const RglString& s, bool centered = false) {
        using Fn = void(*)(RglWidget*, const RglString*, bool);
        reinterpret_cast<Fn>(vtbl[0x020 / 8])(this, &s, centered);
    }
    void setIntValue(int32_t v) {
        using Fn = void(*)(RglWidget*, int32_t);
        reinterpret_cast<Fn>(vtbl[0x078 / 8])(this, v);
    }
    int32_t getIntValue() {
        using Fn = int32_t(*)(RglWidget*);
        return reinterpret_cast<Fn>(vtbl[0x080 / 8])(this);
    }
    void setFloatValue(float v) {
        using Fn = void(*)(RglWidget*, float);
        reinterpret_cast<Fn>(vtbl[0x098 / 8])(this, v);
    }
    float getFloatValue() {
        using Fn = float(*)(RglWidget*);
        return reinterpret_cast<Fn>(vtbl[0x0a0 / 8])(this);
    }
    bool hasState(uint32_t mask) {
        using Fn = bool(*)(RglWidget*, uint32_t);
        return reinterpret_cast<Fn>(vtbl[0x0a8 / 8])(this, mask);
    }
    void clearStates() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x0b0 / 8])(this);
    }
    bool checkState(uint32_t mask) {
        using Fn = bool(*)(RglWidget*, uint32_t);
        return reinterpret_cast<Fn>(vtbl[0x0b8 / 8])(this, mask);
    }
    void setUpperRight(const RglVector2& v) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x0f0 / 8])(this, &v);
    }
    void setLowerLeft(const RglVector2& v) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x0f8 / 8])(this, &v);
    }
    void setTextSize(const RglVector2& v) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x100 / 8])(this, &v);
    }
    void setTextPosition(const RglVector2& v) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x108 / 8])(this, &v);
    }
    void setTextFlags(uint32_t f) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x110 / 8])(this, f);
    }
    void setMesh(int32_t slot, RglMesh* m) {
        using Fn = void(*)(RglWidget*, int32_t, RglMesh*);
        reinterpret_cast<Fn>(vtbl[0x130 / 8])(this, slot, m);
    }
    void loseFocus() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x168 / 8])(this);
    }
    void obtainFocus() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x170 / 8])(this);
    }
    RglVector2 updateTextMesh() {
        RglVector2 out{};
        using Fn = RglVector2*(*)(RglWidget*, RglVector2*);
        (void)reinterpret_cast<Fn>(vtbl[0x178 / 8])(this, &out);
        return out;
    }
    void setTextColor(uint32_t argb) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x188 / 8])(this, argb);
    }
    void setTextHighlightColor(uint32_t argb) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x190 / 8])(this, argb);
    }
    void setText(const RglString& s) {
        // Returns RglVector2 via MSVC x64 hidden sret pointer in rdx.
        RglVector2 out{};
        using Fn = RglVector2*(*)(RglWidget*, RglVector2*, const RglString*);
        (void)reinterpret_cast<Fn>(vtbl[0x1a0 / 8])(this, &out, &s);
    }
    void hide() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x1c0 / 8])(this);
    }
    void show() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x1c8 / 8])(this);
    }
    void disable() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x1d0 / 8])(this);
    }
    void enable() {
        using Fn = void(*)(RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x1d8 / 8])(this);
    }
    void setPosition(const RglVector2& pos) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x1f8 / 8])(this, &pos);
    }
    void setScale(const RglVector2& sc) {
        using Fn = void(*)(RglWidget*, const RglVector2*);
        reinterpret_cast<Fn>(vtbl[0x200 / 8])(this, &sc);
    }
    void setColorAlpha(uint32_t argb) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x208 / 8])(this, argb);
    }
    void setColor(uint32_t rgb) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x210 / 8])(this, rgb);
    }
    void setAlpha(uint32_t a) {
        using Fn = void(*)(RglWidget*, uint32_t);
        reinterpret_cast<Fn>(vtbl[0x218 / 8])(this, a);
    }
};

struct RglContainerWidget : RglWidget {
    RglWidget** childrenBegin() const { return field<RglWidget**>(0x2d0); }
    RglWidget** childrenEnd() const { return field<RglWidget**>(0x2d8); }

    void clearChildren() {
        using Fn = void(*)(RglContainerWidget*);
        reinterpret_cast<Fn>(vtbl[0x238 / 8])(this);
    }
    void addChild(RglWidget* child) {
        using Fn = void(*)(RglContainerWidget*, RglWidget*);
        reinterpret_cast<Fn>(vtbl[0x240 / 8])(this, child);
    }
    void removeChild(RglWidget* child, bool destroy = false) {
        using Fn = void(*)(RglContainerWidget*, RglWidget*, bool);
        reinterpret_cast<Fn>(vtbl[0x250 / 8])(this, child, destroy);
    }
};

struct RglScrollbarWidget : RglWidget {
    int32_t direction() const { return field<int32_t>(0x440); }     // 0=horiz, 1=vert
    float   handleLength() const { return field<float>(0x444); }    // m_range (updated by setHandleSize)
    float   handleRatio() const { return field<float>(0x448); }     // m_handleSize

    void setHandleSize(float s) {
        using Fn = void(*)(RglScrollbarWidget*, float);
        reinterpret_cast<Fn>(vtbl[0x238 / 8])(this, s);
    }
};

struct RglScrollableWidget : RglContainerWidget {
    RglScrollbarWidget* vScrollbar() const { return field<RglScrollbarWidget*>(0x790); }
    RglContainerWidget* scrollPlate() const { return field<RglContainerWidget*>(0x7a0); }
};

struct RglSliderWidget : RglWidget {
    float& range() { return field<float>(0x28c); }
};

struct RglTextBoxWidget : RglWidget {
    bool&    mouseInside() { return field<bool>(0x2a0); }
    bool&    focused() { return field<bool>(0x2a1); }
    bool&    clearOnFirstClick() { return field<bool>(0x2a2); }
    int32_t& maxLength() { return field<int32_t>(0x2a4); }
    bool&    isNumeric() { return field<bool>(0x2a8); }
};

struct RglSimpleButtonWidget : RglWidget {
    int32_t& buttonState() { return field<int32_t>(0x288); }
    bool&    isDown() { return field<bool>(0x290); }
    int32_t& buttonFlags() { return field<int32_t>(0x294); }
};

// Verified rglWindowManager view (size 0xf6c0)
struct RglWindowManager {
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    RglVector2 cursorPos() const { return field<RglVector2>(0x0020); }
    RglMesh*&  tooltipMesh() { return field<RglMesh*>(0x0d10); }
    RglMesh*   tooltipMesh() const { return field<RglMesh*>(0x0d10); }
    RglString* tooltipLines() { return &field<RglString>(0x1098); }
    bool*      tooltipCentered() { return &field<bool>(0x2718); }
    float*     tooltipFontSizes() { return &field<float>(0x2768); }
    uint32_t*  tooltipColors() { return &field<uint32_t>(0x28a8); }
    int32_t&   tooltipCurLine() { return field<int32_t>(0x29e8); }
    int32_t    tooltipCurLine() const { return field<int32_t>(0x29e8); }
    uint8_t*   tooltipFrameMeshRaw() { return reinterpret_cast<uint8_t*>(this) + 0x29f8; }
    RglMesh*&  tooltipFrameCornerMesh(int i) { return field<RglMesh*>(0x2d60 + i * 8); }
    uint32_t&  tooltipBorderColor() { return field<uint32_t>(0x347c); }
    uint32_t&  tooltipBgColor() { return field<uint32_t>(0x3480); }
    RglVector2& tooltipPosition() { return field<RglVector2>(0x3488); }
    float&     tooltipScale() { return field<float>(0x3490); }
    bool&      typing() { return field<bool>(0x34b0); }
    bool       typing() const { return field<bool>(0x34b0); }
    int32_t&   scrollAmount() { return field<int32_t>(0x34b4); }
    int32_t    scrollAmount() const { return field<int32_t>(0x34b4); }
};

// Verified rglInputManager view (size 0xca0)
struct RglInputManager {
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    bool keyDown(uint32_t code) const {
        if (code >= 256) return false;
        return reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(this) + 0x0018)[code] != 0;
    }
    bool keyPrevDown(uint32_t code) const {
        if (code >= 256) return false;
        return reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(this) + 0x0418)[code] != 0;
    }
    bool keyClicked(uint32_t code) const { return keyDown(code) && !keyPrevDown(code); }
    bool keyReleased(uint32_t code) const { return !keyDown(code) && keyPrevDown(code); }
};

// DirectInput / RGL key codes (verified in mb_warband_wse2_x64.exe)
constexpr uint32_t kKeyEsc         = 0x01;
constexpr uint32_t kKeyQ           = 0x10;
constexpr uint32_t kKeyE           = 0x12;
constexpr uint32_t kKeyReturn      = 0x1C;
constexpr uint32_t kKeyLCtrl       = 0x1D;
constexpr uint32_t kKeyLShift      = 0x2A;
constexpr uint32_t kKeyV           = 0x2F;
constexpr uint32_t kKeyRShift      = 0x36;
constexpr uint32_t kKeyLAlt        = 0x38;
constexpr uint32_t kKeyNumpadEnter = 0x9C;
constexpr uint32_t kKeyRCtrl       = 0x9D;
constexpr uint32_t kKeyRAlt        = 0xB8;
constexpr uint32_t kKeyUp          = 0xC8;
constexpr uint32_t kKeyDown        = 0xD0;
constexpr uint32_t kKeyLmb         = 0xE0;
constexpr uint32_t kKeyRmb         = 0xE1;

// Verified mbInventoryWindow accessor view (size 0xed8)
struct MbInventoryWindow {
    template <typename T>
    T& field(size_t off) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(this) + off); }
    template <typename T>
    const T& field(size_t off) const { return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + off); }

    int32_t&               mode() { return field<int32_t>(0x0008); }
    int32_t&               object2() { return field<int32_t>(0x0010); }
    int32_t&               otherTroopNo() { return field<int32_t>(0x0014); }
    int32_t&               sourceWindowNo() { return field<int32_t>(0x0018); }
    RglContainerWidget*&   invGridWidget(int idx) { return field<RglContainerWidget*>(0x0068 + idx * 8); }
    RglScrollableWidget*&  scrollableWidget(int idx) { return field<RglScrollableWidget*>(0x0078 + idx * 8); }
    RglContainerWidget*&   equipGridWidget(int idx) { return field<RglContainerWidget*>(0x0088 + idx * 8); }
    RglWidget*&            goldWidget(int idx) { return field<RglWidget*>(0x0098 + idx * 8); }
    RglWidget*&            nameWidget(int idx) { return field<RglWidget*>(0x00a8 + idx * 8); }
    RglWidget*&            hingeWidget(int idx) { return field<RglWidget*>(0x00b8 + idx * 8); }
    uint32_t&              invFlags(int grid, int slot) {
        return field<uint32_t>(0x06d8 + (grid * kVanillaMaxInvSlots + slot) * 4);
    }
    int32_t&               invPrices(int grid, int slot) {
        return field<int32_t>(0x09d8 + (grid * kVanillaMaxInvSlots + slot) * 4);
    }
    int32_t&               numInventoryGrids() { return field<int32_t>(0x0cd8); }
    int32_t&               numEquipmentGrids() { return field<int32_t>(0x0cdc); }
    RglContainerWidget*&   popupWidget() { return field<RglContainerWidget*>(0x0ce0); }
    RglWidget*&            equipSlotWidget(int grid, int slot) {
        return field<RglWidget*>(0x0ce8 + (grid * 10 + slot) * 8);
    }
    uint32_t&              equipFlags(int grid, int slot) {
        return field<uint32_t>(0x0d88 + (grid * 10 + slot) * 4);
    }
    int32_t&               equipPrices(int grid, int slot) {
        return field<int32_t>(0x0dd8 + (grid * 10 + slot) * 4);
    }
    RglWidget*&            totalCostWidget() { return field<RglWidget*>(0x0e28); }
    RglWidget*&            armorRatingWidget(int idx) {
        return field<RglWidget*>(0x0e30 + idx * 8);
    }
    RglWidget*&            armorRatingWidget(int grid, int idx) {
        return field<RglWidget*>(0x0e30 + (grid * 4 + idx) * 8);
    }
    RglWidget*&            charButtonWidget(int idx) { return field<RglWidget*>(0x0e70 + idx * 8); }
    RglWidget*&            charShadowWidget(int idx) { return field<RglWidget*>(0x0e80 + idx * 8); }
    int32_t&               totalCost() { return field<int32_t>(0x0e90); }
    RglSimpleButtonWidget*& leaveButtonWidget() { return field<RglSimpleButtonWidget*>(0x0e98); }
    RglSimpleButtonWidget*& leaveButton() { return field<RglSimpleButtonWidget*>(0x0e98); }
    int32_t&               draggingItem() { return field<int32_t>(0x0ea0); }
    MbItem&                draggedItem() { return field<MbItem>(0x0ea4); }
    bool&                  draggedItemIsBorrowed() { return field<bool>(0x0eac); }
    int32_t&               draggedItemPrice() { return field<int32_t>(0x0eb0); }
    int32_t&               draggedSourceGridType() { return field<int32_t>(0x0eb4); }
    int32_t&               notEnoughMoneyResult() { return field<int32_t>(0x0eb8); }
    int32_t&               dumpQuestionResult() { return field<int32_t>(0x0ebc); }
    bool&                  isMainPartyTroop() { return field<bool>(0x0ec0); }
    int32_t&               charRotation(int idx) { return field<int32_t>(0x0ec4 + idx * 4); }
    RglWidget*&            equipPanelBgWidget() { return field<RglWidget*>(0x0ed0); }
};

// Exact 0xb0-byte mbScript entry inside mbScriptManager
struct MbScript {
    static constexpr size_t kStride = 0xb0;
    static constexpr size_t kStatementBlockOffset = 0x50;
    RglString m_id;                    // +0x00..+0x47
    uint8_t   m_pad48[0x08];           // +0x48..+0x4f (float m_interval + padding)
    uint8_t   m_statementBlock[0x60];  // +0x50..+0xaf (mbStatementBlock)

    void* statementBlock() { return m_statementBlock; }
    const void* statementBlock() const { return m_statementBlock; }
};
static_assert(sizeof(MbScript) == 0xb0, "MbScript must be 0xb0 bytes");
static_assert(offsetof(MbScript, m_statementBlock) == 0x50, "MbScript::m_statementBlock offset");

struct MbScriptManager {
    MbScript* m_scripts;       // +0x00
    int32_t   m_numScripts;    // +0x08
};

// rglStream virtual call helpers
struct RglStream {
    void** vtbl;

    void writeUInt32(const uint32_t& v) {
        using Fn = void(*)(RglStream*, const uint32_t*);
        reinterpret_cast<Fn>(vtbl[0x28 / sizeof(void*)])(this, &v);
    }
    void writeInt32(const int32_t& v) {
        using Fn = void(*)(RglStream*, const int32_t*);
        reinterpret_cast<Fn>(vtbl[0x30 / sizeof(void*)])(this, &v);
    }
    void readUInt32(uint32_t& out) {
        using Fn = void(*)(RglStream*, uint32_t*);
        reinterpret_cast<Fn>(vtbl[0x78 / sizeof(void*)])(this, &out);
    }
    void readInt32(int32_t& out) {
        using Fn = void(*)(RglStream*, int32_t*);
        reinterpret_cast<Fn>(vtbl[0x80 / sizeof(void*)])(this, &out);
    }
};

// Item category helpers matching WSE2 binary bitmasks
inline bool IsOrChargesAmmoType(uint8_t itemType) {
    switch (itemType) {
        case kItemTypeArrows:
        case kItemTypeBolts:
        case kItemTypeCrossbow:
        case kItemTypeThrown:
        case kItemTypePistol:
        case kItemTypeMusket:
        case kItemTypeBullets:
            return true;
        default:
            return false;
    }
}

inline bool ProvidesAmmoType(uint8_t itemType) {
    return itemType <= 18 && ((0x40460U >> itemType) & 1U) != 0;
}

inline bool UsesHitPointsLow16Type(uint8_t itemType) {
    return itemType == kItemTypeHorse || itemType == kItemTypeShield || itemType == kItemTypeAnimal;
}

} // namespace wse2inv
