#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace wse2inv {

// 5 orthogonal switches + diagnostic log toggle (all default to false/0), plus
// arbitrary custom integer keys merged across module.ini < [global] < [module:<ModDir>].
// disable_inventory_speed_penalty:
//   0 = vanilla (all parties incur cargo weight & spare horse speed modifiers)
//   1 = bypass inventory speed scan for all parties
//   2 = bypass inventory speed scan for the player's main party only
struct InvConfig {
    bool    enable_log                      = false;
    bool    use_list_inventory              = false;
    bool    use_dynamic_inventory           = false;
    bool    stack_consumables_by_unit       = false;
    bool    can_stash_horses                = false;
    int32_t disable_inventory_speed_penalty = 0;

    std::unordered_map<std::string, int32_t> customInts;
};

// Tracks which keys were explicitly present in a given INI layer so higher-priority
// layers only override explicitly declared keys.
struct ConfigLayer {
    bool    has_enable_log                      = false;
    bool    enable_log                          = false;

    bool    has_use_list_inventory              = false;
    bool    use_list_inventory                  = false;

    bool    has_use_dynamic_inventory           = false;
    bool    use_dynamic_inventory               = false;

    bool    has_stack_consumables_by_unit       = false;
    bool    stack_consumables_by_unit           = false;

    bool    has_can_stash_horses                = false;
    bool    can_stash_horses                    = false;

    bool    has_disable_inventory_speed_penalty = false;
    int32_t disable_inventory_speed_penalty     = 0;

    std::unordered_map<std::string, int32_t> customInts;
};

// Pure parsing & resolution functions (unit-testable on Linux host without Windows).
bool ParseConfigKeyValueLine(const char* line, size_t len, ConfigLayer& outLayer);

void ParseWse2InvIniText(const char* text,
                         size_t len,
                         const char* currentModuleName,
                         ConfigLayer& outGlobal,
                         ConfigLayer& outModuleOverride);

void ApplyConfigLayer(InvConfig& dst, const ConfigLayer& layer);

// Enforces coupling & range rules:
//   - use_dynamic_inventory == 1 => use_list_inventory = 1
//   - use_dynamic_inventory == 0 => stack_consumables_by_unit = 0
//   - disable_inventory_speed_penalty outside [0, 2] => 0
void NormalizeConfig(InvConfig& cfg);

InvConfig ResolveConfig(const ConfigLayer& moduleIniLayer,
                        const ConfigLayer& wse2GlobalLayer,
                        const ConfigLayer& wse2ModuleLayer);

// Queries effective integer config value after trimming surrounding ASCII whitespace,
// lowercasing ASCII letters, and normalizing ' ' to '_': checks normalized built-in
// switches first, then customInts, then defaultVal.
int32_t GetConfigInt(const InvConfig& cfg, std::string_view key, int32_t defaultVal = 0);

// Runtime global config instance
extern InvConfig   g_config;
extern ConfigLayer g_moduleIniLayer;

#ifdef _WIN32
// Loads raw wse2_inv.ini text from next to XINPUT1_3.dll into memory.
bool LoadWse2InvIniFromDisk(std::string& outText);

// Finalizes g_config from g_moduleIniLayer + wse2_inv.ini ([global] & [module:<modName>]).
void FinalizeRuntimeConfig(const char* currentModuleName);

// Installs parseModuleIniLine and mbCoreGame::initialize hooks to capture module.ini
// keys before native boolean-only option handling and invoke onConfigFinalized right after module.ini finishes.
using ConfigFinalizedCallback = void(*)();
bool InstallConfigLifecycleHooks(ConfigFinalizedCallback onFinalized);
#endif

} // namespace wse2inv
