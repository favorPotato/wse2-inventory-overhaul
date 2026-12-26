#include "ui/rgl_utils.hpp"
#include "ui/text_format.hpp"

#include <algorithm>

namespace wse2inv {

// ===========================================================================
// ScopedRglString & Engine Heap Helpers
// ===========================================================================

ScopedRglString::ScopedRglString(const char* cstr) {
    if (g_gameBase) {
        using CtorCstrFn = RglString*(*)(RglString*, const char*);
        GamePtr<CtorCstrFn>(rva::rglString_ctorCstr)(&m_str, cstr ? cstr : "");
    } else {
        m_str.m_unk0 = 0;
        m_str.m_buffer = m_str.m_staticBuffer;
        m_str.m_capacity = 48;
        m_str.m_length = 0;
        m_str.m_staticBuffer[0] = '\0';
    }
}

ScopedRglString::~ScopedRglString() {
    if (g_gameBase) {
        using DtorFn = void(*)(RglString*);
        GamePtr<DtorFn>(rva::rglString_dtor)(&m_str);
    }
}

void* EngineNew(size_t bytes) {
    if (!g_gameBase) return nullptr;
    using Fn = void*(*)(size_t);
    return GamePtr<Fn>(rva::op_new)(bytes);
}

void* EngineNewArray(size_t bytes) {
    if (!g_gameBase) return nullptr;
    using Fn = void*(*)(size_t);
    return GamePtr<Fn>(rva::op_new_array)(bytes);
}

void EngineDelete(void* ptr) {
    if (!g_gameBase || !ptr) return;
    using Fn = void(*)(void*);
    GamePtr<Fn>(rva::op_delete)(ptr);
}

void EngineDeleteArray(void* ptr) {
    if (!g_gameBase || !ptr) return;
    using Fn = void(*)(void*);
    GamePtr<Fn>(rva::op_delete_array)(ptr);
}

// ===========================================================================
// Localization & Native Currency Formatting (Zero Commas, Zero 'd' Suffix)
// ===========================================================================

std::string LocText(const char* key, const char* enFallback) {
    if (g_gameBase && key && key[0] != '\0') {
        void* langMgr = GamePtr<void*>(rva::g_languageManager);
        ScopedRglString rKey(key);
        using TryGetFn = RglString*(*)(void*, const RglString*);
        RglString* hit = GamePtr<TryGetFn>(rva::mbLanguageManager_tryGetText)(langMgr, &rKey.get());
        if (hit && hit->c_str()[0] != '\0') {
            return std::string(hit->c_str());
        }
    }
    return enFallback ? std::string(enFallback) : std::string();
}

std::string FormatLoc1Str(const char* key, const char* enFallback, const char* arg1) {
    const LocFormatArg args[1] = { LocFormatArg::fromString(arg1) };
    return FormatLocTemplate(LocText(key, enFallback), args, 1);
}

std::string FormatLoc3Str(const char* key, const char* enFallback,
                          const char* arg1, const char* arg2, const char* arg3) {
    const LocFormatArg args[3] = {
        LocFormatArg::fromString(arg1),
        LocFormatArg::fromString(arg2),
        LocFormatArg::fromString(arg3),
    };
    return FormatLocTemplate(LocText(key, enFallback), args, 3);
}

std::string FormatLoc1Int(const char* key, const char* enFallback, int32_t arg1) {
    const LocFormatArg args[1] = { LocFormatArg::fromInt(arg1) };
    return FormatLocTemplate(LocText(key, enFallback), args, 1);
}

std::string FormatLoc2Int(const char* key, const char* enFallback, int32_t arg1, int32_t arg2) {
    const LocFormatArg args[2] = {
        LocFormatArg::fromInt(arg1),
        LocFormatArg::fromInt(arg2),
    };
    return FormatLocTemplate(LocText(key, enFallback), args, 2);
}

std::string FormatLoc1Float(const char* key, const char* enFallback, float arg1) {
    const LocFormatArg args[1] = { LocFormatArg::fromFloat(arg1) };
    return FormatLocTemplate(LocText(key, enFallback), args, 1);
}

std::string FormatCurrencyNative(int32_t denars) {
    MbGame* game = GetGame();
    if (g_gameBase && game) {
        // Verified @ 0x10fd0e: mbGame::getCurrencyString(mbGame* g, uninit RglString* out, int amount) -> returns out
        RglString out{};
        using Fn = RglString*(*)(MbGame*, RglString*, int32_t);
        RglString* res = GamePtr<Fn>(rva::mbGame_getCurrencyString)(game, &out, denars);
        std::string text = (res && res->c_str()[0] != '\0') ? std::string(res->c_str()) : std::string();
        using DtorFn = void(*)(RglString*);
        GamePtr<DtorFn>(rva::rglString_dtor)(&out);
        if (!text.empty()) {
            return text;
        }
    }
    return FormatLoc1Int("ui_value_denars", "%d denars", denars);
}

std::string GetItemDisplayName(const MbItem& item) {
    if (!g_gameBase || !item.isValid()) return std::string();
    // mbItem::getName(const mbItem*, uninit RglString* out, bool isPlural) -> returns out
    RglString out{};
    using GetNameFn = RglString*(*)(const MbItem*, RglString*, bool);
    RglString* res = GamePtr<GetNameFn>(rva::mbItem_getName)(&item, &out, false);
    std::string text = (res && res->c_str()[0] != '\0') ? std::string(res->c_str()) : std::string();
    using DtorFn = void(*)(RglString*);
    GamePtr<DtorFn>(rva::rglString_dtor)(&out);
    if (!text.empty()) {
        return text;
    }
    if (const MbItemKind* kind = GetItemKindSafe(item.m_itemKindNo)) {
        return std::string(kind->name().c_str());
    }
    return std::string();
}

std::string GetDynamicSkillName(int32_t skillIdx, const char* enFallback) {
    if (const RglString* s = CallSkillGetName(skillIdx)) {
        if (s->c_str()[0] != '\0') {
            return std::string(s->c_str());
        }
    }
    return enFallback ? std::string(enFallback) : std::string();
}

std::string CapitalizeFirstAscii(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') {
        s[0] = static_cast<char>(s[0] - 'a' + 'A');
    }
    return s;
}

