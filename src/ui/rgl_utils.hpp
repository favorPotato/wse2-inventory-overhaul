#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/common.hpp"
#include "ui/text_format.hpp"

namespace wse2inv {

// Engine-heap-safe RAII wrapper for WSE2 0x48-byte RglString.
class ScopedRglString {
public:
    explicit ScopedRglString(const char* cstr);
    ~ScopedRglString();

    ScopedRglString(const ScopedRglString&) = delete;
    ScopedRglString& operator=(const ScopedRglString&) = delete;

    RglString& get() { return m_str; }

private:
    RglString m_str{};
};

// Engine-heap-safe RAII owner for an out-parameter RglString populated by engine calls.
class ScopedRglOutString {
public:
    ScopedRglOutString() = default;
    ~ScopedRglOutString();

    ScopedRglOutString(const ScopedRglOutString&) = delete;
    ScopedRglOutString& operator=(const ScopedRglOutString&) = delete;

    RglString* out() { return &m_str; }
    std::string toString() const;

private:
    RglString m_str{};
};

// Engine CRT allocator wrappers (mandatory for any RGL object owned/freed by engine)
void* EngineNew(size_t bytes);
void* EngineNewArray(size_t bytes);
void  EngineDelete(void* ptr);
void  EngineDeleteArray(void* ptr);

// Localization & native currency helpers (4-tier priority, zero commas, zero 'd' suffix)
std::string LocText(const char* key, const char* enFallback);
std::string FormatLoc1Str(const char* key, const char* enFallback, const char* arg1);
std::string FormatLoc3Str(const char* key, const char* enFallback, const char* arg1, const char* arg2, const char* arg3);
std::string FormatLoc1Int(const char* key, const char* enFallback, int32_t arg1);
std::string FormatLoc2Int(const char* key, const char* enFallback, int32_t arg1, int32_t arg2);
std::string FormatLoc1Float(const char* key, const char* enFallback, float arg1);
std::string FormatCurrencyNative(int32_t denars);
std::string GetItemDisplayName(const MbItem& item);
std::string GetDynamicSkillName(int32_t skillIdx, const char* enFallback);
std::string CapitalizeFirstAscii(std::string s);
float       GetAspectComp();
bool        IsCjkUi();

} // namespace wse2inv
