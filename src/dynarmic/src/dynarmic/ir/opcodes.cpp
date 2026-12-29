/* This file is part of the dynarmic project.
 * Copyright (c) 2016 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include "dynarmic/ir/opcodes.h"

#include <algorithm>
#include <array>
#include <initializer_list>

#include "dynarmic/ir/type.h"

namespace Dynarmic::IR {


namespace OpcodeInfo {

constexpr Type Void = Type::Void;
constexpr Type A32Reg = Type::A32Reg;
constexpr Type A32ExtReg = Type::A32ExtReg;
constexpr Type A64Reg = Type::A64Reg;
constexpr Type A64Vec = Type::A64Vec;
constexpr Type Opaque = Type::Opaque;
constexpr Type U1 = Type::U1;
constexpr Type U8 = Type::U8;
constexpr Type U16 = Type::U16;
constexpr Type U32 = Type::U32;
constexpr Type U64 = Type::U64;
constexpr Type U128 = Type::U128;
constexpr Type CoprocInfo = Type::CoprocInfo;
constexpr Type NZCV = Type::NZCVFlags;
constexpr Type Cond = Type::Cond;
constexpr Type Table = Type::Table;
constexpr Type AccType = Type::AccType;

constexpr OpcodeMeta MakeMeta(Type type, std::initializer_list<Type> args) {
    OpcodeMeta meta{{}, type, u16(args.size())};
    std::copy(args.begin(), args.end(), meta.arg_types.begin());
    return meta;
}

constexpr std::array<OpcodeMeta, OpcodeCount> table{
#define OPCODE(name, type, ...) MakeMeta(type, {__VA_ARGS__}),
#define A32OPC(name, type, ...) MakeMeta(type, {__VA_ARGS__}),
#define A64OPC(name, type, ...) MakeMeta(type, {__VA_ARGS__}),
#include "./opcodes.inc"
#undef OPCODE
#undef A32OPC
#undef A64OPC
};

}

alignas(64) constinit const std::array<OpcodeMeta, OpcodeCount> opcode_info = OpcodeInfo::table;

std::string_view GetNameOf(Opcode op) noexcept {
    static const std::string_view opcode_names[] = {
#define OPCODE(name, type, ...) #name,
#define A32OPC(name, type, ...) #name,
#define A64OPC(name, type, ...) #name,
#include "./opcodes.inc"
#undef OPCODE
#undef A32OPC
#undef A64OPC
    };
    return opcode_names[size_t(op)];
}

}
