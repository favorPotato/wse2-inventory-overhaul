#include "ui/text_format.hpp"

#include <algorithm>
#include <cstdio>

namespace wse2inv {

namespace {

bool DecodeUtf8Codepoint(const std::string& s, size_t pos, uint32_t& outCp, size_t& outLen) {
    const size_t n = s.size();
    const unsigned char b0 = static_cast<unsigned char>(s[pos]);
    if (b0 < 0x80U) {
        outCp = b0;
        outLen = 1;
        return true;
    }
    if ((b0 & 0xE0U) == 0xC0U && pos + 1 < n) {
        const unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
        if ((b1 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = (static_cast<uint32_t>(b0 & 0x1FU) << 6) | static_cast<uint32_t>(b1 & 0x3FU);
        if (cp < 0x80U) return false;
        outCp = cp;
        outLen = 2;
        return true;
    }
    if ((b0 & 0xF0U) == 0xE0U && pos + 2 < n) {
        const unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(s[pos + 2]);
        if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0FU) << 12) |
                            (static_cast<uint32_t>(b1 & 0x3FU) << 6) |
                            static_cast<uint32_t>(b2 & 0x3FU);
        if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
        outCp = cp;
        outLen = 3;
        return true;
    }
    if ((b0 & 0xF8U) == 0xF0U && pos + 3 < n) {
        const unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(s[pos + 2]);
        const unsigned char b3 = static_cast<unsigned char>(s[pos + 3]);
        if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = (static_cast<uint32_t>(b0 & 0x07U) << 18) |
                            (static_cast<uint32_t>(b1 & 0x3FU) << 12) |
                            (static_cast<uint32_t>(b2 & 0x3FU) << 6) |
                            static_cast<uint32_t>(b3 & 0x3FU);
        if (cp < 0x10000U || cp > 0x10FFFFU) return false;
        outCp = cp;
        outLen = 4;
        return true;
    }
    return false;
}

void AppendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp < 0x80U) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000U) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

uint32_t FoldSearchCodepoint(uint32_t cp) {
    // ASCII
    if (cp >= 0x41U && cp <= 0x5AU) return cp + 0x20U;
    // Latin-1 Supplement (skip U+00D7 multiplication sign)
    if ((cp >= 0x00C0U && cp <= 0x00D6U) || (cp >= 0x00D8U && cp <= 0x00DEU)) return cp + 0x20U;
    // Latin Extended-A (U+0100..U+017F)
    if (cp >= 0x0100U && cp <= 0x012EU) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    if (cp == 0x0130U) return 0x0069U; // Turkish dotted capital I -> ASCII 'i'
    if (cp >= 0x0132U && cp <= 0x0136U) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    if (cp >= 0x0139U && cp <= 0x0147U) return ((cp & 1U) == 1U) ? (cp + 1U) : cp;
    if (cp >= 0x014AU && cp <= 0x0176U) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    if (cp == 0x0178U) return 0x00FFU; // Y with diaeresis -> y with diaeresis
    if (cp >= 0x0179U && cp <= 0x017DU) return ((cp & 1U) == 1U) ? (cp + 1U) : cp;
    // Latin capital sharp S
    if (cp == 0x1E9EU) return 0x00DFU;
    // Cyrillic (basic + Yo/etc. + extended paired letters)
    if (cp >= 0x0400U && cp <= 0x040FU) return cp + 0x50U;
    if (cp >= 0x0410U && cp <= 0x042FU) return cp + 0x20U;
    if (cp >= 0x0460U && cp <= 0x0480U) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    if (cp >= 0x048AU && cp <= 0x04BEU) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    if (cp >= 0x04C1U && cp <= 0x04CDU) return ((cp & 1U) == 1U) ? (cp + 1U) : cp;
    if (cp >= 0x04D0U && cp <= 0x04FEU) return ((cp & 1U) == 0U) ? (cp + 1U) : cp;
    return cp;
}

} // namespace

