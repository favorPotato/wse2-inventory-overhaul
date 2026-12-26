#include "core/common.hpp"
#include "core/config.hpp"
#include "core/dyn_hooks.hpp"
#include "core/hook.hpp"

#include <cstring>

namespace {

// All 11 XInput API exports matching System32\xinput1_3.dll:
//   0..6  -> Named exports @2..@8
//   7..10 -> NONAME ordinal exports @100..@103
constexpr int kNumXInputExports = 11;

HMODULE   g_realXInput = nullptr;
FARPROC   g_realProcs[kNumXInputExports]{};
INIT_ONCE g_xinputOnce = INIT_ONCE_STATIC_INIT;

BOOL CALLBACK LoadRealXInput(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sysPath[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sysPath, MAX_PATH);
    if (n > 0 && n + 16 < MAX_PATH) {
        std::memcpy(sysPath + n, L"\\xinput1_3.dll", 15 * sizeof(wchar_t));
        g_realXInput = LoadLibraryW(sysPath);
    }
    if (g_realXInput) {
        static const char* const kNamed[7] = {
            "XInputGetState",
            "XInputSetState",
            "XInputGetCapabilities",
            "XInputEnable",
            "XInputGetDSoundAudioDeviceGuids",
            "XInputGetBatteryInformation",
            "XInputGetKeystroke"
        };
        for (int i = 0; i < 7; ++i) {
            g_realProcs[i] = GetProcAddress(g_realXInput, kNamed[i]);
        }
        static constexpr WORD kOrdinals[4] = { 100, 101, 102, 103 };
        for (int i = 0; i < 4; ++i) {
            g_realProcs[7 + i] = GetProcAddress(g_realXInput, MAKEINTRESOURCEA(kOrdinals[i]));
        }
    }
    return TRUE;
}

FARPROC GetRealProc(int idx) {
    InitOnceExecuteOnce(&g_xinputOnce, LoadRealXInput, nullptr, nullptr);
    return g_realProcs[idx];
}

using WinMainFn = int(WINAPI*)(HINSTANCE, HINSTANCE, LPSTR, int);
WinMainFn g_origWinMain = nullptr;
bool      g_bootHooked  = false;

void OnModuleConfigFinalized() {
    wse2inv::InstallConfiguredFeatureHooks();
}

int WINAPI HookWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd) {
    using namespace wse2inv;

#ifndef WSE2_INV_VERSION
#define WSE2_INV_VERSION "dev"
#endif
#ifndef WSE2_INV_GIT_SHA
#define WSE2_INV_GIT_SHA ""
#endif

    // Buffer early bootstrap logs in memory until wse2_inv.ini is finalized
    BeginBootstrapLog();
    if (WSE2_INV_GIT_SHA[0] != '\0') {
        LogInfo("wse2_inv v%s (%s) initialized (gameBase=0x%llx, TimeDateStamp=0x%08x)",
                WSE2_INV_VERSION, WSE2_INV_GIT_SHA,
                static_cast<unsigned long long>(g_gameBase), kExpectedTimeDateStamp);
    } else {
        LogInfo("wse2_inv v%s initialized (gameBase=0x%llx, TimeDateStamp=0x%08x)",
                WSE2_INV_VERSION,
                static_cast<unsigned long long>(g_gameBase), kExpectedTimeDateStamp);
    }

    // Install module.ini interception hooks before mbCoreGame::initialize runs
    if (!InstallConfigLifecycleHooks(&OnModuleConfigFinalized)) {
        LogWarn("Failed to install config lifecycle hooks; falling back to disk-only wse2_inv.ini");
        FinalizeRuntimeConfig("");
        InstallConfiguredFeatureHooks();
    }

    const int rc = g_origWinMain(hInstance, hPrevInstance, lpCmdLine, nShowCmd);
    CloseLog();
    return rc;
}

} // namespace

extern "C" {

// @2 XInputGetState
DWORD WINAPI proxy_XInputGetState(DWORD dwUserIndex, void* pState) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(0));
    return fn ? fn(dwUserIndex, pState) : ERROR_DEVICE_NOT_CONNECTED;
}

// @3 XInputSetState
DWORD WINAPI proxy_XInputSetState(DWORD dwUserIndex, void* pVibration) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(1));
    return fn ? fn(dwUserIndex, pVibration) : ERROR_DEVICE_NOT_CONNECTED;
}

