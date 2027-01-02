#pragma once

#include <cstddef>
#include <cstdint>

namespace wse2inv {

struct DecodedX64Insn {
    size_t  len          = 0;
    bool    isRipRel     = false;
    size_t  ripDispOff   = 0;
    bool    isRelBranch  = false;
    bool    isRel8       = false;
    bool    isCall       = false;
    bool    isCondJmp    = false;
    bool    isRet        = false;
    bool    isPadding    = false;
    uint8_t jccCond      = 0;
    size_t  branchImmOff = 0;
    bool    invalid      = false;
};

namespace detail {

inline bool IsLegacyPrefix(uint8_t b) {
    switch (b) {
        case 0xF0: case 0xF2: case 0xF3:
        case 0x2E: case 0x36: case 0x3E: case 0x26:
        case 0x64: case 0x65: case 0x66: case 0x67:
            return true;
        default:
            return false;
    }
}

inline size_t ModRMDispAndSibLen(const uint8_t* p,
                                 size_t maxLen,
                                 bool& outIsRipRel,
                                 size_t& outDispOff,
                                 size_t modrmIdx) {
    outIsRipRel = false;
    outDispOff = 0;
    if (modrmIdx >= maxLen) return 0;

    const uint8_t modrm = p[modrmIdx];
    const uint8_t mod = (modrm >> 6) & 3;
    const uint8_t rm  = modrm & 7;
    size_t extra = 1;

    if (mod != 3 && rm == 4) {
        if (modrmIdx + extra >= maxLen) return 0;
        const uint8_t sib = p[modrmIdx + extra];
        ++extra;
        const uint8_t base = sib & 7;
        if (mod == 0 && base == 5) {
            extra += 4;
        }
    } else if (mod == 0 && rm == 5) {
        outIsRipRel = true;
        outDispOff = modrmIdx + extra;
        extra += 4;
    }

    if (mod == 1) extra += 1;
    else if (mod == 2) extra += 4;
    return extra;
}

} // namespace detail

inline DecodedX64Insn DecodeX64Insn(const uint8_t* code, size_t maxLen) {
    DecodedX64Insn d{};
    if (!code || maxLen == 0) {
        d.invalid = true;
        return d;
    }

    size_t i = 0;
    bool op66 = false;
    uint8_t rex = 0;

    while (i < maxLen && detail::IsLegacyPrefix(code[i])) {
        if (code[i] == 0x66) op66 = true;
        ++i;
    }
    if (i < maxLen && (code[i] & 0xF0) == 0x40) {
        rex = code[i++];
    }
    if (i >= maxLen) { d.invalid = true; return d; }

    const bool rexW = (rex & 0x08) != 0;
    const size_t imm32Or16 = (!rexW && op66) ? 2 : 4;
    const uint8_t op = code[i++];

    auto finishModRM = [&](size_t immBytes) {
        bool rip = false;
        size_t dispOff = 0;
        const size_t mlen = detail::ModRMDispAndSibLen(code, maxLen, rip, dispOff, i);
        if (mlen == 0 || i + mlen + immBytes > maxLen) {
            d.invalid = true;
            return;
        }
        d.isRipRel = rip;
        d.ripDispOff = dispOff;
        d.len = i + mlen + immBytes;
    };

    if (op == 0x0F) {
        if (i >= maxLen) { d.invalid = true; return d; }
        const uint8_t op2 = code[i++];
        if (op2 >= 0x80 && op2 <= 0x8F) {
            if (i + 4 > maxLen) { d.invalid = true; return d; }
            d.isRelBranch = true;
            d.isCondJmp = true;
            d.jccCond = op2 & 0x0F;
            d.branchImmOff = i;
            d.len = i + 4;
            return d;
        }
        if (op2 == 0x1F || op2 == 0x10 || op2 == 0x11 || op2 == 0x28 || op2 == 0x29 ||
            op2 == 0x2C || op2 == 0x2D || op2 == 0x2E || op2 == 0x2F || (op2 >= 0x40 && op2 <= 0x4F) ||
            op2 == 0x58 || op2 == 0x59 || op2 == 0x5B || op2 == 0x5C || op2 == 0x5E || op2 == 0x6E ||
            op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF || op2 == 0xAF) {
            finishModRM(0);
            return d;
        }
        if (op2 == 0xBA) {
            finishModRM(1);
            return d;
        }
        d.invalid = true;
        return d;
    }

    if (op >= 0x50 && op <= 0x5F) { d.len = i; return d; }
    if (op == 0x90) { d.len = i; return d; }
    if (op == 0xC3) { d.isRet = true; d.len = i; return d; }
    if (op == 0xCC) { d.isPadding = true; d.len = i; return d; }

    if (op >= 0x70 && op <= 0x7F) {
        if (i + 1 > maxLen) { d.invalid = true; return d; }
        d.isRelBranch = true;
        d.isRel8 = true;
        d.isCondJmp = true;
        d.jccCond = op & 0x0F;
        d.branchImmOff = i;
        d.len = i + 1;
        return d;
    }
    if (op == 0xEB) {
        if (i + 1 > maxLen) { d.invalid = true; return d; }
        d.isRelBranch = true;
        d.isRel8 = true;
        d.branchImmOff = i;
        d.len = i + 1;
        return d;
    }
    if (op == 0xE8 || op == 0xE9) {
        if (i + 4 > maxLen) { d.invalid = true; return d; }
        d.isRelBranch = true;
        d.isCall = (op == 0xE8);
        d.branchImmOff = i;
        d.len = i + 4;
        return d;
    }

    if (op >= 0xB0 && op <= 0xB7) {
        if (i + 1 > maxLen) { d.invalid = true; return d; }
        d.len = i + 1;
        return d;
    }
    if (op >= 0xB8 && op <= 0xBF) {
        const size_t imm = rexW ? 8 : (op66 ? 2 : 4);
        if (i + imm > maxLen) { d.invalid = true; return d; }
        d.len = i + imm;
        return d;
    }

    if (op == 0x04 || op == 0x0C || op == 0x14 || op == 0x1C ||
        op == 0x24 || op == 0x2C || op == 0x34 || op == 0x3C || op == 0xA8) {
        if (i + 1 > maxLen) { d.invalid = true; return d; }
        d.len = i + 1;
        return d;
    }
    if (op == 0x05 || op == 0x0D || op == 0x15 || op == 0x1D ||
        op == 0x25 || op == 0x2D || op == 0x35 || op == 0x3D || op == 0xA9) {
        if (i + imm32Or16 > maxLen) { d.invalid = true; return d; }
        d.len = i + imm32Or16;
        return d;
    }

    if ((op <= 0x3B && (op & 7) <= 3) || op == 0x63 ||
        (op >= 0x84 && op <= 0x8B) || op == 0x8D || op == 0x8F || op == 0xFF) {
        finishModRM(0);
        return d;
    }

    if (op == 0x80 || op == 0x82 || op == 0x83 || op == 0xC0 || op == 0xC1 || op == 0xC6 || op == 0x6B) {
        finishModRM(1);
        return d;
    }

    if (op == 0x81 || op == 0xC7 || op == 0x69) {
        finishModRM(imm32Or16);
        return d;
    }

    if (op == 0xF6 || op == 0xF7) {
        if (i >= maxLen) { d.invalid = true; return d; }
        const uint8_t reg = (code[i] >> 3) & 7;
        const size_t imm = (reg <= 1) ? ((op == 0xF6) ? 1 : imm32Or16) : 0;
        finishModRM(imm);
        return d;
    }

    d.invalid = true;
    return d;
}

// Compute the instruction boundary length >= minBytes for a reference prologue.
inline size_t ComputeX64BoundaryLen(const uint8_t* code, size_t maxLen, size_t minBytes) {
    if (!code || minBytes == 0) return 0;
    size_t pos = 0;
    while (pos < minBytes && pos < maxLen) {
        DecodedX64Insn d = DecodeX64Insn(code + pos, maxLen - pos);
        if (d.invalid || d.len == 0) return 0;
        pos += d.len;
    }
    return (pos >= minBytes) ? pos : 0;
}

} // namespace wse2inv