std::string NormalizeSearchText(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    const size_t n = input.size();
    for (size_t i = 0; i < n; ) {
        const unsigned char c = static_cast<unsigned char>(input[i]);
        // Strip ASCII whitespace
        if (c == 0x20 || c == '\t' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        // Strip UTF-8 fullwidth ideographic space U+3000 (0xE3 0x80 0x80)
        if (c == 0xE3 && i + 2 < n &&
            static_cast<unsigned char>(input[i + 1]) == 0x80 &&
            static_cast<unsigned char>(input[i + 2]) == 0x80) {
            i += 3;
            continue;
        }
        uint32_t cp = 0;
        size_t len = 1;
        if (DecodeUtf8Codepoint(input, i, cp, len)) {
            const uint32_t folded = FoldSearchCodepoint(cp);
            if (folded == cp) {
                out.append(input, i, len);
            } else {
                AppendUtf8Codepoint(out, folded);
            }
            i += len;
        } else {
            out.push_back(static_cast<char>(c));
            ++i;
        }
    }
    return out;
}

bool MatchesSearchQuery(const std::string& normalizedName, const std::string& normalizedQuery) {
    if (normalizedQuery.empty()) return true;
    return normalizedName.find(normalizedQuery) != std::string::npos;
}

std::string FormatLocTemplate(const std::string& tmpl, const LocFormatArg* args, size_t argCount) {
    std::string out;
    out.reserve(tmpl.size() + 32U);
    const size_t n = tmpl.size();
    size_t argIdx = 0;

    for (size_t i = 0; i < n; ) {
        if (tmpl[i] != '%') {
            out.push_back(tmpl[i++]);
            continue;
        }
        if (i + 1 >= n) {
            out.push_back('%');
            break;
        }
        if (tmpl[i + 1] == '%') {
            out.push_back('%');
            i += 2;
            continue;
        }

        size_t j = i + 1;
        int32_t width = -1;
        if (j < n && tmpl[j] >= '0' && tmpl[j] <= '9') {
            int32_t w = 0;
            size_t digits = 0;
            while (j < n && tmpl[j] >= '0' && tmpl[j] <= '9') {
                if (digits < 3) {
                    w = w * 10 + (tmpl[j] - '0');
                }
                ++digits;
                ++j;
            }
            width = (digits <= 2 && w <= 64) ? w : -2;
        }

        int32_t prec = -1;
        if (j < n && tmpl[j] == '.') {
            ++j;
            if (j < n && tmpl[j] >= '0' && tmpl[j] <= '9') {
                int32_t p = 0;
                size_t digits = 0;
                while (j < n && tmpl[j] >= '0' && tmpl[j] <= '9') {
                    if (digits < 2) {
                        p = p * 10 + (tmpl[j] - '0');
                    }
                    ++digits;
                    ++j;
                }
                prec = (digits == 1 && p <= 9) ? p : -2;
            } else {
                prec = -2;
            }
        }

        const char spec = (j < n) ? tmpl[j] : '\0';
        const bool hasValidWidth = (width != -2);
        const bool hasValidPrec  = (prec != -2);

        if (args && argIdx < argCount && hasValidWidth && hasValidPrec) {
            const LocFormatArg& arg = args[argIdx];
            if (spec == 's' && width == -1 && prec == -1 && arg.kind == LocFormatArgKind::String) {
                out.append(arg.str ? arg.str : "");
                ++argIdx;
                i = j + 1;
                continue;
            }
            if (spec == 'd' && width == -1 && prec == -1 && arg.kind == LocFormatArgKind::Int) {
                out.append(std::to_string(arg.i32));
                ++argIdx;
                i = j + 1;
                continue;
            }
            if (spec == 'f' && arg.kind == LocFormatArgKind::Float) {
                char fmtBuf[16]{};
                if (width >= 0 && prec >= 0) {
                    std::snprintf(fmtBuf, sizeof(fmtBuf), "%%%d.%df", width, prec);
                } else if (width >= 0) {
                    std::snprintf(fmtBuf, sizeof(fmtBuf), "%%%df", width);
                } else if (prec >= 0) {
                    std::snprintf(fmtBuf, sizeof(fmtBuf), "%%.%df", prec);
                } else {
                    std::snprintf(fmtBuf, sizeof(fmtBuf), "%%f");
                }
                char numBuf[128]{};
                const int written = std::snprintf(numBuf, sizeof(numBuf), fmtBuf, static_cast<double>(arg.f32));
                if (written > 0) {
                    const size_t safeLen = std::min<size_t>(static_cast<size_t>(written), sizeof(numBuf) - 1U);
                    out.append(numBuf, safeLen);
                }
                ++argIdx;
                i = j + 1;
                continue;
            }
        }

        // Unsupported, mismatched, oversized, or dangerous specifier: emit literal '%' and continue scanning.
        out.push_back('%');
        ++i;
    }
    return out;
}

bool RewriteLocSingleNumberLine(const std::string& line,
                                const std::string& tmpl,
                                const std::string& replacementNumber,
                                std::string& outRewritten) {
    if (line.empty() || tmpl.empty() || replacementNumber.empty()) return false;

    const size_t tn = tmpl.size();
    size_t specStart = std::string::npos;
    size_t specEnd   = std::string::npos;
    for (size_t i = 0; i < tn; ++i) {
        if (tmpl[i] != '%') continue;
        if (i + 1 < tn && tmpl[i + 1] == '%') {
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < tn && (tmpl[j] == '+' || tmpl[j] == '-' || tmpl[j] == ' ' ||
                          tmpl[j] == '.' || (tmpl[j] >= '0' && tmpl[j] <= '9'))) {
            ++j;
        }
        if (j < tn && (tmpl[j] == 'd' || tmpl[j] == 'i' || tmpl[j] == 'u' || tmpl[j] == 'f' || tmpl[j] == 'g')) {
            specStart = i;
            specEnd   = j + 1;
            break;
        }
    }
    if (specStart == std::string::npos || specStart == 0U) return false;

    const std::string prefix     = tmpl.substr(0, specStart);
    const std::string suffixOrig = tmpl.substr(specEnd);
    const std::string suffixTrim = TrimTrailingSpaces(suffixOrig);
    const std::string lineTrim   = TrimTrailingSpaces(line);

    if (lineTrim.size() <= prefix.size() + suffixTrim.size()) return false;
    if (lineTrim.compare(0, prefix.size(), prefix) != 0) return false;
    if (!suffixTrim.empty() &&
        lineTrim.compare(lineTrim.size() - suffixTrim.size(), suffixTrim.size(), suffixTrim) != 0) {
        return false;
    }

    size_t midStart = prefix.size();
    size_t midEnd   = lineTrim.size() - suffixTrim.size();
    while (midStart < midEnd && lineTrim[midStart] == ' ') ++midStart;
    while (midEnd > midStart && lineTrim[midEnd - 1] == ' ') --midEnd;
    if (midStart >= midEnd) return false;

    bool hasDigit = false;
    for (size_t k = midStart; k < midEnd; ++k) {
        const char c = lineTrim[k];
        if (c >= '0' && c <= '9') {
            hasDigit = true;
        } else if (c != '.' && c != ',' && c != '+' && c != '-') {
            return false;
        }
    }
    if (!hasDigit) return false;

    outRewritten.clear();
    outRewritten.reserve(prefix.size() + replacementNumber.size() + suffixOrig.size());
    outRewritten.append(prefix);
    outRewritten.append(replacementNumber);
    outRewritten.append(suffixOrig);
    return true;
}

std::string FormatUnitConsumableWeight(float unitWeight) {
    if (unitWeight <= 0.0f) return "0.0";
    char buf[32]{};
    if (unitWeight < 0.095f) {
        const float clamped = std::max(0.01f, unitWeight);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(clamped));
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(unitWeight));
    }
    return std::string(buf);
}