// @4 XInputGetCapabilities
DWORD WINAPI proxy_XInputGetCapabilities(DWORD dwUserIndex, DWORD dwFlags, void* pCapabilities) {
    using Fn = DWORD(WINAPI*)(DWORD, DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(2));
    return fn ? fn(dwUserIndex, dwFlags, pCapabilities) : ERROR_DEVICE_NOT_CONNECTED;
}

// @5 XInputEnable
void WINAPI proxy_XInputEnable(BOOL enable) {
    using Fn = void(WINAPI*)(BOOL);
    auto fn = reinterpret_cast<Fn>(GetRealProc(3));
    if (fn) fn(enable);
}

// @6 XInputGetDSoundAudioDeviceGuids
DWORD WINAPI proxy_XInputGetDSoundAudioDeviceGuids(DWORD dwUserIndex, void* pRenderGuid, void* pCaptureGuid) {
    using Fn = DWORD(WINAPI*)(DWORD, void*, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(4));
    return fn ? fn(dwUserIndex, pRenderGuid, pCaptureGuid) : ERROR_DEVICE_NOT_CONNECTED;
}

// @7 XInputGetBatteryInformation
DWORD WINAPI proxy_XInputGetBatteryInformation(DWORD dwUserIndex, BYTE devType, void* pBatteryInfo) {
    using Fn = DWORD(WINAPI*)(DWORD, BYTE, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(5));
    return fn ? fn(dwUserIndex, devType, pBatteryInfo) : ERROR_DEVICE_NOT_CONNECTED;
}

// @8 XInputGetKeystroke
DWORD WINAPI proxy_XInputGetKeystroke(DWORD dwUserIndex, DWORD dwReserved, void* pKeystroke) {
    using Fn = DWORD(WINAPI*)(DWORD, DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(6));
    return fn ? fn(dwUserIndex, dwReserved, pKeystroke) : ERROR_DEVICE_NOT_CONNECTED;
}

// @100 NONAME (XInputGetStateEx)
DWORD WINAPI proxy_XInputGetStateEx(DWORD dwUserIndex, void* pStateEx) {
    using Fn = DWORD(WINAPI*)(DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(7));
    return fn ? fn(dwUserIndex, pStateEx) : ERROR_DEVICE_NOT_CONNECTED;
}

// @101 NONAME (XInputWaitForGuideButton)
DWORD WINAPI proxy_XInputWaitForGuideButton(DWORD dwUserIndex, DWORD dwFlag, void* pUnk) {
    using Fn = DWORD(WINAPI*)(DWORD, DWORD, void*);
    auto fn = reinterpret_cast<Fn>(GetRealProc(8));
    return fn ? fn(dwUserIndex, dwFlag, pUnk) : ERROR_DEVICE_NOT_CONNECTED;
}

// @102 NONAME (XInputCancelGuideButtonWait)
DWORD WINAPI proxy_XInputCancelGuideButtonWait(DWORD dwUserIndex) {
    using Fn = DWORD(WINAPI*)(DWORD);
    auto fn = reinterpret_cast<Fn>(GetRealProc(9));
    return fn ? fn(dwUserIndex) : ERROR_DEVICE_NOT_CONNECTED;
}

// @103 NONAME (XInputPowerOffController)
DWORD WINAPI proxy_XInputPowerOffController(DWORD dwUserIndex) {
    using Fn = DWORD(WINAPI*)(DWORD);
    auto fn = reinterpret_cast<Fn>(GetRealProc(10));
    return fn ? fn(dwUserIndex) : ERROR_DEVICE_NOT_CONNECTED;
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        wse2inv::g_selfModule = hinstDLL;

        // LoaderLock-safe: only inspect PE header and patch WinMain (supporting E9 chaining with wse2_opt!)
        if (wse2inv::VerifyTargetExecutable()) {
            g_bootHooked = wse2inv::InstallHookT(
                "WinMain",
                wse2inv::rva::WinMain,
                wse2inv::prolog::WinMain,
                sizeof(wse2inv::prolog::WinMain),
                &HookWinMain,
                &g_origWinMain);
        }
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        if (lpReserved == nullptr) {
            wse2inv::CloseLog();
        }
        (void)g_bootHooked;
    }
    return TRUE;
}
