// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ampere/control_flow.h"
#include "shader_recompiler/frontend/ampere/translate/impl/impl.h"
#include "shader_recompiler/frontend/ampere/translate/translate.h"

namespace Shader::Ampere {

namespace {
thread_local const std::vector<RegisterTap>* register_taps{};

[[nodiscard]] constexpr bool IsControlFlowOpcode(Sm86::Opcode op) noexcept {
    switch (op) {
    case Sm86::Opcode::BRA:
    case Sm86::Opcode::CALL_REL:
    case Sm86::Opcode::RET:
    case Sm86::Opcode::BRX:
    case Sm86::Opcode::BRXU:
    case Sm86::Opcode::EXIT:
    case Sm86::Opcode::KILL:
    case Sm86::Opcode::TRAP:
        return true;
    default:
        return false;
    }
}
}

void SetRegisterTaps(const std::vector<RegisterTap>* taps) {
    register_taps = taps;
}

void TranslateBlock(Environment& env, IR::Block* block, std::span<const Instruction> code,
                    u32 begin_offset, u32 end_offset, const LoweringOptions& options,
                    bool uses_async_copy, u32& required_texture_buffer,
                    const std::vector<u8>* branch_targets, bool mkw_zero_depth_fallback,
                    bool strict_fp_contraction) {
    if (begin_offset >= end_offset || begin_offset < AmpereLocationBase) {
        return;
    }
    TranslatorVisitor visitor{env,
                              *block,
                              code,
                              options,
                              uses_async_copy,
                              required_texture_buffer,
                              branch_targets,
                              strict_fp_contraction};
    if (((begin_offset - AmpereLocationBase) & 15U) == 8U) {
        const u32 index = (begin_offset - AmpereLocationBase) / static_cast<u32>(sizeof(Instruction));
        if (index < code.size()) {
            if (Sm86::OpcodeOf(code[index]) == Sm86::Opcode::LDG_NOU) {
                const u32 size = code[index].Bits(73, 3), dest = Sm86::Rd(code[index]);
                const u32 count = size == 6U ? 4U : size == 5U ? 2U : 1U;
                if (dest != 255U)
                    for (u32 i = 0; i < count; ++i)
                        visitor.R(dest + i, visitor.ir.Imm32(0U));
            } else
                visitor.LDGSTS(code[index], false);
        }
        return;
    }
    for (u32 offset = begin_offset; offset < end_offset; offset += sizeof(Instruction)) {
        const u32 index = (offset - AmpereLocationBase) / static_cast<u32>(sizeof(Instruction));
        if (index >= code.size()) {
            break;
        }
        if (register_taps != nullptr) {
            for (const RegisterTap& tap : *register_taps) {
                if (tap.pc == index * sizeof(Instruction)) {
                    IR::U32 value{tap.is_register ? visitor.R(tap.value)
                                                  : visitor.ir.Imm32(tap.value)};
                    if (tap.to_float) {
                        const IR::F32 converted{visitor.ir.ConvertUToF(32, 32, value)};
                        value = visitor.ir.BitCast<IR::U32>(
                            IR::F32{visitor.ir.FPMul(converted, visitor.ir.Imm32(tap.scale))});
                    }
                    visitor.R(tap.dst, value);
                }
            }
        }
        const Instruction& insn = code[index];
        const u32 pred_bits = Sm86::GuardPred(insn);
        if (pred_bits == 15U) {
            continue;
        }
        if (pred_bits != 7U && CanIfConvertPredicated(insn)) {
            visitor.SetActiveGuard(visitor.EvalGuard(insn));
        }
        const u32 opcode = Sm86::OpcodeBits(insn);
        const Sm86::OpcodeInfo& info = Sm86::InfoOf(opcode);
        if (!IsDirectTier1Opcode(opcode) && !IsDirectTier2Opcode(opcode) &&
            !IsControlFlowOpcode(info.opcode)) {
            throw NotImplementedException("Unsupported native Ampere opcode {:#05x} at {}", opcode,
                                          index);
        }
        switch (info.family) {
        case Sm86::Family::BRA:
        case Sm86::Family::CALL:
        case Sm86::Family::RET:
        case Sm86::Family::BRX:
        case Sm86::Family::BRXU:
        case Sm86::Family::KILL:
        case Sm86::Family::NOP:
        case Sm86::Family::BSSY:
        case Sm86::Family::BSYNC:
        case Sm86::Family::BREAK:
        case Sm86::Family::WARPSYNC:
        case Sm86::Family::BMOV:
        case Sm86::Family::STUB_SET:
        case Sm86::Family::STUB_END:
            break;
        case Sm86::Family::EXIT:
        case Sm86::Family::TRAP:
            visitor.EXIT();
            break;
        case Sm86::Family::MOV:
            info.is_uniform ? visitor.UMOV(insn) : visitor.MOV(insn);
            break;
        case Sm86::Family::LDC:
            info.is_uniform ? visitor.ULDC(insn) : visitor.LDC(insn);
            break;
        case Sm86::Family::S2R:
            info.is_uniform ? visitor.S2UR(insn) : visitor.S2R(insn);
            break;
        case Sm86::Family::CS2R:
            visitor.CS2R(insn);
            break;
        case Sm86::Family::LEPC:
            visitor.LEPC(insn, index);
            break;
        case Sm86::Family::IADD3:
            visitor.IADD3(insn);
            break;
        case Sm86::Family::LEA:
            visitor.LEA(insn);
            break;
        case Sm86::Family::IABS:
            visitor.IABS(insn);
            break;
        case Sm86::Family::IMNMX:
            visitor.IMNMX(insn);
            break;
        case Sm86::Family::IMAD:
            visitor.IMAD(insn);
            break;
        case Sm86::Family::IMAD_WIDE:
            visitor.IMAD_WIDE(insn);
            break;
        case Sm86::Family::IDP2A:
            visitor.IDP2A(insn);
            break;
        case Sm86::Family::LOP3:
            visitor.LOP3(insn);
            break;
        case Sm86::Family::SHF:
            visitor.SHF(insn);
            break;
        case Sm86::Family::SGXT:
            visitor.SGXT(insn);
            break;
        case Sm86::Family::BMSK:
            visitor.BMSK(insn);
            break;
        case Sm86::Family::PRMT:
            visitor.PRMT(insn);
            break;
        case Sm86::Family::FLO:
            visitor.FLO(insn);
            break;
        case Sm86::Family::POPC:
            visitor.POPC(insn);
            break;
        case Sm86::Family::BREV:
            visitor.BREV(insn);
            break;
        case Sm86::Family::ISETP:
            visitor.ISETP(insn);
            break;
        case Sm86::Family::SEL:
            visitor.SEL(insn);
            break;
        case Sm86::Family::PLOP3:
            visitor.PLOP3(insn);
            break;
        case Sm86::Family::P2R:
            info.is_uniform ? visitor.UP2UR(insn) : visitor.P2R(insn);
            break;
        case Sm86::Family::R2P:
            visitor.R2P(insn);
            break;
        case Sm86::Family::PSETP:
            visitor.CSMTEST(insn);
            break;
        case Sm86::Family::VOTE:
            visitor.VOTE(insn);
            break;
        case Sm86::Family::R2UR:
            visitor.R2UR(insn);
            break;
        case Sm86::Family::REDUX:
            visitor.REDUX(insn);
            break;
        case Sm86::Family::FFMA:
            visitor.FFMA(insn);
            break;
        case Sm86::Family::FMUL:
            visitor.FMUL(insn);
            break;
        case Sm86::Family::FADD:
            visitor.FADD(insn);
            break;
        case Sm86::Family::FMNMX:
            visitor.FMNMX(insn);
            break;
        case Sm86::Family::MUFU:
            visitor.MUFU(insn);
            break;
        case Sm86::Family::IPA:
            visitor.IPA(insn);
            break;
        case Sm86::Family::FSEL:
            visitor.FSEL(insn);
            break;
        case Sm86::Family::FSET:
            visitor.FSET(insn);
            break;
        case Sm86::Family::FSETP:
            visitor.FSETP(insn);
            break;
        case Sm86::Family::F2F:
            visitor.F2F(insn);
            break;
        case Sm86::Family::F2F_64:
            visitor.F2F_64(insn);
            break;
        case Sm86::Family::DMUL:
            visitor.DMUL(insn);
            break;
        case Sm86::Family::DADD:
            visitor.DADD(insn);
            break;
        case Sm86::Family::DFMA:
            visitor.DFMA(insn);
            break;
        case Sm86::Family::F2FP:
            visitor.F2FP(insn);
            break;
        case Sm86::Family::HMUL2:
            visitor.HMUL2(insn);
            break;
        case Sm86::Family::HADD2:
            visitor.HADD2(insn);
            break;
        case Sm86::Family::HFMA2:
            visitor.HFMA2(insn);
            break;
        case Sm86::Family::HSET2:
            visitor.HSET2(insn);
            break;
        case Sm86::Family::HSETP2:
            visitor.HSETP2(insn);
            break;
        case Sm86::Family::HMNMX2:
            visitor.HMNMX2(insn);
            break;
        case Sm86::Family::FSWZADD:
            visitor.FSWZADD(insn);
            break;
        case Sm86::Family::F2I_64:
            visitor.F2I_64(insn);
            break;
        case Sm86::Family::I2F_64:
            visitor.I2F_64(insn);
            break;
        case Sm86::Family::F2IP:
            visitor.F2IP(insn);
            break;
        case Sm86::Family::F2I:
            visitor.F2I(insn);
            break;
        case Sm86::Family::FRND:
            visitor.FRND(insn);
            break;
        case Sm86::Family::I2F:
            visitor.I2F(insn);
            break;
        case Sm86::Family::I2FP:
            visitor.I2FP(insn);
            break;
        case Sm86::Family::LDG:
            visitor.LDG(insn);
            break;
        case Sm86::Family::STG:
            visitor.STG(insn);
            break;
        case Sm86::Family::ATOMG:
            visitor.ATOMG(insn);
            break;
        case Sm86::Family::RED:
            visitor.RED(insn);
            break;
        case Sm86::Family::LDS_STS:
            visitor.LDS_STS(insn);
            break;
        case Sm86::Family::ATOMS:
            visitor.ATOMS(insn);
            break;
        case Sm86::Family::ATOMS_POPC_INC:
            visitor.ATOMS_POPC_INC(insn);
            break;
        case Sm86::Family::LDGSTS: {
            const bool load_global =
                (end_offset == offset + 8U) ||
                ((insn.Bits(87, 3) |
                  (insn.Bits(((insn.words[2] & ~(0x07800000U | 0x17fU)) == 0x08101c00U &&
                              !((insn.words[2] & ~(0x03800000U | 0x7fU)) == 0x0c101c00U &&
                                !(insn.words[1] & 0xf000U) && insn.Bits(64, 6) < 63U &&
                                !(insn.Bits(64, 6) & 1U)))
                                 ? 90U
                                 : 70U,
                             1)
                   << 3)) == 7U);
            visitor.LDGSTS(insn, load_global);
            break;
        }
        case Sm86::Family::LDL_STL:
            visitor.LDL_STL(insn);
            break;
        case Sm86::Family::DEPBAR:
            visitor.DEPBAR(insn);
            break;
        case Sm86::Family::MEMBAR:
            visitor.MEMBAR(insn);
            break;
        case Sm86::Family::ERRBAR:
            visitor.ERRBAR();
            break;
        case Sm86::Family::LDGDEPBAR:
            visitor.LDGDEPBAR();
            break;
        case Sm86::Family::BAR_SYNC:
            visitor.BAR_SYNC();
            break;
        case Sm86::Family::AL2P:
            visitor.AL2P(insn);
            break;
        case Sm86::Family::ALD_AST:
            visitor.ALD_AST(insn);
            break;
        case Sm86::Family::OUT_EMIT:
            visitor.OUT(insn);
            break;
        case Sm86::Family::ISBE:
            visitor.ISBE(insn);
            break;
        case Sm86::Family::TEX:
            visitor.TEX(insn);
            if (mkw_zero_depth_fallback && index == 0x190U / sizeof(Instruction)) {
                const auto empty = [&] {
                    const auto pair = visitor.ir.BitwiseOr(visitor.R(8), visitor.R(9));
                    return visitor.ir.IEqual(pair, visitor.ir.Imm32(0U));
                };
                const auto lod = visitor.R(3);
                auto ground = visitor.R(8);
                auto surface = visitor.R(9);
                auto offshore = empty();
                for (u32 level = 0; level < 5; ++level) {
                    visitor.F(3, visitor.ir.Imm32(static_cast<float>(level)));
                    visitor.TEX(insn);
                    ground = IR::U32{visitor.ir.Select(offshore, visitor.R(8), ground)};
                    surface = IR::U32{visitor.ir.Select(offshore, visitor.R(9), surface)};
                    offshore = visitor.ir.LogicalAnd(offshore, empty());
                }

                const auto x = visitor.F(6);
                const auto y = visitor.F(7);
                visitor.F(3, visitor.ir.Imm32(4.0f));
                const auto probe = [&](float dx, float dy) {
                    visitor.F(6, IR::F32{visitor.ir.FPAdd(x, visitor.ir.Imm32(dx))});
                    visitor.F(7, IR::F32{visitor.ir.FPAdd(y, visitor.ir.Imm32(dy))});
                    visitor.TEX(insn);
                    const auto wet = visitor.ir.FPGreaterThan(visitor.F(9), visitor.F(8));
                    offshore = visitor.ir.LogicalAnd(offshore, visitor.ir.LogicalOr(empty(), wet));
                };
                constexpr float radius = 32.0f / 16000.0f;
                probe(radius, 0);
                probe(-radius, 0);
                probe(0, radius);
                probe(0, -radius);
                visitor.F(6, x);
                visitor.F(7, y);
                visitor.R(8, IR::U32{visitor.ir.Select(offshore, visitor.ir.Imm32(0xbd4ccccdU),
                                                       ground)});
                visitor.R(9, surface);
                visitor.R(3, lod);
            }
            if (mkw_zero_depth_fallback && index == 0x1a0U / sizeof(Instruction)) {
                const auto synthetic = visitor.ir.FPLessThan(visitor.F(8), visitor.ir.Imm32(0.0f));
                const auto x = visitor.F(6);
                const auto y = visitor.F(7);
                const auto strength = visitor.F(10);
                const auto foam = visitor.F(11);
                auto boundary = visitor.ir.Imm1(false);
                const auto changed = [&](IR::F32 a, IR::F32 b) {
                    const auto delta = visitor.ir.FPAbs(visitor.ir.FPAdd(a, visitor.ir.FPNeg(b)));
                    return visitor.ir.FPGreaterThan(delta, visitor.ir.Imm32(0.0625f));
                };
                constexpr float step = 3.0f / 2048.0f;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) {
                            continue;
                        }
                        visitor.F(6, IR::F32{visitor.ir.FPAdd(x, visitor.ir.Imm32(static_cast<float>(dx) * step))});
                        visitor.F(7, IR::F32{visitor.ir.FPAdd(y, visitor.ir.Imm32(static_cast<float>(dy) * step))});
                        visitor.TEX(insn);
                        boundary = visitor.ir.LogicalOr(boundary, changed(strength, visitor.F(10)));
                        boundary = visitor.ir.LogicalOr(boundary, changed(foam, visitor.F(11)));
                    }
                }
                visitor.F(6, x);
                visitor.F(7, y);
                visitor.F(10, strength);
                visitor.F(11, foam);
                const auto shore = visitor.ir.LogicalAnd(synthetic, boundary);
                visitor.F(8, IR::F32{visitor.ir.Select(shore, visitor.ir.Imm32(0.001f), visitor.F(8))});
            }
            break;
        case Sm86::Family::TLD4:
            visitor.TLD4(insn, index);
            break;
        case Sm86::Family::TLD:
            visitor.TLD(insn);
            break;
        case Sm86::Family::TMML:
            visitor.TMML(insn);
            break;
        case Sm86::Family::TXD:
            visitor.TXD(insn);
            break;
        case Sm86::Family::TXQ:
            visitor.TXQ(insn);
            break;
        case Sm86::Family::SULD:
            visitor.SULD(insn);
            break;
        case Sm86::Family::SUST_D:
            visitor.SUST_D(insn);
            break;
        case Sm86::Family::SUST:
            visitor.SUST(insn);
            break;
        case Sm86::Family::SUATOM:
            visitor.SUATOM(insn);
            break;
        case Sm86::Family::SURED:
            visitor.SURED(insn);
            break;
        case Sm86::Family::SHFL:
            visitor.SHFL(insn);
            break;
        case Sm86::Family::MATCH_ALL:
            visitor.MATCH_ALL(insn);
            break;
        case Sm86::Family::MOVM:
            visitor.MOVM(insn);
            break;
        case Sm86::Family::HMMA:
            visitor.HMMA(insn);
            break;
        case Sm86::Family::LDSM:
            visitor.LDSM(insn);
            break;
        default:
            throw NotImplementedException("Unsupported native Ampere opcode {:#05x} at {}", opcode,
                                          index);
        }
        visitor.SetActiveGuard(std::nullopt);
    }
}

}
