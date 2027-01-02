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

// Matches a localized single-number template (e.g. "Buying price: %d", "Weight: %2.1f",
// "重 量 ： %2.1f ") against `line`. When the placeholder contains a numeric token, replaces
// it with `replacementNumber` into `outRewritten` and returns true.
bool RewriteLocSingleNumberLine(const std::string& line,
                                const std::string& tmpl,
                                const std::string& replacementNumber,
                                std::string& outRewritten);

// Formats a single-unit consumable weight ("%.1f" for >= 0.095, "%.2f" min 0.01 for smaller > 0).
std::string FormatUnitConsumableWeight(float unitWeight);

// Returns `fallbackChest` when a chest troop's display name is empty, whitespace-only,
// or a Warband untranslated internal placeholder prefixed with "{!}".
std::string ResolveChestDisplayTitle(const std::string& troopName, const std::string& fallbackChest);

// Pure UTF-8 CJK / whitespace helpers
bool        IsCjkIdeographAt(const std::string& s, size_t pos);
bool        ContainsCjkIdeograph(const std::string& s);
bool        EndsWithCjkIdeograph(const std::string& s);
std::string TrimTrailingSpaces(std::string s);
std::string TrimSpaces(std::string s);
std::string PadTrailingCjk(std::string s);

} // namespace wse2inv
