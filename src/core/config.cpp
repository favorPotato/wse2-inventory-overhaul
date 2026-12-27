#include "core/config.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <limits>

#ifdef _WIN32
#include "core/common.hpp"
#include "core/hook.hpp"
#endif

namespace wse2inv {

InvConfig   g_config         = {};
ConfigLayer g_moduleIniLayer = {};

namespace {

bool AsciiEqualsI(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + 32);
        if (ca != cb) return false;
    }
    return true;
}

const char* TrimSpan(const char* p, const char* end, size_t& outLen) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) --end;
    outLen = static_cast<size_t>(end - p);
    return p;
}

std::string NormalizeConfigLookupKey(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        else if (c == ' ') c = '_';
        out.push_back(c);
    }
    return out;
}

bool ParseInt32Value(const char* val, size_t len, int32_t& outVal) {
    if (len == 0) return false;
    if (len == 4 && AsciiEqualsI(val, "true", 4)) { outVal = 1; return true; }
    if (len == 5 && AsciiEqualsI(val, "false", 5)) { outVal = 0; return true; }

    size_t startIdx = 0;
    if (val[0] == '+' || val[0] == '-') {
        if (len == 1) return false;
        startIdx = 1;
    }
    for (size_t i = startIdx; i < len; ++i) {
        if (val[i] < '0' || val[i] > '9') return false;
    }

    char buf[32];
    if (len >= sizeof(buf)) return false;
    std::memcpy(buf, val, len);
    buf[len] = '\0';

    errno = 0;
    char* endp = nullptr;
    const long long v = std::strtoll(buf, &endp, 10);
    if (errno == ERANGE || endp != buf + len) return false;
    if (v < static_cast<long long>(std::numeric_limits<int32_t>::min()) ||
        v > static_cast<long long>(std::numeric_limits<int32_t>::max())) {
        return false;
    }
    outVal = static_cast<int32_t>(v);
    return true;
}

} // namespace

bool ParseConfigKeyValueLine(const char* rawLine, size_t rawLen, ConfigLayer& outLayer) {
    if (!rawLine || rawLen == 0) return false;

    size_t lineEnd = rawLen;
    for (size_t i = 0; i < rawLen; ++i) {
        if (rawLine[i] == ';' || rawLine[i] == '#') {
            lineEnd = i;
            break;
        }
    }

    size_t trimmedLen = 0;
    const char* line = TrimSpan(rawLine, rawLine + lineEnd, trimmedLen);
    if (trimmedLen == 0 || line[0] == '[') return false;

    const char* eq = nullptr;
    for (size_t i = 0; i < trimmedLen; ++i) {
        if (line[i] == '=') {
            eq = line + i;
            break;
        }
    }
    if (!eq) return false;

    size_t klen = 0;
    size_t vlen = 0;
    const char* key = TrimSpan(line, eq, klen);
    const char* val = TrimSpan(eq + 1, line + trimmedLen, vlen);
    if (klen == 0 || vlen == 0) return false;

    int32_t ival = 0;
    if (!ParseInt32Value(val, vlen, ival)) return false;
    const bool bval = (ival != 0);

    auto keyEq = [&](const char* lit) {
        const size_t llen = std::strlen(lit);
        return klen == llen && AsciiEqualsI(key, lit, llen);
    };

    if (keyEq("enable_log")) {
        outLayer.has_enable_log = true;
        outLayer.enable_log = bval;
        return true;
    }
    if (keyEq("use_list_inventory")) {
        outLayer.has_use_list_inventory = true;
        outLayer.use_list_inventory = bval;
        return true;
    }
    if (keyEq("use_dynamic_inventory")) {
        outLayer.has_use_dynamic_inventory = true;
        outLayer.use_dynamic_inventory = bval;
        return true;
    }
    if (keyEq("stack_consumables_by_unit")) {
        outLayer.has_stack_consumables_by_unit = true;
        outLayer.stack_consumables_by_unit = bval;
        return true;
    }
    if (keyEq("can_stash_horses")) {
        outLayer.has_can_stash_horses = true;
        outLayer.can_stash_horses = bval;
        return true;
    }
    if (keyEq("disable_inventory_speed_penalty")) {
        if (ival < 0 || ival > 2) return false;
        outLayer.has_disable_inventory_speed_penalty = true;
        outLayer.disable_inventory_speed_penalty = ival;
        return true;
    }

    outLayer.customInts[NormalizeConfigLookupKey(std::string_view(key, klen))] = ival;
    return true;
}

