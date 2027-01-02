#include "core/lua_bridge.hpp"
#include "core/common.hpp"
#include "core/config.hpp"
#include "core/csv_table.hpp"
#include "core/dyn_hooks.hpp"
#include "core/hook.hpp"
#include "core/inv_core_logic.hpp"
#include "core/storage_adapter.hpp"
#include "ui/list_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#ifndef WSE2_INV_VERSION
#define WSE2_INV_VERSION "dev"
#endif

namespace wse2inv {

struct lua_State;

namespace {

constexpr int LUA_GLOBALSINDEX = -10002;
constexpr int LUA_TNIL         = 0;
constexpr int LUA_TBOOLEAN     = 1;
constexpr int LUA_TNUMBER      = 3;
constexpr int LUA_TSTRING      = 4;
constexpr int LUA_TTABLE       = 5;
constexpr int LUA_TFUNCTION    = 6;

using lua_CFunction = int(*)(lua_State*);
using lua_Integer   = ptrdiff_t;
using lua_Number    = double;

struct LuaApi {
    bool loaded = false;

    int(*gettop)(lua_State*)                                          = nullptr;
    void(*settop)(lua_State*, int)                                    = nullptr;
    int(*checkstack)(lua_State*, int)                                 = nullptr;
    int(*type)(lua_State*, int)                                       = nullptr;
    int(*isnumber)(lua_State*, int)                                   = nullptr;
    int(*toboolean)(lua_State*, int)                                  = nullptr;
    lua_Integer(*tointeger)(lua_State*, int)                          = nullptr;
    lua_Number(*tonumber)(lua_State*, int)                            = nullptr;
    const char*(*tolstring)(lua_State*, int, size_t*)                 = nullptr;
    void(*pushnil)(lua_State*)                                        = nullptr;
    void(*pushboolean)(lua_State*, int)                               = nullptr;
    void(*pushinteger)(lua_State*, lua_Integer)                       = nullptr;
    void(*pushlstring)(lua_State*, const char*, size_t)               = nullptr;
    void(*pushstring)(lua_State*, const char*)                        = nullptr;
    void(*pushcclosure)(lua_State*, lua_CFunction, int)               = nullptr;
    void(*createtable)(lua_State*, int, int)                          = nullptr;
    void(*getfield)(lua_State*, int, const char*)                     = nullptr;
    void(*setfield)(lua_State*, int, const char*)                     = nullptr;
    int(*pcall)(lua_State*, int, int, int)                            = nullptr;
};

using LuaDoMainScriptFn = void(*)(void*);
using LuaDtorFn         = void(*)(void*);

LuaApi            g_luaApi{};
lua_State*        g_boundLuaState      = nullptr;
CsvTable          g_pluginCsv{};
bool              g_doMainScriptHooked = false;
bool              g_dtorHooked         = false;
LuaDoMainScriptFn g_origDoMainScript   = nullptr;
LuaDtorFn         g_origLuaDtor        = nullptr;

constexpr uintptr_t kLuaReadyOffset  = 0x539c; // g_luaManager::luaStateIsReady
constexpr uintptr_t kLangNameOffset  = 0x00c8; // g_languageManager::m_languageName (rglString)
constexpr int64_t   kMaxCsvFileBytes = 16LL * 1024LL * 1024LL;

bool EnsureLuaApiLoaded() {
    if (g_luaApi.loaded) return true;
    HMODULE mod = GetModuleHandleA("lua5164.dll");
    if (!mod) return false;

    auto resolve = [&](auto& fnPtr, const char* sym) -> bool {
        fnPtr = reinterpret_cast<std::remove_reference_t<decltype(fnPtr)>>(
            GetProcAddress(mod, sym));
        return fnPtr != nullptr;
    };

    const bool ok =
        resolve(g_luaApi.gettop, "lua_gettop") &&
        resolve(g_luaApi.settop, "lua_settop") &&
        resolve(g_luaApi.checkstack, "lua_checkstack") &&
        resolve(g_luaApi.type, "lua_type") &&
        resolve(g_luaApi.isnumber, "lua_isnumber") &&
        resolve(g_luaApi.toboolean, "lua_toboolean") &&
        resolve(g_luaApi.tointeger, "lua_tointeger") &&
        resolve(g_luaApi.tonumber, "lua_tonumber") &&
        resolve(g_luaApi.tolstring, "lua_tolstring") &&
        resolve(g_luaApi.pushnil, "lua_pushnil") &&
        resolve(g_luaApi.pushboolean, "lua_pushboolean") &&
        resolve(g_luaApi.pushinteger, "lua_pushinteger") &&
        resolve(g_luaApi.pushlstring, "lua_pushlstring") &&
        resolve(g_luaApi.pushstring, "lua_pushstring") &&
        resolve(g_luaApi.pushcclosure, "lua_pushcclosure") &&
        resolve(g_luaApi.createtable, "lua_createtable") &&
        resolve(g_luaApi.getfield, "lua_getfield") &&
        resolve(g_luaApi.setfield, "lua_setfield") &&
        resolve(g_luaApi.pcall, "lua_pcall");

    if (!ok) {
        g_luaApi = {};
        LogWarn("Failed to resolve one or more Lua C API symbols from lua5164.dll");
        return false;
    }

    g_luaApi.loaded = true;
    return true;
}

class LuaStackGuard {
public:
    explicit LuaStackGuard(lua_State* L)
        : state_(L), top_((L && g_luaApi.loaded) ? g_luaApi.gettop(L) : 0) {}