float GetAspectComp() {
    if (!g_gameBase) return 0.75f;
    float comp = *GamePtr<const float*>(rva::g_widescreenAspectComp);
    if (!(comp > 0.1f && comp < 2.5f)) {
        const int32_t w = *GamePtr<const int32_t*>(rva::g_screenWidth);
        const int32_t h = *GamePtr<const int32_t*>(rva::g_screenHeight);
        comp = (w > 0 && h > 0) ? ((4.0f / 3.0f) * static_cast<float>(h) / static_cast<float>(w)) : 0.75f;
    }
    return std::clamp(comp, 0.50f, 1.25f);
}

bool IsCjkIdeographAt(const std::string& s, size_t pos) {
    if (pos + 2U >= s.size()) return false;
    const unsigned char b0 = static_cast<unsigned char>(s[pos]);
    const unsigned char b1 = static_cast<unsigned char>(s[pos + 1U]);
    const unsigned char b2 = static_cast<unsigned char>(s[pos + 2U]);
    if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return false;
    // CJK Unified Ideographs + Extension A: U+3400..U+9FFF (E3 90 80 .. E9 BF BF)
    if (b0 >= 0xE4U && b0 <= 0xE9U) return true;
    if (b0 == 0xE3U && b1 >= 0x90U) return true;
    return false;
}

bool ContainsCjkIdeograph(const std::string& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (IsCjkIdeographAt(s, i)) return true;
    }
    return false;
}

std::string TrimTrailingSpaces(std::string s) {
    while (!s.empty()) {
        const char back = s.back();
        if (back == ' ' || back == '\t' || back == '\r' || back == '\n') {
            s.pop_back();
            continue;
        }
        if (s.size() >= 3U &&
            static_cast<unsigned char>(s[s.size() - 3U]) == 0xE3U &&
            static_cast<unsigned char>(s[s.size() - 2U]) == 0x80U &&
            static_cast<unsigned char>(s[s.size() - 1U]) == 0x80U) {
            s.resize(s.size() - 3U);
            continue;
        }
        break;
    }
    return s;
}

} // namespace wse2inv
