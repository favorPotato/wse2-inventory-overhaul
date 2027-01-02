#include "core/common.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <utility>

namespace wse2inv {

uintptr_t g_gameBase   = 0;
HMODULE   g_selfModule = nullptr;

namespace {

enum class LogState : int { Disabled, Buffering, Active };

constexpr size_t kMaxBootstrapLogBytes = 32768;
constexpr char   kBootstrapTruncMsg[]  = "[TRUNCATED] bootstrap log exceeded 32768 bytes\r\n";

HANDLE                g_logFile            = INVALID_HANDLE_VALUE;
CRITICAL_SECTION      g_logLock;
INIT_ONCE             g_logLockOnce        = INIT_ONCE_STATIC_INIT;
std::atomic<LogState> g_logState{LogState::Disabled};
std::string           g_bootstrapBuf;
bool                  g_bootstrapTruncated = false;

BOOL CALLBACK InitLogLockCallback(PINIT_ONCE, PVOID, PVOID*) {
    InitializeCriticalSectionAndSpinCount(&g_logLock, 200);
    return TRUE;
}

void AcquireLogLock() {
    InitOnceExecuteOnce(&g_logLockOnce, InitLogLockCallback, nullptr, nullptr);
    EnterCriticalSection(&g_logLock);
}

void ReleaseBootstrapBufLocked() {
    std::string().swap(g_bootstrapBuf);
    g_bootstrapTruncated = false;
}

void WriteLogRaw(const char* level, const char* fmt, va_list ap) {
    if (g_logState.load(std::memory_order_acquire) == LogState::Disabled) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msg[1024];
    int head = std::snprintf(msg, sizeof(msg), "[%02u:%02u:%02u.%03u] [%s] ",
                             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, level);
    if (head < 0) return;
    size_t pos = static_cast<size_t>(head);
    if (pos < sizeof(msg) - 2) {
        const size_t maxBody = sizeof(msg) - pos - 2;
        int body = std::vsnprintf(msg + pos, maxBody + 1, fmt, ap);
        if (body > 0) {
            const size_t add = static_cast<size_t>(body);
            pos += (add < maxBody) ? add : maxBody;
        }
    }
    msg[pos++] = '\r';
    msg[pos++] = '\n';

    AcquireLogLock();
    const LogState state = g_logState.load(std::memory_order_relaxed);
    if (state == LogState::Active && g_logFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(g_logFile, msg, static_cast<DWORD>(pos), &written, nullptr);
    } else if (state == LogState::Buffering && !g_bootstrapTruncated) {
        constexpr size_t kTruncLen = sizeof(kBootstrapTruncMsg) - 1;
        if (g_bootstrapBuf.size() + pos + kTruncLen <= kMaxBootstrapLogBytes) {
            g_bootstrapBuf.append(msg, pos);
        } else {
            if (g_bootstrapBuf.size() + kTruncLen <= kMaxBootstrapLogBytes) {
                g_bootstrapBuf.append(kBootstrapTruncMsg, kTruncLen);
            }
            g_bootstrapTruncated = true;
        }
    }
    LeaveCriticalSection(&g_logLock);
}

} // namespace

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

std::wstring ToExtendedWidePathIfNeeded(std::wstring path) {
    for (wchar_t& ch : path) {
        if (ch == L'/') ch = L'\\';
    }
    if (path.empty() || path.compare(0, 4, L"\\\\?\\") == 0) {
        return path;
    }

    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return path;
    }
    std::wstring full(static_cast<size_t>(needed), L'\0');
    const DWORD written = GetFullPathNameW(path.c_str(), needed, full.data(), nullptr);
    if (written == 0 || written >= needed) {
        return path;
    }
    full.resize(written);

    if (full.size() >= MAX_PATH - 12 &&
        full.compare(0, 4, L"\\\\?\\") != 0) {
        if (full.size() >= 2 && full[0] == L'\\' && full[1] == L'\\') {
            return L"\\\\?\\UNC\\" + full.substr(2);
        }
        return L"\\\\?\\" + full;
    }
    return full;
}

std::wstring BuildDllSiblingPath(const wchar_t* filename) {
    if (!filename || filename[0] == L'\0') return {};

    auto getModulePath = [](HMODULE mod) -> std::wstring {
        constexpr size_t kMaxCap = 32768;
        size_t cap = MAX_PATH;
        for (;;) {
            std::wstring buf(cap, L'\0');
            SetLastError(ERROR_SUCCESS);
            const DWORD n = GetModuleFileNameW(mod, buf.data(), static_cast<DWORD>(cap));
            if (n == 0) {
                return {};
            }
            if (n < cap && GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
                buf.resize(n);
                return buf;
            }
            if (cap >= kMaxCap) {
                return {};
            }
            cap = (cap <= kMaxCap / 2) ? (cap * 2) : kMaxCap;
        }
    };

    std::wstring modPath;
    if (g_selfModule != nullptr) {
        modPath = getModulePath(g_selfModule);
    }
    if (modPath.empty()) {
        modPath = getModulePath(nullptr);
    }
    if (modPath.empty()) {
        return {};
    }

    const size_t slashPos = modPath.find_last_of(L"\\/");
    if (slashPos == std::wstring::npos) {
        return {};
    }
    modPath.resize(slashPos + 1);
    modPath.append(filename);
    return ToExtendedWidePathIfNeeded(std::move(modPath));
}

void BeginBootstrapLog() {
    AcquireLogLock();
    if (g_logState.load(std::memory_order_relaxed) == LogState::Disabled &&
        g_logFile == INVALID_HANDLE_VALUE) {
        g_bootstrapBuf.clear();
        g_bootstrapTruncated = false;
        g_logState.store(LogState::Buffering, std::memory_order_release);
    }
    LeaveCriticalSection(&g_logLock);
}

void InitLog(bool enabled) {
    AcquireLogLock();
    if (!enabled) {
        g_logState.store(LogState::Disabled, std::memory_order_release);
        ReleaseBootstrapBufLocked();
        if (g_logFile != INVALID_HANDLE_VALUE) {
            CloseHandle(g_logFile);
            g_logFile = INVALID_HANDLE_VALUE;
        }
        LeaveCriticalSection(&g_logLock);
        return;
    }

    if (g_logFile == INVALID_HANDLE_VALUE) {
        const std::wstring logPath = BuildDllSiblingPath(L"wse2_inv.log");
        if (!logPath.empty()) {
            g_logFile = CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        }
    }
    if (g_logFile != INVALID_HANDLE_VALUE) {
        g_logState.store(LogState::Active, std::memory_order_release);
        if (!g_bootstrapBuf.empty()) {
            DWORD written = 0;
            WriteFile(g_logFile, g_bootstrapBuf.data(),
                      static_cast<DWORD>(g_bootstrapBuf.size()), &written, nullptr);
        }
    } else {
        g_logState.store(LogState::Disabled, std::memory_order_release);
    }
    ReleaseBootstrapBufLocked();
    LeaveCriticalSection(&g_logLock);
}

void LogInfo(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    WriteLogRaw("INFO", fmt, ap);
    va_end(ap);
}

void LogWarn(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    WriteLogRaw("WARN", fmt, ap);
    va_end(ap);
}

void CloseLog() {
    // Keep g_logLock initialized for process lifetime so concurrent readers never enter a deleted CS.
    AcquireLogLock();
    g_logState.store(LogState::Disabled, std::memory_order_release);
    ReleaseBootstrapBufLocked();
    if (g_logFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    LeaveCriticalSection(&g_logLock);
}

} // namespace wse2inv