    ~LuaStackGuard() {
        if (state_ && g_luaApi.loaded) {
            g_luaApi.settop(state_, top_);
        }
    }

    LuaStackGuard(const LuaStackGuard&) = delete;
    LuaStackGuard& operator=(const LuaStackGuard&) = delete;

private:
    lua_State* state_;
    int        top_;
};

bool IsLuaReadyForCallbacks() {
    if (!g_gameBase || !g_luaApi.loaded || !g_boundLuaState) return false;
    return (*GamePtr<const uint8_t*>(rva::g_luaManager + kLuaReadyOffset) != 0);
}

int64_t DoubleToInt64Safe(double v, int64_t fallback = 0) {
    if (!std::isfinite(v)) return fallback;
    constexpr double kMinI64 = -9223372036854775808.0;
    constexpr double kMaxI64 =  9223372036854775808.0;
    if (v < kMinI64 || v >= kMaxI64) return fallback;
    return static_cast<int64_t>(v);
}

std::string_view ReadLuaStringView(lua_State* L, int idx) {
    if (g_luaApi.type(L, idx) != LUA_TSTRING) return {};
    size_t len = 0;
    const char* p = g_luaApi.tolstring(L, idx, &len);
    return (p && len > 0) ? std::string_view(p, len) : std::string_view{};
}

int32_t ReadLuaInt32(lua_State* L, int idx, int32_t defaultVal = 0) {
    if (!g_luaApi.isnumber(L, idx)) return defaultVal;
    return static_cast<int32_t>(g_luaApi.tointeger(L, idx));
}

uint32_t ReadLuaArgbColor(lua_State* L, int idx, uint32_t defaultVal = 0U) {
    if (!g_luaApi.isnumber(L, idx)) return defaultVal;
    const int64_t n = DoubleToInt64Safe(g_luaApi.tonumber(L, idx), static_cast<int64_t>(defaultVal));
    return static_cast<uint32_t>(n);
}

const char* GetCurrentLanguageCstr() {
    if (!g_gameBase) return "en";
    const auto* langStr = GamePtr<const RglString*>(rva::g_languageManager + kLangNameOffset);
    if (langStr && langStr->c_str()[0] != '\0') {
        return langStr->c_str();
    }
    return "en";
}

const char* GetModuleNameCstr() {
    if (!g_gameBase) return "";
    const auto* s = GamePtr<const RglString*>(rva::g_moduleName);
    return s ? s->c_str() : "";
}

const char* GetModulePathCstr() {
    if (!g_gameBase) return "";
    const auto* s = GamePtr<const RglString*>(rva::g_modulePath);
    return s ? s->c_str() : "";
}

std::wstring MultiByteToWide(std::string_view src, UINT codePage) {
    if (src.empty()) return {};
    const int needed = MultiByteToWideChar(
        codePage, 0, src.data(), static_cast<int>(src.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        codePage, 0, src.data(), static_cast<int>(src.size()), out.data(), needed);
    return out;
}

bool ReadModuleRelativeCsvFile(std::string_view relPath, std::string& outData) {
    outData.clear();
    if (!IsSafeRelativeCsvPath(relPath)) return false;

    const char* modPath = GetModulePathCstr();
    if (!modPath || modPath[0] == '\0') return false;

    std::wstring baseW = MultiByteToWide(modPath, CP_ACP);
    std::wstring relW  = MultiByteToWide(relPath, CP_UTF8);
    if (baseW.empty() || relW.empty()) return false;

    if (baseW.back() != L'\\' && baseW.back() != L'/') {
        baseW.push_back(L'\\');
    }
    std::wstring fullW = wse2inv::ToExtendedWidePathIfNeeded(baseW + relW);

    HANDLE hFile = CreateFileW(fullW.c_str(),
                               GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr,
                               OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL,
                               nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    bool ok = false;
    if (GetFileSizeEx(hFile, &sz) && sz.QuadPart >= 0 && sz.QuadPart <= kMaxCsvFileBytes) {
        if (sz.QuadPart == 0) {
            ok = true;
        } else {
            outData.resize(static_cast<size_t>(sz.QuadPart));
            DWORD totalRead = 0;
            const DWORD target = static_cast<DWORD>(sz.QuadPart);
            ok = true;
            while (totalRead < target) {
                DWORD chunk = 0;
                if (!ReadFile(hFile, outData.data() + totalRead, target - totalRead, &chunk, nullptr) ||
                    chunk == 0) {
                    ok = false;
                    break;
                }
                totalRead += chunk;
            }
            if (ok) {
                outData.resize(totalRead);
            } else {
                outData.clear();
            }
        }
    }
    CloseHandle(hFile);
    return ok;
}

void LogLuaCallError(lua_State* L, const char* kind, const char* name) {
    const char* msg = (g_luaApi.type(L, -1) == LUA_TSTRING)
        ? g_luaApi.tolstring(L, -1, nullptr)
        : "<non-string error>";
    LogWarn("Lua %s '%s' failed: %s", kind, name ? name : "", msg ? msg : "");
}

bool PushLuaCallback(lua_State* L, const char* name, int extraSlots = 6) {
    if (!g_luaApi.checkstack(L, 4 + extraSlots)) return false;
    g_luaApi.getfield(L, LUA_GLOBALSINDEX, "wse2_inv");
    if (g_luaApi.type(L, -1) != LUA_TTABLE) return false;
    g_luaApi.getfield(L, -1, "callbacks");
    if (g_luaApi.type(L, -1) != LUA_TTABLE) return false;
    g_luaApi.getfield(L, -1, name);
    return g_luaApi.type(L, -1) == LUA_TFUNCTION;
}

void RegisterLuaFunc(lua_State* L, const char* name, lua_CFunction fn) {
    g_luaApi.pushcclosure(L, fn, 0);
    g_luaApi.setfield(L, -2, name);
}

// ===========================================================================
// Unconditional wse2_inv.* Bindings
// ===========================================================================

int LuaGetVersion(lua_State* L) {
    g_luaApi.pushstring(L, WSE2_INV_VERSION);
    return 1;
}

int LuaGetLanguage(lua_State* L) {
    g_luaApi.pushstring(L, GetCurrentLanguageCstr());
    return 1;
}

int LuaGetModuleName(lua_State* L) {
    g_luaApi.pushstring(L, GetModuleNameCstr());
    return 1;
}

int LuaGetModulePath(lua_State* L) {
    g_luaApi.pushstring(L, GetModulePathCstr());
    return 1;
}

int LuaGetNumItems(lua_State* L) {
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(GetNumItemKinds()));
    return 1;
}

int LuaGetConfig(lua_State* L) {
    const std::string_view key = ReadLuaStringView(L, 1);
    const int32_t defaultVal   = ReadLuaInt32(L, 2, 0);
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(GetConfigInt(g_config, key, defaultVal)));
    return 1;
}

int LuaLoc(lua_State* L) {
    const std::string_view key = ReadLuaStringView(L, 1);
    if (key.empty()) {
        if (g_luaApi.type(L, 2) == LUA_TSTRING) {
            const std::string_view fb = ReadLuaStringView(L, 2);
            g_luaApi.pushlstring(L, fb.data(), fb.size());
        } else {
            g_luaApi.pushlstring(L, "", 0);
        }
        return 1;
    }

    if (const std::string* hit = g_pluginCsv.Find(key)) {
        g_luaApi.pushlstring(L, hit->data(), hit->size());
        return 1;
    }

    if (g_gameBase) {
        const char* txt = nullptr;
        {
            std::string keyBuf(key);
            RglString rKey{};
            using CtorCstrFn = RglString*(*)(RglString*, const char*);
            using TryGetFn   = RglString*(*)(void*, const RglString*);
            using DtorFn     = void(*)(RglString*);
            GamePtr<CtorCstrFn>(rva::rglString_ctorCstr)(&rKey, keyBuf.c_str());
            RglString* nativeHit = GamePtr<TryGetFn>(rva::mbLanguageManager_tryGetText)(
                GamePtr<void*>(rva::g_languageManager), &rKey);
            if (nativeHit && nativeHit->c_str()[0] != '\0') {
                txt = nativeHit->c_str();
            }
            GamePtr<DtorFn>(rva::rglString_dtor)(&rKey);
        }
        if (txt) {
            g_luaApi.pushstring(L, txt);
            return 1;
        }
    }

    if (g_luaApi.type(L, 2) == LUA_TSTRING) {
        const std::string_view fb = ReadLuaStringView(L, 2);
        g_luaApi.pushlstring(L, fb.data(), fb.size());
        return 1;
    }

    g_luaApi.pushlstring(L, key.data(), key.size());
    return 1;
}

int LuaLoadCsv(lua_State* L) {
    const std::string_view relPath = ReadLuaStringView(L, 1);
    std::string data;
    if (!ReadModuleRelativeCsvFile(relPath, data)) {
        g_luaApi.pushboolean(L, 0);
        g_luaApi.pushinteger(L, 0);
        return 2;
    }
    const size_t count = g_pluginCsv.LoadBuffer(data);
    g_luaApi.pushboolean(L, 1);
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(count));
    return 2;
}

int LuaLoadLocaleCsv(lua_State* L) {
    std::string_view dirRelPath = ReadLuaStringView(L, 1);
    const std::string_view filename = ReadLuaStringView(L, 2);
    if (!IsSafeRelativeCsvPath(dirRelPath) || !IsSafeRelativeCsvPath(filename)) {
        g_luaApi.pushboolean(L, 0);
        g_luaApi.pushinteger(L, 0);
        return 2;
    }

    while (!dirRelPath.empty() && (dirRelPath.back() == '/' || dirRelPath.back() == '\\')) {
        dirRelPath.remove_suffix(1);
    }

    size_t totalCount = 0;
    bool loadedAny = false;
    std::string data;

    std::string enPath(dirRelPath);
    enPath.append("/en/");
    enPath.append(filename);
    if (ReadModuleRelativeCsvFile(enPath, data)) {
        totalCount += g_pluginCsv.LoadBuffer(data);
        loadedAny = true;
    }

    const std::string_view lang = GetCurrentLanguageCstr();
    if (!lang.empty() && !AsciiEqualsIgnoreCase(lang, "en")) {
        std::string langPath(dirRelPath);
        langPath.push_back('/');
        langPath.append(lang);
        langPath.push_back('/');
        langPath.append(filename);
        if (ReadModuleRelativeCsvFile(langPath, data)) {
            totalCount += g_pluginCsv.LoadBuffer(data);
            loadedAny = true;
        }
    }

    g_luaApi.pushboolean(L, loadedAny ? 1 : 0);
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(totalCount));
    return 2;
}