std::string ResolveChestDisplayTitle(const std::string& troopName, const std::string& fallbackChest) {
    size_t start = 0;
    while (start < troopName.size()) {
        const char c = troopName[start];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++start;
        } else {
            break;
        }
    }
    const size_t rem = troopName.size() - start;
    if (rem == 0) return fallbackChest;
    if (rem >= 3 && troopName[start] == '{' && troopName[start + 1] == '!' && troopName[start + 2] == '}') {
        return fallbackChest;
    }
    return troopName;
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

bool EndsWithCjkIdeograph(const std::string& s) {
    return s.size() >= 3U && IsCjkIdeographAt(s, s.size() - 3U);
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

std::string TrimSpaces(std::string s) {
    s = TrimTrailingSpaces(std::move(s));
    size_t start = 0;
    const size_t n = s.size();
    while (start < n) {
        const unsigned char c = static_cast<unsigned char>(s[start]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++start;
            continue;
        }
        if (start + 2U < n &&
            c == 0xE3U &&
            static_cast<unsigned char>(s[start + 1U]) == 0x80U &&
            static_cast<unsigned char>(s[start + 2U]) == 0x80U) {
            start += 3U;
            continue;
        }
        break;
    }
    return (start > 0) ? s.substr(start) : s;
}

std::string PadTrailingCjk(std::string s) {
    if (EndsWithCjkIdeograph(s)) {
        s.push_back(' ');
    }
    return s;
}

} // namespace wse2inv
