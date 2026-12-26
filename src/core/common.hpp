#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "core/rva.hpp"
#include "core/game_types.hpp"

namespace wse2inv {

extern uintptr_t g_gameBase;
extern HMODULE   g_selfModule;

template <typename T>
inline T GamePtr(uintptr_t offset) {
    return reinterpret_cast<T>(g_gameBase + offset);
}

inline MbGame* GetGame() {
    if (!g_gameBase) return nullptr;
    return *GamePtr<MbGame**>(rva::g_game);
}

inline MbMission* GetMission() {
    if (!g_gameBase) return nullptr;
    return *GamePtr<MbMission**>(rva::g_mission);
}

inline MbItemKind* GetItemKinds() {
    if (!g_gameBase) return nullptr;
    return *GamePtr<MbItemKind**>(rva::g_itemKinds);
}

inline int32_t GetNumItemKinds() {
    if (!g_gameBase) return 0;
    return *GamePtr<int32_t*>(rva::g_numItemKinds);
}

inline MbItemKind* GetItemKindSafe(int32_t itemKindNo) {
    MbItemKind* arr = GetItemKinds();
    const int32_t n = GetNumItemKinds();
    if (!arr || itemKindNo < 0 || itemKindNo >= n) return nullptr;
    return &arr[itemKindNo];
}

// Engine helper wrappers
inline void CallItemInitializeFlags(MbItem* item) {
    using Fn = void(*)(MbItem*);
    GamePtr<Fn>(rva::mbItem_initializeFlags)(item);
}

inline int32_t CallItemGetMaxHitPoints(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getMaxHitPoints)(item);
}

inline int32_t CallItemGetMaxAmmo(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getMaxAmmo)(item);
}

inline int32_t CallItemGetRemainingAmmo(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getRemainingAmmo)(item);
}

inline void CallItemSetAmmo(MbItem* item, int32_t amount) {
    using Fn = void(*)(MbItem*, int32_t);
    GamePtr<Fn>(rva::mbItem_setAmmo)(item, amount);
}

inline void CallItemSetModifier(MbItem* item, int32_t imod) {
    using Fn = void(*)(MbItem*, int32_t);
    GamePtr<Fn>(rva::mbItem_setModifier)(item, imod);
}

inline int32_t CallItemGetValue(const MbItem* item) {
    using Fn = int32_t(*)(const MbItem*);
    return GamePtr<Fn>(rva::mbItem_getValue)(item);
}

inline void CallItemSetModifierQuality(MbItem* item, float quality) {
    using Fn = void(*)(MbItem*, float);
    GamePtr<Fn>(rva::mbItem_setModifierQuality)(item, quality);
}

inline bool CallTroopCanEquipItemInSlot(const MbTroop* troop, const MbItem* item, int32_t slotNo) {
    using Fn = bool(*)(const MbTroop*, const MbItem*, int32_t);
    return GamePtr<Fn>(rva::mbTroop_canEquipItemInSlot)(troop, item, slotNo);
}

inline void CallGameEnqueueWindow(MbGame* game, int32_t windowNo, int32_t param) {
    using Fn = void(*)(MbGame*, int32_t, int32_t);
    GamePtr<Fn>(rva::mbGame_enqueueWindow)(game, windowNo, param);
}

inline const RglString* CallSkillGetName(int32_t skillNo) {
    if (!g_gameBase || skillNo < 0 || skillNo >= 42) return nullptr;
    // Verified @ 0x10cfe6: g_skills (0x678ae0) is an inline array of mbSkill (stride 0xE0)
    auto* skillsBase = GamePtr<uint8_t*>(rva::g_skills);
    using Fn = const RglString*(*)(const void*);
    return GamePtr<Fn>(rva::mbSkill_getName)(skillsBase + static_cast<size_t>(skillNo) * 0xE0U);
}

// Native WSE2 LCG PRNG (s_randSeed @ 0x630d84)
inline uint32_t NextWseRand15() {
    auto* seedPtr = GamePtr<uint32_t*>(rva::s_randSeed);
    uint32_t s = *seedPtr;
    s = s * 0x343fdU + 0x269ec3U;
    *seedPtr = s;
    return (s >> 16) & 0x7fffU;
}

inline float NextWseRandUnit() {
    return static_cast<float>(NextWseRand15() % 15817U) / 15817.0f;
}

// Path & logging utilities
bool GetDllDirectory(wchar_t* outBuf, size_t cap);
bool JoinPathW(const wchar_t* dir, const wchar_t* file, wchar_t* outBuf, size_t cap);
void BeginBootstrapLog();
void InitLog(bool enabled);
void LogInfo(const char* fmt, ...);
void LogWarn(const char* fmt, ...);
void CloseLog();

} // namespace wse2inv