int LuaClearCsv(lua_State*) {
    g_pluginCsv.Clear();
    return 0;
}

int LuaIsWindowOpen(lua_State* L) {
    g_luaApi.pushboolean(L, IsListInventoryWindowOpen() ? 1 : 0);
    return 1;
}

// ===========================================================================
// List-Only wse2_inv.* Bindings (use_list_inventory == 1)
// ===========================================================================

int LuaSetLeftTitle(lua_State* L) {
    const std::string_view text = ReadLuaStringView(L, 1);
    std::string buf(text);
    SetInventoryLeftTitleOverride(buf.c_str());
    return 0;
}

int LuaIsItemLocked(lua_State* L) {
    const int32_t itemId = ReadLuaInt32(L, 1, -1);
    const int32_t imod   = ReadLuaInt32(L, 2, 0);
    g_luaApi.pushboolean(L, IsListItemLocked(itemId, imod) ? 1 : 0);
    return 1;
}

int LuaSetLeftOrderedSlots(lua_State* L) {
    const int top = g_luaApi.gettop(L);
    bool enabled = true;
    if (top >= 1 && g_luaApi.type(L, 1) != LUA_TNIL) {
        if (g_luaApi.type(L, 1) == LUA_TBOOLEAN) {
            enabled = (g_luaApi.toboolean(L, 1) != 0);
        } else {
            enabled = (ReadLuaInt32(L, 1, 1) != 0);
        }
    }
    const int32_t targetTroopNo = (enabled && top >= 2) ? ReadLuaInt32(L, 2, -1) : -1;
    SetInventoryLeftOrderedSlotsOverride(enabled, targetTroopNo);
    return 0;
}

