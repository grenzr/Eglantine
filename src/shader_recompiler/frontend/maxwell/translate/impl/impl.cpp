// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <iterator>

#include "common/bit_field.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/maxwell/translate/impl/impl.h"

namespace Shader::Maxwell {
namespace {
[[nodiscard]] IR::U32 CbufLowerBits(IR::IREmitter& ir, bool unaligned, const IR::U32& binding,
                                    u32 offset) {
    if (unaligned) {
        return ir.Imm32(0);
    }
    return ir.GetCbuf(binding, IR::U32{IR::Value{offset}});
}
}

void TranslatorVisitor::SetAddress(u32 address) {
    if (remaps.empty()) {
        return;
    }
    const auto after = std::ranges::upper_bound(remaps, address, {},
                                                &Ampere::NativeRegisterRemap::begin);
    if (after == remaps.begin() || address >= std::prev(after)->end) {
        active = {};
        return;
    }
    auto first = std::prev(after);
    while (first != remaps.begin() && std::prev(first)->begin == first->begin) {
        --first;
    }
    active = remaps.subspan(static_cast<size_t>(first - remaps.begin()),
                            static_cast<size_t>(after - first));
}

IR::Reg TranslatorVisitor::Remapped(IR::Reg reg) const {
    const u32 index = static_cast<u32>(reg);
    for (const Ampere::NativeRegisterRemap& remap : active) {
        if (index / 4 == remap.low_group) {
            const u32 component = index % 4;
            const u32 bank = (remap.bank_mask >> component) & 1;
            return static_cast<IR::Reg>(bank * 256 + remap.high_group * 4 + component);
        }
    }
    return reg;
}

IR::U32 TranslatorVisitor::X(IR::Reg reg) {
    return ir.GetReg(Remapped(reg));
}

IR::U64 TranslatorVisitor::L(IR::Reg reg) {
    if (!IR::IsAligned(reg, 2)) {
        throw NotImplementedException("Unaligned source register {}", reg);
    }
    return IR::U64{ir.PackUint2x32(ir.CompositeConstruct(X(reg), X(reg + 1)))};
}

IR::F32 TranslatorVisitor::F(IR::Reg reg) {
    return ir.BitCast<IR::F32>(X(reg));
}

IR::F64 TranslatorVisitor::D(IR::Reg reg) {
    if (!IR::IsAligned(reg, 2)) {
        throw NotImplementedException("Unaligned source register {}", reg);
    }
    return IR::F64{ir.PackDouble2x32(ir.CompositeConstruct(X(reg), X(reg + 1)))};
}

void TranslatorVisitor::X(IR::Reg dest_reg, const IR::U32& value) {
    ir.SetReg(Remapped(dest_reg), value);
}

void TranslatorVisitor::L(IR::Reg dest_reg, const IR::U64& value) {
    if (!IR::IsAligned(dest_reg, 2)) {
        throw NotImplementedException("Unaligned destination register {}", dest_reg);
    }
    const IR::Value result{ir.UnpackUint2x32(value)};
    for (int i = 0; i < 2; i++) {
        X(dest_reg + i, IR::U32{ir.CompositeExtract(result, static_cast<size_t>(i))});
    }
}

void TranslatorVisitor::F(IR::Reg dest_reg, const IR::F32& value) {
    X(dest_reg, ir.BitCast<IR::U32>(value));
}

void TranslatorVisitor::D(IR::Reg dest_reg, const IR::F64& value) {
    if (!IR::IsAligned(dest_reg, 2)) {
        throw NotImplementedException("Unaligned destination register {}", dest_reg);
    }
    const IR::Value result{ir.UnpackDouble2x32(value)};
    for (int i = 0; i < 2; i++) {
        X(dest_reg + i, IR::U32{ir.CompositeExtract(result, static_cast<size_t>(i))});
    }
}

IR::U32 TranslatorVisitor::GetReg8(u64 insn) {
    return X(Sm53::Ra(insn));
}

IR::U32 TranslatorVisitor::GetReg20(u64 insn) {
    return X(Sm53::Rb(insn));
}

IR::U32 TranslatorVisitor::GetReg39(u64 insn) {
    return X(Sm53::Rc(insn));
}

IR::F32 TranslatorVisitor::GetFloatReg8(u64 insn) {
    return ir.BitCast<IR::F32>(GetReg8(insn));
}

IR::F32 TranslatorVisitor::GetFloatReg20(u64 insn) {
    return ir.BitCast<IR::F32>(GetReg20(insn));
}

IR::F32 TranslatorVisitor::GetFloatReg39(u64 insn) {
    return ir.BitCast<IR::F32>(GetReg39(insn));
}

IR::F64 TranslatorVisitor::GetDoubleReg20(u64 insn) {
    return D(Sm53::Rb(insn));
}

IR::F64 TranslatorVisitor::GetDoubleReg39(u64 insn) {
    return D(Sm53::Rc(insn));
}

static std::pair<IR::U32, IR::U32> CbufAddr(u64 insn) {
    const u32 cbuf_binding{Sm53::CbufBank(insn)};
    const u32 cbuf_offset{Sm53::CbufOffset(insn)};

    if (cbuf_binding >= 18) {
        throw NotImplementedException("Out of bounds constant buffer binding {}", cbuf_binding);
    }
    if (cbuf_offset >= 0x10'000) {
        throw NotImplementedException("Out of bounds constant buffer offset {}", cbuf_offset);
    }
    const IR::Value binding{cbuf_binding};
    const IR::Value byte_offset{cbuf_offset * 4};
    return {IR::U32{binding}, IR::U32{byte_offset}};
}

IR::U32 TranslatorVisitor::GetCbuf(u64 insn) {
    const auto [binding, byte_offset]{CbufAddr(insn)};
    return ir.GetCbuf(binding, byte_offset);
}

IR::F32 TranslatorVisitor::GetFloatCbuf(u64 insn) {
    const auto [binding, byte_offset]{CbufAddr(insn)};
    return ir.GetFloatCbuf(binding, byte_offset);
}

IR::F64 TranslatorVisitor::GetDoubleCbuf(u64 insn) {
    const auto [binding, offset_value]{CbufAddr(insn)};
    const bool unaligned{Sm53::CbufUnaligned(insn)};
    const u32 offset{offset_value.U32()};
    const IR::Value addr{unaligned ? offset | 4u : (offset & ~7u) | 4u};

    const IR::U32 value{ir.GetCbuf(binding, IR::U32{addr})};
    const IR::U32 lower_bits{CbufLowerBits(ir, unaligned, binding, offset)};
    return ir.PackDouble2x32(ir.CompositeConstruct(lower_bits, value));
}

IR::U64 TranslatorVisitor::GetPackedCbuf(u64 insn) {
    if (Sm53::CbufUnaligned(insn)) {
        throw NotImplementedException("Unaligned packed constant buffer read");
    }
    const auto [binding, lower_offset]{CbufAddr(insn)};
    const IR::U32 upper_offset{ir.Imm32(lower_offset.U32() + 4)};
    const IR::U32 lower_value{ir.GetCbuf(binding, lower_offset)};
    const IR::U32 upper_value{ir.GetCbuf(binding, upper_offset)};
    return ir.PackUint2x32(ir.CompositeConstruct(lower_value, upper_value));
}

IR::U32 TranslatorVisitor::GetImm20(u64 insn) {
    const u64 value{Sm53::Imm20Value(insn)};
    if (Sm53::Imm20Neg(insn)) {
        const s64 raw{static_cast<s64>(value)};
        return ir.Imm32(static_cast<s32>(-(1LL << 19) + raw));
    } else {
        return ir.Imm32(static_cast<u32>(value));
    }
}

IR::F32 TranslatorVisitor::GetFloatImm20(u64 insn) {
    const u32 sign_bit{static_cast<u32>(Sm53::Imm20Neg(insn) ? (1ULL << 31) : 0)};
    const u32 value{static_cast<u32>(Sm53::Imm20Value(insn)) << 12};
    return ir.Imm32(std::bit_cast<f32>(value | sign_bit));
}

IR::F64 TranslatorVisitor::GetDoubleImm20(u64 insn) {
    const u64 sign_bit{Sm53::Imm20Neg(insn) ? (1ULL << 63) : 0};
    const u64 value{Sm53::Imm20Value(insn) << 44};
    return ir.Imm64(std::bit_cast<f64>(value | sign_bit));
}

IR::U64 TranslatorVisitor::GetPackedImm20(u64 insn) {
    const s64 value{GetImm20(insn).U32()};
    return ir.Imm64(static_cast<u64>(static_cast<s64>(value) << 32));
}

IR::U32 TranslatorVisitor::GetImm32(u64 insn) {
    return ir.Imm32(Sm53::Imm32Value(insn));
}

IR::F32 TranslatorVisitor::GetFloatImm32(u64 insn) {
    return ir.Imm32(std::bit_cast<f32>(Sm53::Imm32Value(insn)));
}

void TranslatorVisitor::SetZFlag(const IR::U1& value) {
    ir.SetZFlag(value);
}

void TranslatorVisitor::SetSFlag(const IR::U1& value) {
    ir.SetSFlag(value);
}

void TranslatorVisitor::SetCFlag(const IR::U1& value) {
    ir.SetCFlag(value);
}

void TranslatorVisitor::SetOFlag(const IR::U1& value) {
    ir.SetOFlag(value);
}

void TranslatorVisitor::ResetZero() {
    SetZFlag(ir.Imm1(false));
}

void TranslatorVisitor::ResetSFlag() {
    SetSFlag(ir.Imm1(false));
}

void TranslatorVisitor::ResetCFlag() {
    SetCFlag(ir.Imm1(false));
}

void TranslatorVisitor::ResetOFlag() {
    SetOFlag(ir.Imm1(false));
}

}
