// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <type_traits>

#include "common/common_types.h"

namespace Core {

enum class Reg : u32 {
    R31 = 31,
    SP = 31,
};

enum class Vec : u32 {};

template <std::size_t BitSize>
class Imm {
public:
    static_assert(BitSize > 0 && BitSize <= 32);

    constexpr explicit Imm(u32 value_) : value{value_} {}

    template <typename T = u32>
    constexpr T ZeroExtend() const {
        return static_cast<T>(value);
    }

    template <typename T = s32>
    constexpr T SignExtend() const {
        constexpr u64 sign = u64{1} << (BitSize - 1);
        return static_cast<T>(static_cast<s64>((u64{value} ^ sign) - sign));
    }

    template <std::size_t Index>
    constexpr bool Bit() const {
        static_assert(Index < BitSize);
        return ((value >> Index) & 1) != 0;
    }

    friend constexpr bool operator==(Imm a, u32 b) {
        return a.value == b;
    }

private:
    u32 value;
};

template <std::size_t High, std::size_t Low>
constexpr Imm<High + Low> concatenate(Imm<High> high, Imm<Low> low) {
    return Imm<High + Low>{(high.ZeroExtend() << Low) | low.ZeroExtend()};
}

template <typename Visitor>
bool DecodeLoadStore(Visitor& v, u32 inst) {
    const auto is = [inst](u32 mask, u32 value) { return (inst & mask) == value; };
    const auto bits = [inst](u32 low, u32 width) { return (inst >> low) & ((u32{1} << width) - 1); };
    const auto bit = [&](u32 index) { return bits(index, 1) != 0; };

    const Reg Rt{bits(0, 5)};
    const Reg Rn{bits(5, 5)};
    const Reg Rm{bits(16, 5)};
    const Vec Vt{bits(0, 5)};
    const Vec Vt2{bits(10, 5)};
    const Imm<2> size{bits(30, 2)};

    if (is(0x3ffffc00, 0x089f7c00)) {
        return v.STLLR(size, Rn, Rt);
    }
    if (is(0x3ffffc00, 0x089ffc00)) {
        return v.STLR(size, Rn, Rt);
    }
    if (is(0x3ffffc00, 0x08df7c00)) {
        return v.LDLAR(size, Rn, Rt);
    }
    if (is(0x3ffffc00, 0x08dffc00)) {
        return v.LDAR(size, Rn, Rt);
    }
    if (is(0xbf000000, 0x18000000)) {
        return v.LDR_lit_gen(bit(30), Imm<19>{bits(5, 19)}, Rt);
    }
    if (is(0x3f000000, 0x1c000000)) {
        return v.LDR_lit_fpsimd(size, Imm<19>{bits(5, 19)}, Vt);
    }
    if (is(0x3e000000, 0x28000000) && bits(23, 2) != 0) {
        return v.STP_LDP_gen(size, bit(24), bit(23), Imm<1>{bits(22, 1)}, Imm<7>{bits(15, 7)},
                             Reg{bits(10, 5)}, Rn, Rt);
    }
    if (is(0x3e000000, 0x2c000000) && bits(23, 2) != 0) {
        return v.STP_LDP_fpsimd(size, bit(24), bit(23), Imm<1>{bits(22, 1)}, Imm<7>{bits(15, 7)},
                                Vt2, Rn, Vt);
    }

    const Imm<2> opc{bits(22, 2)};
    const Imm<1> opc1{bits(23, 1)};
    const Imm<9> imm9{bits(12, 9)};
    const Imm<12> imm12{bits(10, 12)};
    const Imm<3> option{bits(13, 3)};
    const bool S = bit(12);

    const bool unallocated = bits(31, 1) != 0 && opc == 0b11;

    if (is(0x3f000000, 0x39000000) && !unallocated) {
        return v.STRx_LDRx_imm_2(size, opc, imm12, Rn, Rt);
    }
    if (is(0x3f400000, 0x3d000000)) {
        return v.STR_imm_fpsimd_2(size, opc1, imm12, Rn, Vt);
    }
    if (is(0x3f400000, 0x3d400000)) {
        return v.LDR_imm_fpsimd_2(size, opc1, imm12, Rn, Vt);
    }
    if (is(0x3f200c00, 0x38000000) && !unallocated) {
        return v.STURx_LDURx(size, opc, imm9, Rn, Rt);
    }
    if (is(0x3f200400, 0x38000400) && !unallocated) {
        return v.STRx_LDRx_imm_1(size, opc, imm9, bit(11), Rn, Rt);
    }
    if (is(0x3f600c00, 0x3c000000)) {
        return v.STUR_fpsimd(size, opc1, imm9, Rn, Vt);
    }
    if (is(0x3f600c00, 0x3c400000)) {
        return v.LDUR_fpsimd(size, opc1, imm9, Rn, Vt);
    }
    if (is(0x3f600400, 0x3c000400)) {
        return v.STR_imm_fpsimd_1(size, opc1, imm9, bit(11), Rn, Vt);
    }
    if (is(0x3f600400, 0x3c400400)) {
        return v.LDR_imm_fpsimd_1(size, opc1, imm9, bit(11), Rn, Vt);
    }
    if (is(0x3f600c00, 0x38200800)) {
        return v.STRx_reg(size, opc1, Rm, option, S, Rn, Rt);
    }
    if (is(0x3f600c00, 0x38600800)) {
        return v.LDRx_reg(size, opc1, Rm, option, S, Rn, Rt);
    }
    if (is(0x3f600c00, 0x3c200800)) {
        return v.STR_reg_fpsimd(size, opc1, Rm, option, S, Rn, Vt);
    }
    if (is(0x3f600c00, 0x3c600800)) {
        return v.LDR_reg_fpsimd(size, opc1, Rm, option, S, Rn, Vt);
    }
    return false;
}

}