// ===========================================================================
// Dynamic wse2_inv.* Bindings (use_dynamic_inventory == 1)
// ===========================================================================

int LuaSlotGetQuantity(lua_State* L) {
    const int32_t troopNo = ReadLuaInt32(L, 1, -1);
    const int32_t slotNo  = ReadLuaInt32(L, 2, -1);
    int32_t qty = 0;
    if (const auto st = ResolveTroopStorage(GetGame(), troopNo)) {
        qty = op4000::SlotGetQuantity(st.troop->equipment(), *st.dyn, slotNo);
    }
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(qty));
    return 1;
}

int LuaSlotSetQuantity(lua_State* L) {
    const int32_t troopNo = ReadLuaInt32(L, 1, -1);
    const int32_t slotNo  = ReadLuaInt32(L, 2, -1);
    const int32_t qty     = ReadLuaInt32(L, 3, 0);
    if (const auto st = ResolveTroopStorage(GetGame(), troopNo)) {
        op4000::SlotSetQuantity(st.troop->equipment(), *st.dyn, slotNo, qty);
    }
    return 0;
}

int LuaSlotAddQuantity(lua_State* L) {
    const int32_t troopNo = ReadLuaInt32(L, 1, -1);
    const int32_t slotNo  = ReadLuaInt32(L, 2, -1);
    const int32_t delta   = ReadLuaInt32(L, 3, 0);
    int32_t result = 0;
    if (const auto st = ResolveTroopStorage(GetGame(), troopNo)) {
        result = op4000::SlotAddQuantity(st.troop->equipment(), *st.dyn, slotNo, delta);
    }
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(result));
    return 1;
}

