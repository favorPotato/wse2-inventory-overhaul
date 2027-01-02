#include "core/csv_table.hpp"

namespace wse2inv {

namespace {

std::string UnescapeNewlines(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n') {
            out.push_back('\n');
            ++i;
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

} // namespace

size_t CsvTable::LoadBuffer(std::string_view data) {
    if (data.size() >= 3 &&
        static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        data.remove_prefix(3);
    }

    size_t loaded = 0;
    size_t pos = 0;
    while (pos < data.size()) {
        const size_t nl = data.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
            ? data.substr(pos)
            : data.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? data.size() : nl + 1;

        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }

        const size_t sep = line.find('|');
        if (sep == std::string_view::npos) {
            continue;
        }

        const std::string_view key = line.substr(0, sep);
        if (key.empty()) {
            continue;
        }

        const std::string_view val = line.substr(sep + 1);
        entries_.insert_or_assign(std::string(key), UnescapeNewlines(val));
        ++loaded;
    }
    return loaded;
}

const std::string* CsvTable::Find(std::string_view key) const {
    const auto it = entries_.find(key);
    return (it != entries_.end()) ? &it->second : nullptr;
}

void CsvTable::Clear() {
    entries_.clear();
}

size_t CsvTable::Size() const {
    return entries_.size();
}

bool IsSafeRelativeCsvPath(std::string_view relPath) {
    if (relPath.empty()) return false;

    size_t segStart = 0;
    for (size_t i = 0; i <= relPath.size(); ++i) {
        const bool atEnd = (i == relPath.size());
        const char c = atEnd ? '/' : relPath[i];

        if (!atEnd) {
            if (c == '\0' || c == ':') return false;
            if (i == 0 && (c == '/' || c == '\\')) return false;
        }

        if (c == '/' || c == '\\') {
            const std::string_view seg = relPath.substr(segStart, i - segStart);
            if (seg == "..") return false;
            segStart = i + 1;
        }
    }
    return true;
}

std::string_view TrimAsciiWhitespace(std::string_view raw) {
    size_t begin = 0;
    size_t end = raw.size();
    while (begin < end &&
           (raw[begin] == ' ' || raw[begin] == '\t' || raw[begin] == '\r' || raw[begin] == '\n')) {
        ++begin;
    }
    while (end > begin &&
           (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n')) {
        --end;
    }
    return raw.substr(begin, end - begin);
}

bool AsciiEqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + 32);
        if (ca != cb) return false;
    }
    return true;
}

std::string NormalizeAsciiIdentifier(std::string_view raw) {
    const std::string_view trimmed = TrimAsciiWhitespace(raw);
    std::string out;
    out.reserve(trimmed.size());
    for (char c : trimmed) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + 32);
        } else if (c == ' ') {
            c = '_';
        }
        out.push_back(c);
    }
    return out;
}

std::string NormalizeLuaHandlerName(std::string_view raw) {
    return NormalizeAsciiIdentifier(raw);
}

} // namespace wse2inv
