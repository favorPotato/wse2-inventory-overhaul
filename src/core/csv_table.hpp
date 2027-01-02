#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

namespace wse2inv {

struct TransparentStringHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

struct TransparentStringEqual {
    using is_transparent = void;
    bool operator()(std::string_view a, std::string_view b) const noexcept {
        return a == b;
    }
};

// Portable UTF-8 pipe-delimited localization table (key|value).
// Supports UTF-8 BOM stripping, LF/CRLF line endings, '#' comment lines,
// literal "\n" unescaping to newline characters, and overlay-merge loading.
class CsvTable {
public:
    size_t LoadBuffer(std::string_view data);
    const std::string* Find(std::string_view key) const;
    void Clear();
    size_t Size() const;

private:
    std::unordered_map<std::string, std::string, TransparentStringHash, TransparentStringEqual> entries_;
};

// Rejects empty paths, NUL bytes, leading '/' or '\', drive/ADS colons ':',
// and any ".." path segment.
bool IsSafeRelativeCsvPath(std::string_view relPath);

std::string_view TrimAsciiWhitespace(std::string_view raw);
bool AsciiEqualsIgnoreCase(std::string_view a, std::string_view b);

// Trims surrounding ASCII whitespace, lowercases ASCII letters, and maps ' ' to '_'.
std::string NormalizeAsciiIdentifier(std::string_view raw);
std::string NormalizeLuaHandlerName(std::string_view raw);

} // namespace wse2inv