int LuaMoveSlotItem(lua_State* L) {
    const int32_t srcNo   = ReadLuaInt32(L, 1, -1);
    const int32_t srcSlot = ReadLuaInt32(L, 2, -1);
    const int32_t dstNo   = ReadLuaInt32(L, 3, -1);
    const int32_t dstSlot = ReadLuaInt32(L, 4, -1);
    const int32_t moveQty = ReadLuaInt32(L, 5, 0);
    MbGame* game = GetGame();
    int32_t landedSlot = -1;
    const auto src = ResolveTroopStorage(game, srcNo);
    const auto dst = ResolveTroopStorage(game, dstNo);
    if (src && dst) {
        landedSlot = op4000::MoveSlotItem(
            src.troop->equipment(), *src.dyn, srcSlot,
            dst.troop->equipment(), *dst.dyn, dstSlot,
            moveQty, srcNo == dstNo,
            QueryEngineItemMeta, g_config.stack_consumables_by_unit,
            IsPreOpenOrderedNoMergeTroop(dstNo));
    }
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(landedSlot));
    return 1;
}

int LuaCopyInventory(lua_State* L) {
    const int32_t dstNo = ReadLuaInt32(L, 1, -1);
    const int32_t srcNo = ReadLuaInt32(L, 2, -1);
    const int32_t mode  = ReadLuaInt32(L, 3, 0);
    MbGame* game = GetGame();
    const auto dst = ResolveTroopStorage(game, dstNo);
    const auto src = ResolveTroopStorage(game, srcNo);
    if (dst && src) {
        op4000::CopyInventory(dst.troop->equipment(), *dst.dyn,
                              src.troop->equipment(), *src.dyn,
                              mode, QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }
    return 0;
}

int LuaFindItemSlot(lua_State* L) {
    const int32_t troopNo   = ReadLuaInt32(L, 1, -1);
    const int32_t itemId    = ReadLuaInt32(L, 2, -1);
    const int32_t imod      = ReadLuaInt32(L, 3, -1);
    const int32_t startSlot = ReadLuaInt32(L, 4, kNumEquipSlots);
    const TroopDynInv* dyn  = GetTroopDynInv(troopNo);
    const int32_t found     = dyn ? op4000::FindItemSlot(*dyn, itemId, imod, startSlot) : -1;
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(found));
    return 1;
}

int LuaOpenChest(lua_State* L) {
    const int32_t chestTroopNo = ReadLuaInt32(L, 1, -1);
    RequestOpenInventoryChest(chestTroopNo);
    return 0;
}

