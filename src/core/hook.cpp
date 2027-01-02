#include "core/hook.hpp"
#include "core/x64_decode.hpp"

namespace wse2inv {

namespace {

constexpr size_t kSlabSize = 65536;
uint8_t* g_slab     = nullptr;
size_t   g_slabUsed = 0;

uint8_t* AllocNearSlab(uintptr_t anchor) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 65536;

    auto tryAllocRange = [&](uintptr_t start, uintptr_t end) -> uint8_t* {
        uintptr_t cur = (start + gran - 1) & ~(gran - 1);
        while (cur < end) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery(reinterpret_cast<void*>(cur), &mbi, sizeof(mbi)) || mbi.RegionSize == 0) break;
            if (mbi.State == MEM_FREE && mbi.RegionSize >= kSlabSize) {
                uintptr_t regBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                uintptr_t aligned = ((regBase > cur ? regBase : cur) + gran - 1) & ~(gran - 1);
                if (aligned + kSlabSize <= regBase + mbi.RegionSize && aligned + kSlabSize <= end) {
                    void* p = VirtualAlloc(reinterpret_cast<void*>(aligned), kSlabSize,
                                           MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
                    if (p) return static_cast<uint8_t*>(p);
                }
            }
            cur = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        }
        return nullptr;
    };

    const uintptr_t lo = (anchor > 0x08000000ULL) ? (anchor - 0x08000000ULL) : 0x10000ULL;
    const uintptr_t hi = anchor + 0x08000000ULL;

    if (uint8_t* p = tryAllocRange(anchor + kExpectedSizeOfImage, hi)) return p;
    if (uint8_t* p = tryAllocRange(lo, anchor)) return p;
    return nullptr;
}

bool FitsRel32(int64_t diff) {
    return diff >= -0x80000000LL && diff <= 0x7FFFFFFFLL;
}

bool IsExecutableAddress(uintptr_t addr) {
    if (addr < 0x10000ULL) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD prot = mbi.Protect & 0xFFU;
    return prot == PAGE_EXECUTE ||
           prot == PAGE_EXECUTE_READ ||
           prot == PAGE_EXECUTE_READWRITE ||
           prot == PAGE_EXECUTE_WRITECOPY;
}

uint8_t* AllocateSlab() {
    uint8_t* slab = AllocNearSlab(g_gameBase);
    if (!slab) {
        slab = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSlabSize,
                                                  MEM_COMMIT | MEM_RESERVE,
                                                  PAGE_EXECUTE_READWRITE));
    }
    return slab;
}

} // namespace

uint8_t* AllocExecBytes(size_t bytes) {
    if (bytes == 0 || bytes > kSlabSize) return nullptr;
    bytes = (bytes + 15) & ~size_t(15);
    if (!g_slab || g_slabUsed + bytes > kSlabSize) {
        uint8_t* nextSlab = AllocateSlab();
        if (!nextSlab) return nullptr;
        g_slab = nextSlab;
        g_slabUsed = 0;
    }
    uint8_t* out = g_slab + g_slabUsed;
    g_slabUsed += bytes;
    return out;
}

void WriteAbsJump14(uint8_t* dst, uintptr_t target) {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    std::memcpy(dst + 6, &target, sizeof(target));
}

bool WriteRel32Jump(uint8_t* dst, uintptr_t target) {
    const int64_t diff = static_cast<int64_t>(target) -
                         static_cast<int64_t>(reinterpret_cast<uintptr_t>(dst) + 5);
    if (!FitsRel32(diff)) return false;
    const int32_t disp = static_cast<int32_t>(diff);
    dst[0] = 0xE9;
    std::memcpy(dst + 1, &disp, sizeof(disp));
    return true;
}

bool VerifyTargetExecutable() {
    if (g_gameBase == 0) {
        g_gameBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    }
    if (g_gameBase == 0) return false;

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_gameBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_gameBase + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return false;
    if (nt->FileHeader.TimeDateStamp != kExpectedTimeDateStamp) return false;
    if (nt->OptionalHeader.SizeOfImage != kExpectedSizeOfImage) return false;
    return true;
}

