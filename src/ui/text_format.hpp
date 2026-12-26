#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace wse2inv {

// ---------------------------------------------------------------------------
// Bidirectional Space-Stripping & Lowercase Search (Spec 4.4)
// ---------------------------------------------------------------------------

// Strips ASCII whitespace (' ', '\t', '\r', '\n') AND UTF-8 fullwidth space U+3000 (E3 80 80),
// and case-folds ASCII, Latin-1/Ext-A, sharp S, and Cyrillic uppercase UTF-8 letters.
std::string NormalizeSearchText(const std::string& input);
bool        MatchesSearchQuery(const std::string& normalizedName, const std::string& normalizedQuery);

// Safe, unbounded localized template formatter supporting %%, %s, %d, and %[w].[p]f.
// Malformed, extra, mismatched, or dangerous specifiers (e.g. %n, %99999s, trailing %) emit literally.
enum class LocFormatArgKind : uint8_t {
    String = 0,
    Int    = 1,
    Float  = 2,
};

struct LocFormatArg {
    LocFormatArgKind kind = LocFormatArgKind::String;
    const char*      str  = "";
    int32_t          i32  = 0;
    float            f32  = 0.0f;

    static LocFormatArg fromString(const char* s) { return LocFormatArg{LocFormatArgKind::String, s ? s : "", 0, 0.0f}; }
    static LocFormatArg fromInt(int32_t v)        { return LocFormatArg{LocFormatArgKind::Int, "", v, 0.0f}; }
    static LocFormatArg fromFloat(float v)        { return LocFormatArg{LocFormatArgKind::Float, "", 0, v}; }
};

std::string FormatLocTemplate(const std::string& tmpl, const LocFormatArg* args, size_t argCount);

} // namespace wse2inv