void ParseWse2InvIniText(const char* text,
                         size_t len,
                         const char* currentModuleName,
                         ConfigLayer& outGlobal,
                         ConfigLayer& outModuleOverride) {
    outGlobal = {};
    outModuleOverride = {};
    if (!text || len == 0) return;

    size_t pos = 0;
    if (len >= 3 &&
        static_cast<uint8_t>(text[0]) == 0xEF &&
        static_cast<uint8_t>(text[1]) == 0xBB &&
        static_cast<uint8_t>(text[2]) == 0xBF) {
        pos = 3;
    }

    enum class Section { Global, CurrentModule, Other };
    Section curSec = Section::Global;

    const size_t curModLen = currentModuleName ? std::strlen(currentModuleName) : 0;

    while (pos < len) {
        const size_t lineStart = pos;
        while (pos < len && text[pos] != '\n') ++pos;
        size_t lineEnd = pos;
        if (pos < len && text[pos] == '\n') ++pos;

        // Strip comments for section header detection
        size_t uncommentedEnd = lineEnd;
        for (size_t i = lineStart; i < lineEnd; ++i) {
            if (text[i] == ';' || text[i] == '#') {
                uncommentedEnd = i;
                break;
            }
        }

        size_t tlen = 0;
        const char* trimmed = TrimSpan(text + lineStart, text + uncommentedEnd, tlen);
        if (tlen == 0) continue;

        if (trimmed[0] == '[' && trimmed[tlen - 1] == ']') {
            size_t slen = 0;
            const char* secName = TrimSpan(trimmed + 1, trimmed + tlen - 1, slen);
            if (slen == 6 && AsciiEqualsI(secName, "global", 6)) {
                curSec = Section::Global;
            } else if (slen > 7 && AsciiEqualsI(secName, "module:", 7)) {
                size_t mlen = 0;
                const char* mname = TrimSpan(secName + 7, secName + slen, mlen);
                if (curModLen > 0 && mlen == curModLen && AsciiEqualsI(mname, currentModuleName, mlen)) {
                    curSec = Section::CurrentModule;
                } else {
                    curSec = Section::Other;
                }
            } else {
                curSec = Section::Other;
            }
            continue;
        }

        if (curSec == Section::Global) {
            ParseConfigKeyValueLine(trimmed, tlen, outGlobal);
        } else if (curSec == Section::CurrentModule) {
            ParseConfigKeyValueLine(trimmed, tlen, outModuleOverride);
        }
    }
}

void ApplyConfigLayer(InvConfig& dst, const ConfigLayer& layer) {
    if (layer.has_enable_log)                      dst.enable_log                      = layer.enable_log;
    if (layer.has_use_list_inventory)              dst.use_list_inventory              = layer.use_list_inventory;
    if (layer.has_use_dynamic_inventory)           dst.use_dynamic_inventory           = layer.use_dynamic_inventory;
    if (layer.has_stack_consumables_by_unit)       dst.stack_consumables_by_unit       = layer.stack_consumables_by_unit;
    if (layer.has_can_stash_horses)                dst.can_stash_horses                = layer.can_stash_horses;
    if (layer.has_disable_inventory_speed_penalty) dst.disable_inventory_speed_penalty = layer.disable_inventory_speed_penalty;
    for (const auto& [k, v] : layer.customInts) {
        dst.customInts[k] = v;
    }
}

void NormalizeConfig(InvConfig& cfg) {
    if (cfg.use_dynamic_inventory) {
        cfg.use_list_inventory = true;
    } else {
        cfg.stack_consumables_by_unit = false;
    }
    if (cfg.disable_inventory_speed_penalty < 0 || cfg.disable_inventory_speed_penalty > 2) {
        cfg.disable_inventory_speed_penalty = 0;
    }
}

InvConfig ResolveConfig(const ConfigLayer& moduleIniLayer,
                        const ConfigLayer& wse2GlobalLayer,
                        const ConfigLayer& wse2ModuleLayer) {
    InvConfig cfg{};
    ApplyConfigLayer(cfg, moduleIniLayer);
    ApplyConfigLayer(cfg, wse2GlobalLayer);
    ApplyConfigLayer(cfg, wse2ModuleLayer);
    NormalizeConfig(cfg);
    return cfg;
}

int32_t GetConfigInt(const InvConfig& cfg, std::string_view key, int32_t defaultVal) {
    if (key.empty()) return defaultVal;

    size_t trimmedLen = 0;
    const char* trimmed = TrimSpan(key.data(), key.data() + key.size(), trimmedLen);
    if (trimmedLen == 0) return defaultVal;

    const std::string normKey = NormalizeConfigLookupKey(std::string_view(trimmed, trimmedLen));

    if (normKey == "enable_log")                      return cfg.enable_log ? 1 : 0;
    if (normKey == "use_list_inventory")              return cfg.use_list_inventory ? 1 : 0;
    if (normKey == "use_dynamic_inventory")           return cfg.use_dynamic_inventory ? 1 : 0;
    if (normKey == "stack_consumables_by_unit")       return cfg.stack_consumables_by_unit ? 1 : 0;
    if (normKey == "can_stash_horses")                return cfg.can_stash_horses ? 1 : 0;
    if (normKey == "disable_inventory_speed_penalty") return cfg.disable_inventory_speed_penalty;

    const auto it = cfg.customInts.find(normKey);
    if (it != cfg.customInts.end()) {
        return it->second;
    }
    return defaultVal;
}

#ifdef _WIN32