bool InstallHook(const char* name,
                 uintptr_t rva,
                 const uint8_t* expectedPrologue,
                 size_t expectedLen,
                 void* detour,
                 void** outTrampoline) {
    if (!g_gameBase) return false;
    uint8_t* target = reinterpret_cast<uint8_t*>(g_gameBase + rva);

    // Check for exact original prologue OR an existing plugin's E9 / FF 25 trampoline chain.
    const bool exactMatch = (!expectedPrologue || expectedLen == 0 ||
                             std::memcmp(target, expectedPrologue, expectedLen) == 0);

    if (!exactMatch) {
        // Case A: Existing 5-byte E9 rel32 jump (e.g. installed by wse2_opt dinput8.dll)
        if (target[0] == 0xE9) {
            int32_t existingRel = 0;
            std::memcpy(&existingRel, target + 1, 4);
            const uintptr_t prevTarget = static_cast<uintptr_t>(
                static_cast<int64_t>(reinterpret_cast<uintptr_t>(target) + 5) + existingRel);

            if (!IsExecutableAddress(prevTarget)) {
                LogWarn("Existing E9 at %s (RVA 0x%llx) points to non-exec 0x%llx; skipping",
                        name, static_cast<unsigned long long>(rva),
                        static_cast<unsigned long long>(prevTarget));
                return false;
            }

            // Verify any remaining expectedPrologue bytes beyond the prior hook's NOP-padded boundary
            if (expectedPrologue && expectedLen > 5) {
                const size_t boundary5 = ComputeX64BoundaryLen(expectedPrologue, expectedLen, 5);
                if (boundary5 == 0) {
                    LogWarn("Failed to decode prologue boundary for chained E9 hook %s at RVA 0x%llx; skipping",
                            name, static_cast<unsigned long long>(rva));
                    return false;
                }
                if (boundary5 < expectedLen) {
                    if (std::memcmp(target + boundary5, expectedPrologue + boundary5, expectedLen - boundary5) != 0) {
                        LogWarn("Chained E9 tail mismatch for %s at RVA 0x%llx; skipping",
                                name, static_cast<unsigned long long>(rva));
                        return false;
                    }
                }
            }

            uint8_t* relay = AllocExecBytes(16);
            if (!relay) {
                LogWarn("Failed to allocate relay for chained E9 hook %s", name);
                return false;
            }
            const int64_t diff = static_cast<int64_t>(reinterpret_cast<uintptr_t>(relay)) -
                                 static_cast<int64_t>(reinterpret_cast<uintptr_t>(target) + 5);
            if (!FitsRel32(diff)) {
                LogWarn("Relay out of rel32 range for chained E9 hook %s", name);
                return false;
            }
            WriteAbsJump14(relay, reinterpret_cast<uintptr_t>(detour));
            FlushInstructionCache(GetCurrentProcess(), relay, 14);

            DWORD oldProt = 0;
            if (!VirtualProtect(target, 5, PAGE_EXECUTE_READWRITE, &oldProt)) {
                LogWarn("VirtualProtect failed for chained E9 hook %s (err=%lu)", name, GetLastError());
                return false;
            }
            const bool ok = WriteRel32Jump(target, reinterpret_cast<uintptr_t>(relay));
            DWORD dummy = 0;
            VirtualProtect(target, 5, oldProt, &dummy);
            FlushInstructionCache(GetCurrentProcess(), target, 5);
            if (!ok) {
                return false;
            }

            if (outTrampoline) {
                *outTrampoline = reinterpret_cast<void*>(prevTarget);
            }
            LogInfo("Chained onto existing E9 hook at %s (RVA 0x%llx -> prev 0x%llx)",
                    name, static_cast<unsigned long long>(rva),
                    static_cast<unsigned long long>(prevTarget));
            return true;
        }

        // Case B: Existing 14-byte FF 25 00 00 00 00 <abs64> indirect jump
        if (target[0] == 0xFF && target[1] == 0x25 &&
            target[2] == 0x00 && target[3] == 0x00 &&
            target[4] == 0x00 && target[5] == 0x00) {
            uintptr_t prevTarget = 0;
            std::memcpy(&prevTarget, target + 6, sizeof(prevTarget));
            if (!IsExecutableAddress(prevTarget)) {
                LogWarn("Existing FF25 at %s (RVA 0x%llx) points to non-exec 0x%llx; skipping",
                        name, static_cast<unsigned long long>(rva),
                        static_cast<unsigned long long>(prevTarget));
                return false;
            }

            DWORD oldProt = 0;
            if (!VirtualProtect(target, 14, PAGE_EXECUTE_READWRITE, &oldProt)) {
                LogWarn("VirtualProtect failed for chained FF25 hook %s (err=%lu)", name, GetLastError());
                return false;
            }
            WriteAbsJump14(target, reinterpret_cast<uintptr_t>(detour));
            DWORD dummy = 0;
            VirtualProtect(target, 14, oldProt, &dummy);
            FlushInstructionCache(GetCurrentProcess(), target, 14);

            if (outTrampoline) {
                *outTrampoline = reinterpret_cast<void*>(prevTarget);
            }
            LogInfo("Chained onto existing FF25 hook at %s (RVA 0x%llx -> prev 0x%llx)",
                    name, static_cast<unsigned long long>(rva),
                    static_cast<unsigned long long>(prevTarget));
            return true;
        }

        LogWarn("Prologue mismatch for %s at RVA 0x%llx; skipping hook",
                name, static_cast<unsigned long long>(rva));
        return false;
    }

    constexpr size_t kTrampolineCap = 96;
    uint8_t* tramp = AllocExecBytes(kTrampolineCap);
    if (!tramp) {
        LogWarn("Failed to allocate trampoline for %s", name);
        return false;
    }

    uint8_t* relay = AllocExecBytes(16);
    bool useNearE9 = false;
    if (relay) {
        const int64_t diff = static_cast<int64_t>(reinterpret_cast<uintptr_t>(relay)) -
                             static_cast<int64_t>(reinterpret_cast<uintptr_t>(target) + 5);
        if (FitsRel32(diff)) {
            useNearE9 = true;
        }
    }

    const size_t minPatchBytes = useNearE9 ? 5 : 14;
    size_t stolen = 0;
    size_t trampPos = 0;
    constexpr size_t kFinalJumpReserve = 14;

    while (stolen < minPatchBytes) {
        DecodedX64Insn d = DecodeX64Insn(target + stolen, 32 - stolen);
        if (d.invalid || d.len == 0) {
            LogWarn("Unsupported prologue instruction for %s at +0x%zx", name, stolen);
            return false;
        }
        if (d.isPadding || (d.isRet && stolen + d.len < minPatchBytes)) {
            LogWarn("Short function boundary (ret/int3) for %s at +0x%zx; aborting hook", name, stolen);
            return false;
        }

        const uintptr_t origInsnAddr = reinterpret_cast<uintptr_t>(target + stolen);
        const uintptr_t origNextAddr = origInsnAddr + d.len;

        if (d.isRelBranch) {
            int64_t relVal = 0;
            if (d.isRel8) {
                relVal = static_cast<int8_t>(target[stolen + d.branchImmOff]);
            } else {
                int32_t v32 = 0;
                std::memcpy(&v32, target + stolen + d.branchImmOff, 4);
                relVal = v32;
            }
            const uintptr_t branchTarget = static_cast<uintptr_t>(static_cast<int64_t>(origNextAddr) + relVal);

            if (d.isCondJmp) {
                if (trampPos + 6 + kFinalJumpReserve > kTrampolineCap) {
                    LogWarn("Trampoline overflow for %s", name);
                    return false;
                }
                const uintptr_t newNext = reinterpret_cast<uintptr_t>(tramp + trampPos + 6);
                const int64_t newDisp = static_cast<int64_t>(branchTarget) - static_cast<int64_t>(newNext);
                if (!FitsRel32(newDisp)) {
                    LogWarn("Jcc target out of rel32 range in %s", name);
                    return false;
                }
                const int32_t d32 = static_cast<int32_t>(newDisp);
                tramp[trampPos++] = 0x0F;
                tramp[trampPos++] = static_cast<uint8_t>(0x80 | d.jccCond);
                std::memcpy(tramp + trampPos, &d32, 4);
                trampPos += 4;
            } else if (d.isCall) {
                if (trampPos + 5 + kFinalJumpReserve > kTrampolineCap) {
                    LogWarn("Trampoline overflow for %s", name);
                    return false;
                }
                const uintptr_t newNext = reinterpret_cast<uintptr_t>(tramp + trampPos + 5);
                const int64_t newDisp = static_cast<int64_t>(branchTarget) - static_cast<int64_t>(newNext);
                if (!FitsRel32(newDisp)) {
                    LogWarn("Call out of rel32 range in %s", name);
                    return false;
                }
                const int32_t d32 = static_cast<int32_t>(newDisp);
                tramp[trampPos++] = 0xE8;
                std::memcpy(tramp + trampPos, &d32, 4);
                trampPos += 4;
            } else {
                if (trampPos + 14 + kFinalJumpReserve > kTrampolineCap) {
                    LogWarn("Trampoline overflow for %s", name);
                    return false;
                }
                if (!WriteRel32Jump(tramp + trampPos, branchTarget)) {
                    WriteAbsJump14(tramp + trampPos, branchTarget);
                    trampPos += 14;
                } else {
                    trampPos += 5;
                }
            }
        } else if (d.isRipRel) {
            if (trampPos + d.len + kFinalJumpReserve > kTrampolineCap) {
                LogWarn("Trampoline overflow for %s", name);
                return false;
            }
            int32_t origDisp = 0;
            std::memcpy(&origDisp, target + stolen + d.ripDispOff, 4);
            const uintptr_t memTarget = static_cast<uintptr_t>(static_cast<int64_t>(origNextAddr) + origDisp);
            const uintptr_t newNext = reinterpret_cast<uintptr_t>(tramp + trampPos + d.len);
            const int64_t newDisp = static_cast<int64_t>(memTarget) - static_cast<int64_t>(newNext);
            if (!FitsRel32(newDisp)) {
                LogWarn("RIP-rel target out of rel32 range in %s", name);
                return false;
            }
            std::memcpy(tramp + trampPos, target + stolen, d.len);
            const int32_t d32 = static_cast<int32_t>(newDisp);
            std::memcpy(tramp + trampPos + d.ripDispOff, &d32, 4);
            trampPos += d.len;
        } else {
            if (trampPos + d.len + kFinalJumpReserve > kTrampolineCap) {
                LogWarn("Trampoline overflow for %s", name);
                return false;
            }
            std::memcpy(tramp + trampPos, target + stolen, d.len);
            trampPos += d.len;
        }

        stolen += d.len;
    }

    const uintptr_t resumeAddr = reinterpret_cast<uintptr_t>(target + stolen);
    if (trampPos + kFinalJumpReserve > kTrampolineCap) {
        LogWarn("Trampoline overflow for %s", name);
        return false;
    }
    if (!WriteRel32Jump(tramp + trampPos, resumeAddr)) {
        WriteAbsJump14(tramp + trampPos, resumeAddr);
        trampPos += 14;
    } else {
        trampPos += 5;
    }
    FlushInstructionCache(GetCurrentProcess(), tramp, trampPos);

    if (useNearE9) {
        WriteAbsJump14(relay, reinterpret_cast<uintptr_t>(detour));
        FlushInstructionCache(GetCurrentProcess(), relay, 14);
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(target, stolen, PAGE_EXECUTE_READWRITE, &oldProt)) {
        LogWarn("VirtualProtect failed for %s (err=%lu)", name, GetLastError());
        return false;
    }

    if (useNearE9) {
        WriteRel32Jump(target, reinterpret_cast<uintptr_t>(relay));
        for (size_t i = 5; i < stolen; ++i) target[i] = 0x90;
    } else {
        WriteAbsJump14(target, reinterpret_cast<uintptr_t>(detour));
        for (size_t i = 14; i < stolen; ++i) target[i] = 0x90;
    }

    DWORD dummy = 0;
    VirtualProtect(target, stolen, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), target, stolen);

    if (outTrampoline) {
        *outTrampoline = tramp;
    }
    return true;
}

