#include "core/config.hpp"
#include "core/csv_table.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

#ifdef _WIN32
#include "core/common.hpp"
#include "core/hook.hpp"
#endif

namespace wse2inv {

InvConfig g_config = {};

namespace {

bool ParseInt32Value(std::string_view val, int32_t& outVal) {
    if (val.empty()) return false;
    if (AsciiEqualsIgnoreCase(val, "true")) { outVal = 1; return true; }
    if (AsciiEqualsIgnoreCase(val, "false")) { outVal = 0; return true; }

    size_t startIdx = 0;
    if (val[0] == '+' || val[0] == '-') {
        if (val.size() == 1) return false;
        startIdx = 1;
    }
    for (size_t i = startIdx; i < val.size(); ++i) {
        if (val[i] < '0' || val[i] > '9') return false;
    }

    char buf[32];
    if (val.size() >= sizeof(buf)) return false;
    std::memcpy(buf, val.data(), val.size());
    buf[val.size()] = '\0';

    errno = 0;
    char* endp = nullptr;
    const long long v = std::strtoll(buf, &endp, 10);
    if (errno == ERANGE || endp != buf + val.size()) return false;
    if (v < static_cast<long long>(std::numeric_limits<int32_t>::min()) ||
        v > static_cast<long long>(std::numeric_limits<int32_t>::max())) {
        return false;
    }
    outVal = static_cast<int32_t>(v);
    return true;
}

} // namespace

bool ParseConfigKeyValueLine(const char* rawLine,
                             size_t rawLen,
                             ConfigLayer& outLayer,
                             ConfigScope scope) {
    if (!rawLine || rawLen == 0) return false;

    std::string_view view(rawLine, rawLen);
    const size_t commentPos = view.find_first_of(";#");
    if (commentPos != std::string_view::npos) {
        view = view.substr(0, commentPos);
    }

    const std::string_view line = TrimAsciiWhitespace(view);
    if (line.empty() || line[0] == '[') return false;

    const size_t eqPos = line.find('=');
    if (eqPos == std::string_view::npos) return false;

    const std::string_view key = TrimAsciiWhitespace(line.substr(0, eqPos));
    const std::string_view val = TrimAsciiWhitespace(line.substr(eqPos + 1));
    if (key.empty() || val.empty()) return false;

    int32_t ival = 0;
    if (!ParseInt32Value(val, ival)) return false;
    const bool bval = (ival != 0);

    // Save-safe keys allowed in both <game_dir>/wse2_inv.ini and <Module>/wse2_inv.ini
    if (AsciiEqualsIgnoreCase(key, "enable_log")) {
        outLayer.has_enable_log = true;
        outLayer.enable_log = bval;
        return true;
    }
    if (AsciiEqualsIgnoreCase(key, "use_list_inventory")) {
        outLayer.has_use_list_inventory = true;
        outLayer.use_list_inventory = bval;
        return true;
    }
    if (AsciiEqualsIgnoreCase(key, "can_stash_horses")) {
        outLayer.has_can_stash_horses = true;
        outLayer.can_stash_horses = bval;
        return true;
    }

    if (scope == ConfigScope::GlobalRoot) {
        return false;
    }

    // Module-integration keys accepted strictly from <Module>/wse2_inv.ini
    if (AsciiEqualsIgnoreCase(key, "use_dynamic_inventory")) {
        outLayer.has_use_dynamic_inventory = true;
        outLayer.use_dynamic_inventory = bval;
        return true;
    }
    if (AsciiEqualsIgnoreCase(key, "stack_consumables_by_unit")) {
        outLayer.has_stack_consumables_by_unit = true;
        outLayer.stack_consumables_by_unit = bval;
        return true;
    }
    if (AsciiEqualsIgnoreCase(key, "disable_inventory_speed_penalty")) {
        if (ival < 0 || ival > 2) return false;
        outLayer.has_disable_inventory_speed_penalty = true;
        outLayer.disable_inventory_speed_penalty = ival;
        return true;
    }

    outLayer.customInts[NormalizeAsciiIdentifier(key)] = ival;
    return true;
}

void ParseConfigText(const char* text,
                     size_t len,
                     ConfigLayer& outLayer,
                     ConfigScope scope) {
    outLayer = {};
    if (!text || len == 0) return;

    std::string_view full(text, len);
    if (full.size() >= 3 &&
        static_cast<uint8_t>(full[0]) == 0xEF &&
        static_cast<uint8_t>(full[1]) == 0xBB &&
        static_cast<uint8_t>(full[2]) == 0xBF) {
        full.remove_prefix(3);
    }

    // Plain flat key = value lines are active by default; an optional legacy [global]
    // header stays active, while any other [section] header is skipped so stale
    // per-module sections never leak into the active scope.
    bool inActiveSection = true;

    size_t pos = 0;
    while (pos < full.size()) {
        const size_t nl = full.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? full.substr(pos)
            : full.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? full.size() : nl + 1;

        const size_t commentPos = rawLine.find_first_of(";#");
        if (commentPos != std::string_view::npos) {
            rawLine = rawLine.substr(0, commentPos);
        }

        const std::string_view trimmed = TrimAsciiWhitespace(rawLine);
        if (trimmed.empty()) continue;

        if (trimmed.front() == '[' && trimmed.back() == ']') {
            const std::string_view secName = TrimAsciiWhitespace(
                trimmed.substr(1, trimmed.size() - 2));
            inActiveSection = AsciiEqualsIgnoreCase(secName, "global");
            continue;
        }

        if (inActiveSection) {
            ParseConfigKeyValueLine(trimmed.data(), trimmed.size(), outLayer, scope);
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

InvConfig ResolveConfig(const ConfigLayer& globalRootLayer,
                        const ConfigLayer& moduleLayer) {
    InvConfig cfg{};
    ApplyConfigLayer(cfg, globalRootLayer);
    ApplyConfigLayer(cfg, moduleLayer);
    NormalizeConfig(cfg);
    return cfg;
}

int32_t GetConfigInt(const InvConfig& cfg, std::string_view key, int32_t defaultVal) {
    const std::string normKey = NormalizeAsciiIdentifier(key);
    if (normKey.empty()) return defaultVal;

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

using CoreGameInitFn = void(*)(void* coreGame);

CoreGameInitFn          g_origCoreGameInit = nullptr;
ConfigFinalizedCallback g_onFinalized      = nullptr;
bool                    g_configFinalized  = false;

bool ReadIniFileAtWidePath(const std::wstring& iniPath, const char* label, std::string& outText) {
    outText.clear();
    if (iniPath.empty()) {
        return false;
    }

    HANDLE hFile = CreateFileW(iniPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    constexpr LONGLONG kMaxIniBytes = 1024LL * 1024LL;
    LARGE_INTEGER sz{};
    bool ok = false;
    if (GetFileSizeEx(hFile, &sz) && sz.QuadPart >= 0) {
        if (sz.QuadPart > kMaxIniBytes) {
            LogWarn("%s exceeds %lld bytes (%lld bytes); ignoring",
                    label, static_cast<long long>(kMaxIniBytes), static_cast<long long>(sz.QuadPart));
        } else if (sz.QuadPart == 0) {
            ok = true;
        } else {
            outText.resize(static_cast<size_t>(sz.QuadPart));
            DWORD totalRead = 0;
            const DWORD target = static_cast<DWORD>(sz.QuadPart);
            ok = true;
            while (totalRead < target) {
                DWORD chunk = 0;
                if (!ReadFile(hFile, outText.data() + totalRead, target - totalRead, &chunk, nullptr) ||
                    chunk == 0) {
                    ok = false;
                    break;
                }
                totalRead += chunk;
            }
            if (ok) {
                outText.resize(totalRead);
            } else {
                outText.clear();
            }
        }
    }
    CloseHandle(hFile);
    return ok;
}

void HookCoreGameInitialize(void* coreGame) {
    if (g_origCoreGameInit) {
        g_origCoreGameInit(coreGame);
    }

    if (!g_configFinalized) {
        g_configFinalized = true;
        const char* modName = "";
        const char* modPath = "";
        if (g_gameBase) {
            const auto* modStr = GamePtr<const RglString*>(rva::g_moduleName);
            if (modStr) {
                modName = modStr->c_str();
            }
            const auto* pathStr = GamePtr<const RglString*>(rva::g_modulePath);
            if (pathStr) {
                modPath = pathStr->c_str();
            }
        }
        FinalizeRuntimeConfig(modName, modPath);
        if (g_onFinalized) {
            g_onFinalized();
        }
    }
}

} // namespace

bool LoadRootWse2InvIniFromDisk(std::string& outText) {
    const std::wstring iniPath = BuildDllSiblingPath(L"wse2_inv.ini");
    return ReadIniFileAtWidePath(iniPath, "root wse2_inv.ini", outText);
}

bool LoadModuleWse2InvIniFromDisk(const char* currentModulePath, std::string& outText) {
    outText.clear();
    if (!currentModulePath || currentModulePath[0] == '\0') {
        return false;
    }

    std::wstring baseW = MultiByteToWide(currentModulePath, CP_ACP);
    if (baseW.empty()) {
        return false;
    }
    if (baseW.back() != L'\\' && baseW.back() != L'/') {
        baseW.push_back(L'\\');
    }
    baseW.append(L"wse2_inv.ini");
    const std::wstring fullW = ToExtendedWidePathIfNeeded(std::move(baseW));
    return ReadIniFileAtWidePath(fullW, "module wse2_inv.ini", outText);
}

void FinalizeRuntimeConfig(const char* currentModuleName, const char* currentModulePath) {
    std::string rootText;
    const bool hasRootIni = LoadRootWse2InvIniFromDisk(rootText);
    ConfigLayer rootLayer{};
    if (hasRootIni) {
        ParseConfigText(rootText.data(), rootText.size(), rootLayer, ConfigScope::GlobalRoot);
    }

    std::string modText;
    const bool hasModIni = LoadModuleWse2InvIniFromDisk(currentModulePath, modText);
    ConfigLayer modLayer{};
    if (hasModIni) {
        ParseConfigText(modText.data(), modText.size(), modLayer, ConfigScope::Module);
    }

    g_config = ResolveConfig(rootLayer, modLayer);
    InitLog(g_config.enable_log);

    LogInfo("Module='%s' | root wse2_inv.ini=%s | module wse2_inv.ini=%s | effective config: "
            "use_list_inventory=%d use_dynamic_inventory=%d stack_consumables_by_unit=%d "
            "can_stash_horses=%d disable_inventory_speed_penalty=%d",
            currentModuleName ? currentModuleName : "",
            hasRootIni ? "loaded" : "missing",
            hasModIni ? "loaded" : "missing",
            g_config.use_list_inventory ? 1 : 0,
            g_config.use_dynamic_inventory ? 1 : 0,
            g_config.stack_consumables_by_unit ? 1 : 0,
            g_config.can_stash_horses ? 1 : 0,
            g_config.disable_inventory_speed_penalty);
}

bool InstallConfigLifecycleHooks(ConfigFinalizedCallback onFinalized) {
    g_onFinalized = onFinalized;
    return InstallHookT("mbCoreGame::initialize",
                        rva::mbCoreGame_initialize,
                        prolog::mbCoreGame_initialize,
                        sizeof(prolog::mbCoreGame_initialize),
                        &HookCoreGameInitialize,
                        &g_origCoreGameInit);
}

#endif // _WIN32

} // namespace wse2inv