namespace {

using ParseModuleIniLineFn = void(*)(void* coreGame, int32_t lineNo, bool isExtra);
using CoreGameInitFn       = void(*)(void* coreGame);

ParseModuleIniLineFn    g_origParseModuleIniLine = nullptr;
CoreGameInitFn          g_origCoreGameInit       = nullptr;
ConfigFinalizedCallback g_onFinalized            = nullptr;
bool                    g_configFinalized        = false;

void HookParseModuleIniLine(void* coreGame, int32_t lineNo, bool isExtra) {
    // Intercept BEFORE 0x08e70b bLoadModuleIniOptions check!
    // Verified layout from parseModuleIniLine @ 0x08e3e0:
    //   isExtra ? *(RglString**)(coreGame + 0x9b0) : *(RglString**)(coreGame + 0x998)
    if (coreGame && lineNo >= 0) {
        const auto* base = reinterpret_cast<const uint8_t*>(coreGame);
        const auto* lines = *reinterpret_cast<const RglString* const*>(
            base + (isExtra ? 0x9b0U : 0x998U));
        if (lines) {
            const RglString& s = lines[lineNo];
            if (s.m_buffer && s.m_length > 0) {
                ParseConfigKeyValueLine(s.m_buffer, static_cast<size_t>(s.m_length), g_moduleIniLayer);
            }
        }
    }
    if (g_origParseModuleIniLine) {
        g_origParseModuleIniLine(coreGame, lineNo, isExtra);
    }
}

void HookCoreGameInitialize(void* coreGame) {
    g_moduleIniLayer = {};
    if (g_origCoreGameInit) {
        g_origCoreGameInit(coreGame);
    }

    if (!g_configFinalized) {
        g_configFinalized = true;
        const char* modName = "";
        if (g_gameBase) {
            const auto* modStr = GamePtr<const RglString*>(rva::g_moduleName);
            if (modStr && modStr->m_buffer) {
                modName = modStr->m_buffer;
            }
        }
        FinalizeRuntimeConfig(modName);
        if (g_onFinalized) {
            g_onFinalized();
        }
    }
}

} // namespace

bool LoadWse2InvIniFromDisk(std::string& outText) {
    outText.clear();
    const std::wstring iniPath = BuildDllSiblingPath(L"wse2_inv.ini");
    if (iniPath.empty()) {
        return false;
    }

    HANDLE hFile = CreateFileW(iniPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    bool ok = false;
    if (GetFileSizeEx(hFile, &sz) && sz.QuadPart > 0 && sz.QuadPart <= 1024 * 1024) {
        outText.resize(static_cast<size_t>(sz.QuadPart));
        DWORD readBytes = 0;
        if (ReadFile(hFile, outText.data(), static_cast<DWORD>(sz.QuadPart), &readBytes, nullptr)) {
            outText.resize(readBytes);
            ok = true;
        } else {
            outText.clear();
        }
    }
    CloseHandle(hFile);
    return ok;
}

void FinalizeRuntimeConfig(const char* currentModuleName) {
    std::string iniText;
    const bool hasIni = LoadWse2InvIniFromDisk(iniText);

    ConfigLayer wse2Global{};
    ConfigLayer wse2Module{};
    if (hasIni) {
        ParseWse2InvIniText(iniText.data(), iniText.size(), currentModuleName, wse2Global, wse2Module);
    }

    g_config = ResolveConfig(g_moduleIniLayer, wse2Global, wse2Module);
    InitLog(g_config.enable_log);

    LogInfo("Module='%s' | wse2_inv.ini=%s | effective config: "
            "use_list_inventory=%d use_dynamic_inventory=%d stack_consumables_by_unit=%d "
            "can_stash_horses=%d disable_inventory_speed_penalty=%d",
            currentModuleName ? currentModuleName : "",
            hasIni ? "loaded" : "missing(defaults)",
            g_config.use_list_inventory ? 1 : 0,
            g_config.use_dynamic_inventory ? 1 : 0,
            g_config.stack_consumables_by_unit ? 1 : 0,
            g_config.can_stash_horses ? 1 : 0,
            g_config.disable_inventory_speed_penalty);
}

bool InstallConfigLifecycleHooks(ConfigFinalizedCallback onFinalized) {
    g_onFinalized = onFinalized;
    const bool ok1 = InstallHookT("mbCoreGame::parseModuleIniLine",
                                  rva::mbCoreGame_parseModuleIniLine,
                                  prolog::mbCoreGame_parseModuleIniLine,
                                  sizeof(prolog::mbCoreGame_parseModuleIniLine),
                                  &HookParseModuleIniLine,
                                  &g_origParseModuleIniLine);
    const bool ok2 = InstallHookT("mbCoreGame::initialize",
                                  rva::mbCoreGame_initialize,
                                  prolog::mbCoreGame_initialize,
                                  sizeof(prolog::mbCoreGame_initialize),
                                  &HookCoreGameInitialize,
                                  &g_origCoreGameInit);
    return ok1 && ok2;
}

#endif // _WIN32

} // namespace wse2inv