int LuaSetStatusBarText(lua_State* L) {
    const std::string left(ReadLuaStringView(L, 1));
    const uint32_t    leftCol   = ReadLuaArgbColor(L, 2, 0U);
    const std::string right(ReadLuaStringView(L, 3));
    const uint32_t    rightCol  = ReadLuaArgbColor(L, 4, 0U);
    const std::string center(ReadLuaStringView(L, 5));
    const uint32_t    centerCol = ReadLuaArgbColor(L, 6, 0U);
    SetInventoryStatusBarOverride(left.c_str(), leftCol,
                                  right.c_str(), rightCol,
                                  center.c_str(), centerCol);
    return 0;
}

int LuaSetStatusBarTooltip(lua_State* L) {
    const std::string s1(ReadLuaStringView(L, 1));
    const std::string s2(ReadLuaStringView(L, 2));
    const std::string s3(ReadLuaStringView(L, 3));
    const std::string s4(ReadLuaStringView(L, 4));
    SetInventoryStatusBarTooltipOverride(s1.c_str(), s2.c_str(), s3.c_str(), s4.c_str());
    return 0;
}

void BindWse2InvTable(lua_State* L) {
    LuaStackGuard guard(L);
    g_luaApi.createtable(L, 0, 26);

    // Subtables for module callbacks & opcode 4013 handlers
    g_luaApi.createtable(L, 0, 4);
    g_luaApi.setfield(L, -2, "callbacks");
    g_luaApi.createtable(L, 0, 8);
    g_luaApi.setfield(L, -2, "handlers");

    // Unconditional APIs
    RegisterLuaFunc(L, "getVersion", &LuaGetVersion);
    RegisterLuaFunc(L, "getLanguage", &LuaGetLanguage);
    RegisterLuaFunc(L, "getModuleName", &LuaGetModuleName);
    RegisterLuaFunc(L, "getModulePath", &LuaGetModulePath);
    RegisterLuaFunc(L, "getNumItems", &LuaGetNumItems);
    RegisterLuaFunc(L, "getConfig", &LuaGetConfig);
    RegisterLuaFunc(L, "loc", &LuaLoc);
    RegisterLuaFunc(L, "loadCsv", &LuaLoadCsv);
    RegisterLuaFunc(L, "loadLocaleCsv", &LuaLoadLocaleCsv);
    RegisterLuaFunc(L, "clearCsv", &LuaClearCsv);
    RegisterLuaFunc(L, "isWindowOpen", &LuaIsWindowOpen);

    // List-only gated APIs
    if (g_config.use_list_inventory) {
        RegisterLuaFunc(L, "setLeftTitle", &LuaSetLeftTitle);
        RegisterLuaFunc(L, "isItemLocked", &LuaIsItemLocked);
        RegisterLuaFunc(L, "setLeftOrderedSlots", &LuaSetLeftOrderedSlots);
    }

    // Dynamic gated APIs
    if (g_config.use_dynamic_inventory) {
        RegisterLuaFunc(L, "slotGetQuantity", &LuaSlotGetQuantity);
        RegisterLuaFunc(L, "slotSetQuantity", &LuaSlotSetQuantity);
        RegisterLuaFunc(L, "slotAddQuantity", &LuaSlotAddQuantity);
        RegisterLuaFunc(L, "moveSlotItem", &LuaMoveSlotItem);
        RegisterLuaFunc(L, "copyInventory", &LuaCopyInventory);
        RegisterLuaFunc(L, "findItemSlot", &LuaFindItemSlot);
        RegisterLuaFunc(L, "openChest", &LuaOpenChest);
        RegisterLuaFunc(L, "setStatusBarText", &LuaSetStatusBarText);
        RegisterLuaFunc(L, "setStatusBarTooltip", &LuaSetStatusBarTooltip);
    }

    g_luaApi.setfield(L, LUA_GLOBALSINDEX, "wse2_inv");
}

void HookLuaDoMainScript(void* mgr) {
    if (g_gameBase && EnsureLuaApiLoaded()) {
        lua_State* L = *GamePtr<lua_State**>(rva::g_luaManager);
        if (L) {
            g_boundLuaState = L;
            BindWse2InvTable(L);
            LogInfo("Bound _G.wse2_inv to Lua state %p (list=%d, dyn=%d)",
                    static_cast<void*>(L),
                    g_config.use_list_inventory ? 1 : 0,
                    g_config.use_dynamic_inventory ? 1 : 0);
        }
    }
    if (g_origDoMainScript) {
        g_origDoMainScript(mgr);
    }
}

void HookLuaDtor(void* mgr) {
    g_boundLuaState = nullptr;
    g_pluginCsv.Clear();
    if (g_origLuaDtor) {
        g_origLuaDtor(mgr);
    }
}

} // namespace

