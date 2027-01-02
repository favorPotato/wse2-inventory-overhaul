#pragma once

#include <type_traits>

#include "core/common.hpp"

namespace wse2inv {

bool VerifyTargetExecutable();

// Allocates RXW executable bytes preferably within +-128 MB of g_gameBase.
uint8_t* AllocExecBytes(size_t bytes);

// Writes a 5-byte rel32 JMP if in range; returns false if out of rel32 range.
bool WriteRel32Jump(uint8_t* dst, uintptr_t target);

// Writes a 14-byte absolute indirect JMP (FF 25 00 00 00 00 <abs64>).
void WriteAbsJump14(uint8_t* dst, uintptr_t target);

// Installs an x64 trampoline detour at (g_gameBase + rva).
// Verifies expectedPrologue OR safely chains onto an existing 5-byte E9 rel32 /
// 14-byte FF 25 jump installed by another coexisting plugin (such as wse2_opt).
bool InstallHook(const char* name,
                 uintptr_t rva,
                 const uint8_t* expectedPrologue,
                 size_t expectedLen,
                 void* detour,
                 void** outTrampoline);

template <typename Fn>
inline bool InstallHookT(const char* name,
                         uintptr_t rva,
                         const uint8_t* expectedPrologue,
                         size_t expectedLen,
                         Fn detour,
                         std::type_identity_t<Fn>* outOriginal = nullptr) {
    void* tramp = nullptr;
    if (!InstallHook(name, rva, expectedPrologue, expectedLen,
                     reinterpret_cast<void*>(detour), &tramp)) {
        return false;
    }
    if (outOriginal) {
        *outOriginal = reinterpret_cast<Fn>(tramp);
    }
    return true;
}

// Verifies exact bytes at (g_gameBase + rva) and patches a jump to stubAddr,
// filling the remaining bytes in [rva, rva + patchSpan) with 0x90 NOPs.
bool InstallMidPatchJump(const char* name,
                         uintptr_t rva,
                         const uint8_t* expectedBytes,
                         size_t expectedLen,
                         size_t patchSpan,
                         uintptr_t stubAddr);

// Verifies exact bytes at (g_gameBase + rva) and overwrites them with newBytes.
bool PatchExactBytes(const char* name,
                     uintptr_t rva,
                     const uint8_t* expectedBytes,
                     const uint8_t* newBytes,
                     size_t len);

} // namespace wse2inv
