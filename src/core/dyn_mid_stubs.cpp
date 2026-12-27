#include "core/dyn_hooks_internal.hpp"
#include "core/config.hpp"
#include "core/hook.hpp"
#include "core/inv_core_logic.hpp"
#include "core/storage_adapter.hpp"

#include <cstring>
#include <vector>

namespace wse2inv {

namespace {

const char kUnknownMagicLoadErrorMsg[] =
    "Load error: Unknown dynamic inventory save format magic. Update wse2_inv or check save integrity.";

extern "C" void MidSaveTroopInventory(MbTroop* troop, RglStream* stream) {
    if (!troop || !stream) return;
    dyn_internal::AssertVanilla96Empty(troop->inventory(), "MidSaveTroopInventory");
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    TroopDynInv emptyFallback{};
    TroopDynInv& target = dyn ? *dyn : emptyFallback;

    target.serializeV1(
        [&](int32_t v) { stream->writeInt32(v); },
        [&](uint32_t v) { stream->writeUInt32(v); },
        QueryEngineItemMeta,
        g_config.stack_consumables_by_unit);
}

extern "C" bool MidLoadTroopInventory(MbTroop* troop, RglStream* stream) {
    if (!troop || !stream) return true;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
    TroopDynInv sinkFallback{};
    TroopDynInv& target = dyn ? *dyn : sinkFallback;

    const bool ok = target.deserializeAuto(
        [&]() { int32_t v = -1; stream->readInt32(v); return v; },
        [&]() { uint32_t v = 0; stream->readUInt32(v); return v; },
        QueryEngineItemMeta,
        g_config.stack_consumables_by_unit);

    if (!ok) {
        LogWarn("mbGame::loadTroops: unknown negative inventory magic encountered; aborting save load via rglLoadError");
        target.clear();
        dyn_internal::ClearVanilla96Slots(troop->inventory());
        return false;
    }
    dyn_internal::ClearVanilla96Slots(troop->inventory());
    dyn_internal::AssertVanilla96Empty(troop->inventory(), "MidLoadTroopInventory");
    return true;
}

extern "C" void MidUpdateHourHealLameHorses(MbTroop* playerTroop, float healChance) {
    if (!playerTroop) return;
    TroopDynInv* dyn = ResolveDynInvFromTroopPtr(playerTroop);
    if (!dyn) return;

    struct HealedBatch {
        int32_t itemId;
        int32_t count;
    };
    std::vector<HealedBatch> healed;

    for (size_t i = 0; i < dyn->entries.size(); ++i) {
        InvEntry& e = dyn->entries[i];
        if (e.isEmpty()) continue;
        const MbItemKind* k = GetItemKindSafe(e.item_id);
        if (!k || k->itemType() != kItemTypeHorse) continue;
        if (e.getModifier() != kImodLame) continue;

        int32_t cured = 0;
        for (int32_t n = 0; n < e.quantity; ++n) {
            if (healChance > NextWseRandUnit()) {
                ++cured;
            }
        }
        if (cured > 0) {
            healed.push_back(HealedBatch{e.item_id, cured});
            e.quantity -= cured;
            if (e.quantity <= 0) {
                dyn->clearSlotInPlace(static_cast<int32_t>(i));
            }
        }
    }

    for (const auto& hb : healed) {
        MbItem healthy{hb.itemId, 0};
        CallItemInitializeFlags(&healthy);
        dyn->addItems(healthy.m_itemKindNo, healthy.m_itemFlags, hb.count,
                      QueryEngineItemMeta, g_config.stack_consumables_by_unit);
    }
}

extern "C" void MidCalcSpeedAccum(const MbTroop* troop,
                                  float* ioCargoWeight,
                                  int32_t* ioSpareHorses,
                                  const MbParty* self) {
    if (!troop || !ioCargoWeight || !ioSpareHorses) return;
    if (g_config.disable_inventory_speed_penalty == 2 && self) {
        const MbGame* game = GetGame();
        if (game && self->no() == game->mainPartyNo()) {
            return;
        }
    }
    if (!troop->isHero()) return;

    if (g_config.use_dynamic_inventory) {
        const TroopDynInv* dyn = ResolveDynInvFromTroopPtr(troop);
        if (!dyn) return;

        for (const auto& e : dyn->entries) {
            if (e.isEmpty()) continue;
            const MbItemKind* k = GetItemKindSafe(e.item_id);
            if (!k) continue;
            const uint8_t t = k->itemType();
            if (t == kItemTypeGoods) {
                float unitW = k->weight();
                if (g_config.stack_consumables_by_unit && (k->properties() & kItpConsumable) != 0ULL) {
                    MbItem tmp = e.toMbItem();
                    const int32_t maxA = CallItemGetMaxAmmo(&tmp);
                    if (maxA > 0) {
                        unitW /= static_cast<float>(maxA);
                    }
                }
                *ioCargoWeight += unitW * static_cast<float>(e.quantity);
            } else if (t == kItemTypeHorse) {
                *ioSpareHorses += e.quantity;
            }
        }
        return;
    }

    int32_t numSlots = 0;
    if (g_gameBase) {
        using GetNumSlotsFn = int32_t(*)(const MbTroop*);
        numSlots = GamePtr<GetNumSlotsFn>(rva::mbTroop_getNumInventorySlots)(troop);
    } else {
        numSlots = ComputeVanillaTroopCapacity(troop);
    }
    if (numSlots > kVanillaMaxInvSlots) numSlots = kVanillaMaxInvSlots;

    for (int32_t i = 0; i < numSlots; ++i) {
        const MbItem& it = troop->inventory().m_items[i];
        if (!it.isValid()) continue;
        const MbItemKind* k = GetItemKindSafe(it.m_itemKindNo);
        if (!k) continue;
        const uint8_t t = k->itemType();
        if (t == kItemTypeGoods) {
            *ioCargoWeight += k->weight();
        } else if (t == kItemTypeHorse) {
            *ioSpareHorses += 1;
        }
    }
}

// ---------------------------------------------------------------------------
// Tiny x64 Machine-Code Bridges for Mid-Function Hook Sites
// ---------------------------------------------------------------------------

uintptr_t BuildSaveLoadStub(void(*fn)(MbTroop*, RglStream*), uintptr_t resumeRva) {
    uint8_t* stub = AllocExecBytes(48);
    if (!stub) return 0;
    size_t p = 0;
    // sub rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xEC; stub[p++] = 0x20;
    // mov rcx, rsi
    stub[p++] = 0x48; stub[p++] = 0x89; stub[p++] = 0xF1;
    // mov rdx, rbx
    stub[p++] = 0x48; stub[p++] = 0x89; stub[p++] = 0xDA;
    // mov rax, imm64
    stub[p++] = 0x48; stub[p++] = 0xB8;
    const uintptr_t fnAddr = reinterpret_cast<uintptr_t>(fn);
    std::memcpy(stub + p, &fnAddr, 8); p += 8;
    // call rax
    stub[p++] = 0xFF; stub[p++] = 0xD0;
    // add rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xC4; stub[p++] = 0x20;
    // jmp resumeAddr
    const uintptr_t resumeAddr = g_gameBase + resumeRva;
    if (!WriteRel32Jump(stub + p, resumeAddr)) {
        WriteAbsJump14(stub + p, resumeAddr);
        p += 14;
    } else {
        p += 5;
    }
    FlushInstructionCache(GetCurrentProcess(), stub, p);
    return reinterpret_cast<uintptr_t>(stub);
}

// Mid-hook stub for mbGame::loadTroops that aborts cleanly via mbGame::loadTroops's own
// .pdata-covered `call rglLoadError` site (0x0cd8e1) when MidLoadTroopInventory returns false.
uintptr_t BuildLoadTroopsStub(bool(*fn)(MbTroop*, RglStream*),
                              uintptr_t resumeRva,
                              uintptr_t errorCallRva) {
    const auto* errBytes = reinterpret_cast<const uint8_t*>(g_gameBase + errorCallRva);
    const bool hasValidErrorSite =
        std::memcmp(errBytes, prolog::mbGame_loadTroops_errorCall, sizeof(prolog::mbGame_loadTroops_errorCall)) == 0;

    uint8_t* stub = AllocExecBytes(112);
    if (!stub) return 0;
    size_t p = 0;
    // sub rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xEC; stub[p++] = 0x20;
    // mov rcx, rsi
    stub[p++] = 0x48; stub[p++] = 0x89; stub[p++] = 0xF1;
    // mov rdx, rbx
    stub[p++] = 0x48; stub[p++] = 0x89; stub[p++] = 0xDA;
    // mov rax, imm64(fn)
    stub[p++] = 0x48; stub[p++] = 0xB8;
    const uintptr_t fnAddr = reinterpret_cast<uintptr_t>(fn);
    std::memcpy(stub + p, &fnAddr, 8); p += 8;
    // call rax
    stub[p++] = 0xFF; stub[p++] = 0xD0;
    // add rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xC4; stub[p++] = 0x20;

    const uintptr_t resumeAddr = g_gameBase + resumeRva;
    if (hasValidErrorSite) {
        // test al, al ; jz abortLabel
        stub[p++] = 0x84; stub[p++] = 0xC0;
        stub[p++] = 0x74;
        const size_t jzDispIdx = p++;

        // Normal path: jmp resumeAddr
        if (!WriteRel32Jump(stub + p, resumeAddr)) {
            WriteAbsJump14(stub + p, resumeAddr);
            p += 14;
        } else {
            p += 5;
        }

        // Abort path: restore loop-saved registers (matching 0x1400cdbbf..0x1400cdbce),
        // load rcx = kUnknownMagicLoadErrorMsg, and jump to 0x1400cd8e1 (`call rglLoadError`).
        stub[jzDispIdx] = static_cast<uint8_t>(p - (jzDispIdx + 1));
        // mov r14, [rsp+0x28]
        stub[p++] = 0x4C; stub[p++] = 0x8B; stub[p++] = 0x74; stub[p++] = 0x24; stub[p++] = 0x28;
        // mov r12, [rsp+0x38]
        stub[p++] = 0x4C; stub[p++] = 0x8B; stub[p++] = 0x64; stub[p++] = 0x24; stub[p++] = 0x38;
        // mov rsi, [rsp+0x40]
        stub[p++] = 0x48; stub[p++] = 0x8B; stub[p++] = 0x74; stub[p++] = 0x24; stub[p++] = 0x40;
        // mov rbp, [rsp+0x78]
        stub[p++] = 0x48; stub[p++] = 0x8B; stub[p++] = 0x6C; stub[p++] = 0x24; stub[p++] = 0x78;
        // mov rcx, imm64(&kUnknownMagicLoadErrorMsg)
        stub[p++] = 0x48; stub[p++] = 0xB9;
        const uintptr_t msgAddr = reinterpret_cast<uintptr_t>(kUnknownMagicLoadErrorMsg);
        std::memcpy(stub + p, &msgAddr, 8); p += 8;

        const uintptr_t errAddr = g_gameBase + errorCallRva;
        if (!WriteRel32Jump(stub + p, errAddr)) {
            WriteAbsJump14(stub + p, errAddr);
            p += 14;
        } else {
            p += 5;
        }
    } else {
        if (!WriteRel32Jump(stub + p, resumeAddr)) {
            WriteAbsJump14(stub + p, resumeAddr);
            p += 14;
        } else {
            p += 5;
        }
    }
    FlushInstructionCache(GetCurrentProcess(), stub, p);
    return reinterpret_cast<uintptr_t>(stub);
}

uintptr_t BuildUpdateHourStub(void(*fn)(MbTroop*, float), uintptr_t resumeRva) {
    uint8_t* stub = AllocExecBytes(48);
    if (!stub) return 0;
    size_t p = 0;
    // sub rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xEC; stub[p++] = 0x20;
    // mov rcx, r11
    stub[p++] = 0x4C; stub[p++] = 0x89; stub[p++] = 0xD9;
    // movaps xmm1, xmm13  (41 0F 28 CD)
    stub[p++] = 0x41; stub[p++] = 0x0F; stub[p++] = 0x28; stub[p++] = 0xCD;
    // mov rax, imm64
    stub[p++] = 0x48; stub[p++] = 0xB8;
    const uintptr_t fnAddr = reinterpret_cast<uintptr_t>(fn);
    std::memcpy(stub + p, &fnAddr, 8); p += 8;
    // call rax
    stub[p++] = 0xFF; stub[p++] = 0xD0;
    // add rsp, 0x20
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xC4; stub[p++] = 0x20;
    // jmp resumeAddr
    const uintptr_t resumeAddr = g_gameBase + resumeRva;
    if (!WriteRel32Jump(stub + p, resumeAddr)) {
        WriteAbsJump14(stub + p, resumeAddr);
        p += 14;
    } else {
        p += 5;
    }
    FlushInstructionCache(GetCurrentProcess(), stub, p);
    return reinterpret_cast<uintptr_t>(stub);
}

uintptr_t BuildCalcSpeedStub(void(*fn)(const MbTroop*, float*, int32_t*, const MbParty*), uintptr_t resumeRva) {
    uint8_t* stub = AllocExecBytes(96);
    if (!stub) return 0;
    size_t p = 0;
    // sub rsp, 0x30
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xEC; stub[p++] = 0x30;
    // movss DWORD PTR [rsp+0x20], xmm6  (F3 0F 11 74 24 20)
    stub[p++] = 0xF3; stub[p++] = 0x0F; stub[p++] = 0x11; stub[p++] = 0x74; stub[p++] = 0x24; stub[p++] = 0x20;
    // mov DWORD PTR [rsp+0x24], ebx     (89 5C 24 24)
    stub[p++] = 0x89; stub[p++] = 0x5C; stub[p++] = 0x24; stub[p++] = 0x24;
    // mov rcx, r11                      (4C 89 D9)
    stub[p++] = 0x4C; stub[p++] = 0x89; stub[p++] = 0xD9;
    // lea rdx, [rsp+0x20]               (48 8D 54 24 20)
    stub[p++] = 0x48; stub[p++] = 0x8D; stub[p++] = 0x54; stub[p++] = 0x24; stub[p++] = 0x20;
    // lea r8, [rsp+0x24]                (4C 8D 44 24 24)
    stub[p++] = 0x4C; stub[p++] = 0x8D; stub[p++] = 0x44; stub[p++] = 0x24; stub[p++] = 0x24;
    // mov r9, QWORD PTR [rsp+0x58f0]    (4C 8B 8C 24 F0 58 00 00) — mbParty* self saved at [orig_rsp+0x58c0]
    stub[p++] = 0x4C; stub[p++] = 0x8B; stub[p++] = 0x8C; stub[p++] = 0x24;
    stub[p++] = 0xF0; stub[p++] = 0x58; stub[p++] = 0x00; stub[p++] = 0x00;
    // mov rax, imm64
    stub[p++] = 0x48; stub[p++] = 0xB8;
    const uintptr_t fnAddr = reinterpret_cast<uintptr_t>(fn);
    std::memcpy(stub + p, &fnAddr, 8); p += 8;
    // call rax
    stub[p++] = 0xFF; stub[p++] = 0xD0;
    // movss xmm6, DWORD PTR [rsp+0x20]  (F3 0F 10 74 24 20)
    stub[p++] = 0xF3; stub[p++] = 0x0F; stub[p++] = 0x10; stub[p++] = 0x74; stub[p++] = 0x24; stub[p++] = 0x20;
    // mov ebx, DWORD PTR [rsp+0x24]     (8B 5C 24 24)
    stub[p++] = 0x8B; stub[p++] = 0x5C; stub[p++] = 0x24; stub[p++] = 0x24;
    // add rsp, 0x30
    stub[p++] = 0x48; stub[p++] = 0x83; stub[p++] = 0xC4; stub[p++] = 0x30;
    // jmp resumeAddr (always resume at invResume; r8 is volatile across C++ calls)
    const uintptr_t resumeAddr = g_gameBase + resumeRva;
    if (!WriteRel32Jump(stub + p, resumeAddr)) {
        WriteAbsJump14(stub + p, resumeAddr);
        p += 14;
    } else {
        p += 5;
    }
    FlushInstructionCache(GetCurrentProcess(), stub, p);
    return reinterpret_cast<uintptr_t>(stub);
}

} // namespace

namespace dyn_internal {

void InstallCalcSpeedMidHook(HookInstallStats& stats) {
    const uintptr_t stub = BuildCalcSpeedStub(&MidCalcSpeedAccum, rva::mbParty_calculateSpeed_invResume);
    const bool ok = (stub != 0) &&
                    InstallMidPatchJump("mbParty::calculateSpeed(invLoop)",
                                        rva::mbParty_calculateSpeed_invLoop,
                                        prolog::mbParty_calculateSpeed_invLoop,
                                        sizeof(prolog::mbParty_calculateSpeed_invLoop),
                                        19,
                                        stub);
    stats.track("mbParty::calculateSpeed(invLoop)", ok);
}

void InstallSaveLoadMidHooks(HookInstallStats& stats) {
    {
        const uintptr_t stub = BuildSaveLoadStub(&MidSaveTroopInventory, rva::mbGame_saveTroops_invResume);
        stats.track("mbGame::saveTroops(invLoop)",
                    (stub != 0) && InstallMidPatchJump("mbGame::saveTroops(invLoop)",
                                                       rva::mbGame_saveTroops_invLoop,
                                                       prolog::mbGame_saveTroops_invLoop,
                                                       sizeof(prolog::mbGame_saveTroops_invLoop),
                                                       12, stub));
    }
    {
        const uintptr_t stub = BuildLoadTroopsStub(&MidLoadTroopInventory,
                                                   rva::mbGame_loadTroops_invResume,
                                                   rva::mbGame_loadTroops_errorCall);
        stats.track("mbGame::loadTroops(invLoop)",
                    (stub != 0) && InstallMidPatchJump("mbGame::loadTroops(invLoop)",
                                                       rva::mbGame_loadTroops_invLoop,
                                                       prolog::mbGame_loadTroops_invLoop,
                                                       sizeof(prolog::mbGame_loadTroops_invLoop),
                                                       12, stub));
    }
}

void InstallUpdateHourMidHook(HookInstallStats& stats) {
    const uintptr_t stub = BuildUpdateHourStub(&MidUpdateHourHealLameHorses, rva::mbParty_updateHour_lameResume);
    stats.track("mbParty::updateHour(lameLoop)",
                (stub != 0) && InstallMidPatchJump("mbParty::updateHour(lameLoop)",
                                                   rva::mbParty_updateHour_lameLoop,
                                                   prolog::mbParty_updateHour_lameLoop,
                                                   sizeof(prolog::mbParty_updateHour_lameLoop),
                                                   13, stub));
}

} // namespace dyn_internal

} // namespace wse2inv