bool InstallLuaBridgeHooks() {
    if (!g_doMainScriptHooked) {
        g_doMainScriptHooked = InstallHookT("WSELuaManager::doMainScript",
                                            rva::WSELuaManager_doMainScript,
                                            prolog::WSELuaManager_doMainScript,
                                            sizeof(prolog::WSELuaManager_doMainScript),
                                            &HookLuaDoMainScript,
                                            &g_origDoMainScript);
    }
    if (!g_dtorHooked) {
        g_dtorHooked = InstallHookT("WSELuaManager::~WSELuaManager",
                                    rva::WSELuaManager_dtor,
                                    prolog::WSELuaManager_dtor,
                                    sizeof(prolog::WSELuaManager_dtor),
                                    &HookLuaDtor,
                                    &g_origLuaDtor);
    }
    return g_doMainScriptHooked && g_dtorHooked;
}

LuaSwitchDecision TryLuaCanSwitchInventoryTroop(int32_t troopNo, int32_t mode) {
    if (!IsLuaReadyForCallbacks()) return LuaSwitchDecision::Fallback;
    lua_State* L = g_boundLuaState;
    LuaStackGuard guard(L);
    if (!PushLuaCallback(L, "canSwitchInventoryTroop")) {
        return LuaSwitchDecision::Fallback;
    }

    ScopedModVmStateGuard vmGuard;
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(troopNo));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(mode));
    if (g_luaApi.pcall(L, 2, 1, 0) != 0) {
        LogLuaCallError(L, "callback", "canSwitchInventoryTroop");
        return LuaSwitchDecision::Fallback;
    }

    const int t = g_luaApi.type(L, -1);
    if (t == LUA_TBOOLEAN) {
        return (g_luaApi.toboolean(L, -1) != 0) ? LuaSwitchDecision::Allowed : LuaSwitchDecision::Hidden;
    }
    if (t == LUA_TNUMBER) {
        const lua_Integer v = g_luaApi.tointeger(L, -1);
        if (v == 0) return LuaSwitchDecision::Hidden;
        if (v == -1) return LuaSwitchDecision::Restricted;
        return LuaSwitchDecision::Allowed;
    }
    return LuaSwitchDecision::Fallback;
}

bool TryLuaStatusBarRefresh(int32_t centerTroopNo, int32_t mode, bool isBattleMode) {
    if (!IsLuaReadyForCallbacks()) return false;
    lua_State* L = g_boundLuaState;
    LuaStackGuard guard(L);
    if (!PushLuaCallback(L, "statusBarRefresh")) {
        return false;
    }

    ScopedModVmStateGuard vmGuard;
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(centerTroopNo));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(mode));
    g_luaApi.pushboolean(L, isBattleMode ? 1 : 0);
    if (g_luaApi.pcall(L, 3, 1, 0) != 0) {
        LogLuaCallError(L, "callback", "statusBarRefresh");
        return false;
    }
    if (g_luaApi.type(L, -1) == LUA_TBOOLEAN && g_luaApi.toboolean(L, -1) == 0) {
        return false;
    }
    return true;
}

bool TryLuaWindowClosed(int32_t centerTroopNo,
                        int32_t origMode,
                        bool committed,
                        int32_t leftTroopNo) {
    if (!IsLuaReadyForCallbacks()) return false;
    lua_State* L = g_boundLuaState;
    LuaStackGuard guard(L);
    if (!PushLuaCallback(L, "windowClosed")) {
        return false;
    }

    ScopedModVmStateGuard vmGuard;
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(centerTroopNo));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(origMode));
    g_luaApi.pushboolean(L, committed ? 1 : 0);
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(leftTroopNo));
    if (g_luaApi.pcall(L, 4, 1, 0) != 0) {
        LogLuaCallError(L, "callback", "windowClosed");
        return false;
    }
    if (g_luaApi.type(L, -1) == LUA_TBOOLEAN && g_luaApi.toboolean(L, -1) == 0) {
        return false;
    }
    return true;
}

