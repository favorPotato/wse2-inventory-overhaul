#include "core/common.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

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

bool GetDllDirectory(wchar_t* outBuf, size_t cap) {
    DWORD n = GetModuleFileNameW(g_selfModule, outBuf, static_cast<DWORD>(cap));
    if (n == 0 || n >= cap) {
        n = GetModuleFileNameW(nullptr, outBuf, static_cast<DWORD>(cap));
        if (n == 0 || n >= cap) return false;
    }
    while (n > 0 && outBuf[n - 1] != L'\\' && outBuf[n - 1] != L'/') --n;
    outBuf[n] = L'\0';
    return n > 0;
}

bool JoinPathW(const wchar_t* dir, const wchar_t* file, wchar_t* outBuf, size_t cap) {
    size_t dlen = 0;
    while (dir[dlen] != L'\0') ++dlen;
    size_t flen = 0;
    while (file[flen] != L'\0') ++flen;
    if (dlen + flen + 1 > cap) return false;
    std::memcpy(outBuf, dir, dlen * sizeof(wchar_t));
    std::memcpy(outBuf + dlen, file, (flen + 1) * sizeof(wchar_t));
    return true;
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
        wchar_t dir[MAX_PATH]{};
        wchar_t logPath[MAX_PATH]{};
        if (GetDllDirectory(dir, MAX_PATH) && JoinPathW(dir, L"wse2_inv.log", logPath, MAX_PATH)) {
            g_logFile = CreateFileW(logPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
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