bool InstallMidPatchJump(const char* name,
                         uintptr_t rva,
                         const uint8_t* expectedBytes,
                         size_t expectedLen,
                         size_t patchSpan,
                         uintptr_t stubAddr) {
    if (!g_gameBase || patchSpan < 5) return false;
    uint8_t* target = reinterpret_cast<uint8_t*>(g_gameBase + rva);

    if (expectedBytes && expectedLen > 0) {
        if (std::memcmp(target, expectedBytes, expectedLen) != 0) {
            LogWarn("Mid-patch byte mismatch for %s at RVA 0x%llx; skipping",
                    name, static_cast<unsigned long long>(rva));
            return false;
        }
    }

    const int64_t diff = static_cast<int64_t>(stubAddr) -
                         static_cast<int64_t>(reinterpret_cast<uintptr_t>(target) + 5);
    uintptr_t jumpTarget = stubAddr;
    bool useNearE9 = FitsRel32(diff);

    if (!useNearE9) {
        uint8_t* relay = AllocExecBytes(16);
        if (relay) {
            const int64_t rdiff = static_cast<int64_t>(reinterpret_cast<uintptr_t>(relay)) -
                                  static_cast<int64_t>(reinterpret_cast<uintptr_t>(target) + 5);
            if (FitsRel32(rdiff)) {
                WriteAbsJump14(relay, stubAddr);
                FlushInstructionCache(GetCurrentProcess(), relay, 14);
                jumpTarget = reinterpret_cast<uintptr_t>(relay);
                useNearE9 = true;
            }
        }
    }

    if (!useNearE9 && patchSpan < 14) {
        LogWarn("Mid-patch %s needs rel32 jump but relay out of range", name);
        return false;
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(target, patchSpan, PAGE_EXECUTE_READWRITE, &oldProt)) {
        LogWarn("VirtualProtect failed for mid-patch %s (err=%lu)", name, GetLastError());
        return false;
    }

    if (useNearE9) {
        WriteRel32Jump(target, jumpTarget);
        for (size_t i = 5; i < patchSpan; ++i) target[i] = 0x90;
    } else {
        WriteAbsJump14(target, stubAddr);
        for (size_t i = 14; i < patchSpan; ++i) target[i] = 0x90;
    }

    DWORD dummy = 0;
    VirtualProtect(target, patchSpan, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), target, patchSpan);
    return true;
}

bool PatchExactBytes(const char* name,
                     uintptr_t rva,
                     const uint8_t* expectedBytes,
                     const uint8_t* newBytes,
                     size_t len) {
    if (!g_gameBase || !expectedBytes || !newBytes || len == 0) return false;
    uint8_t* target = reinterpret_cast<uint8_t*>(g_gameBase + rva);

    if (std::memcmp(target, expectedBytes, len) != 0) {
        LogWarn("PatchExactBytes mismatch for %s at RVA 0x%llx; skipping",
                name, static_cast<unsigned long long>(rva));
        return false;
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(target, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        LogWarn("VirtualProtect failed for PatchExactBytes %s (err=%lu)", name, GetLastError());
        return false;
    }
    std::memcpy(target, newBytes, len);
    DWORD dummy = 0;
    VirtualProtect(target, len, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), target, len);
    return true;
}

} // namespace wse2inv