bool TryLuaItemExtraTooltip(bool isLeft,
                            int32_t troopNo,
                            int32_t slotNo,
                            int32_t itemId,
                            int32_t imod,
                            int32_t orderedRank,
                            bool& outHasExtra,
                            uint32_t& outColorArgb,
                            std::string& outText) {
    outHasExtra  = false;
    outColorArgb = 0U;
    outText.clear();

    if (!IsLuaReadyForCallbacks()) return false;
    lua_State* L = g_boundLuaState;
    LuaStackGuard guard(L);
    if (!PushLuaCallback(L, "itemExtraTooltip", 8)) {
        return false;
    }

    ScopedModVmStateGuard vmGuard;
    g_luaApi.pushboolean(L, isLeft ? 1 : 0);
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(troopNo));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(slotNo));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(itemId));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(imod));
    g_luaApi.pushinteger(L, static_cast<lua_Integer>(orderedRank));
    if (g_luaApi.pcall(L, 6, 2, 0) != 0) {
        LogLuaCallError(L, "callback", "itemExtraTooltip");
        return false;
    }

    const int t1 = g_luaApi.type(L, -2);
    if (t1 == LUA_TBOOLEAN && g_luaApi.toboolean(L, -2) == 0) {
        return false;
    }
    if (t1 == LUA_TSTRING) {
        const std::string_view text = ReadLuaStringView(L, -2);
        if (!text.empty()) {
            outHasExtra = true;
            outText.assign(text);
            if (g_luaApi.type(L, -1) == LUA_TNUMBER) {
                const int64_t col = DoubleToInt64Safe(g_luaApi.tonumber(L, -1), 0);
                outColorArgb = (col > 1) ? static_cast<uint32_t>(col) : 0U;
            }
        }
    }
    return true;
}

bool CallLuaHandler(const char* rawName,
                    const int64_t* args,
                    int32_t numArgs,
                    bool& outHasReg0,
                    int64_t& outReg0,
                    bool& outHasS0,
                    std::string& outS0) {
    outHasReg0 = false;
    outReg0    = 0;
    outHasS0   = false;
    outS0.clear();

    if (!IsLuaReadyForCallbacks() || !rawName || rawName[0] == '\0') {
        return false;
    }

    const std::string normName = NormalizeLuaHandlerName(rawName);
    if (normName.empty()) return false;

    lua_State* L = g_boundLuaState;
    LuaStackGuard guard(L);

    if (!g_luaApi.checkstack(L, 18)) return false;

    g_luaApi.getfield(L, LUA_GLOBALSINDEX, "wse2_inv");
    if (g_luaApi.type(L, -1) != LUA_TTABLE) return false;
    g_luaApi.getfield(L, -1, "handlers");
    if (g_luaApi.type(L, -1) != LUA_TTABLE) return false;
    g_luaApi.getfield(L, -1, normName.c_str());
    if (g_luaApi.type(L, -1) != LUA_TFUNCTION) return false;

    const int32_t clampedArgs = (args && numArgs > 0) ? std::min<int32_t>(numArgs, 15) : 0;
    for (int32_t i = 0; i < clampedArgs; ++i) {
        g_luaApi.pushinteger(L, static_cast<lua_Integer>(args[i]));
    }

    if (g_luaApi.pcall(L, clampedArgs, 3, 0) != 0) {
        LogLuaCallError(L, "handler", normName.c_str());
        return false;
    }

    const int base = g_luaApi.gettop(L) - 2; // 3 return values: base, base+1, base+2
    const int t1   = g_luaApi.type(L, base);
    const int t2   = g_luaApi.type(L, base + 1);
    const int t3   = g_luaApi.type(L, base + 2);

    bool ok = false;
    if (t1 == LUA_TBOOLEAN) {
        ok = (g_luaApi.toboolean(L, base) != 0);
        if (t2 == LUA_TNUMBER) {
            outHasReg0 = true;
            outReg0    = DoubleToInt64Safe(g_luaApi.tonumber(L, base + 1), 0);
        }
        if (t3 == LUA_TSTRING) {
            outHasS0 = true;
            outS0.assign(ReadLuaStringView(L, base + 2));
        }
    } else if (t1 == LUA_TNUMBER) {
        ok         = true;
        outHasReg0 = true;
        outReg0    = DoubleToInt64Safe(g_luaApi.tonumber(L, base), 0);
        if (t2 == LUA_TSTRING) {
            outHasS0 = true;
            outS0.assign(ReadLuaStringView(L, base + 1));
        }
    } else if (t1 == LUA_TSTRING) {
        ok       = true;
        outHasS0 = true;
        outS0.assign(ReadLuaStringView(L, base));
    } else if (t1 == LUA_TNIL) {
        ok = true;
    } else {
        ok = (g_luaApi.toboolean(L, base) != 0);
    }

    return ok;
}

} // namespace wse2inv
