// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

/* This file is part of the dynarmic project.
 * Copyright (c) 2016 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#pragma once

#include <array>

#include "dynarmic/mcl/intrusive_list.hpp"
#include "common/common_types.h"

#include "dynarmic/ir/value.h"
#include "dynarmic/ir/opcodes.h"

namespace Dynarmic::IR {

enum class Opcode;
enum class Type : u16;

constexpr size_t max_arg_count = 4;

class Inst final : public mcl::intrusive_list_node<Inst> {
public:
    explicit Inst(Opcode op) : op(op) {}

    bool AreAllArgsImmediates() const;

    size_t UseCount() const { return use_count; }
    bool HasUses() const { return use_count > 0; }

    inline bool HasAssociatedPseudoOperation() const noexcept {
        return next_pseudoop && !IsAPseudoOperation(op);
    }
    Inst* GetAssociatedPseudoOperation(Opcode opcode);

    Opcode GetOpcode() const { return op; }
    Type GetType() const;
    inline size_t NumArgs() const noexcept {
        return GetNumArgsOf(op);
    }

    inline Value GetArg(size_t index) const noexcept {
        DEBUG_ASSERT(index < GetNumArgsOf(op));
        DEBUG_ASSERT(!args[index].IsEmpty() || GetArgTypeOf(op, index) == IR::Type::Opaque);
        return args[index];
    }
    void SetArg(size_t index, Value value) noexcept;

    inline void Invalidate() noexcept {
        ClearArgs();
        op = Opcode::Void;
    }
    void ClearArgs();

    void ReplaceUsesWith(Value replacement);

    void SetName(unsigned value) { name = value; }
    unsigned GetName() const { return name; }

    void Use(const Value& value);
    void UndoUse(const Value& value);

    Opcode op;
    Inst* next_pseudoop = nullptr;
    unsigned use_count = 0;
    unsigned name = 0;
    alignas(64) std::array<Value, max_arg_count> args;
};

inline Value::Value(Inst* value)
        : type(Type::Opaque) {
    inner.inst = value;
}

inline bool Value::IsIdentity() const noexcept {
    return type == Type::Opaque && inner.inst->GetOpcode() == Opcode::Identity;
}

inline bool Value::IsEmpty() const noexcept {
    return type == Type::Void;
}

inline bool Value::IsImmediate() const noexcept {
    Value const* value = this;
    while (value->IsIdentity())
        value = &value->inner.inst->args[0];
    return value->type != Type::Opaque;
}

inline Type Value::GetType() const noexcept {
    Value const* value = this;
    while (value->IsIdentity())
        value = &value->inner.inst->args[0];
    return value->type == Type::Opaque ? GetTypeOf(value->inner.inst->GetOpcode()) : value->type;
}

inline Inst* Value::GetInst() const {
    ASSERT(type == Type::Opaque);
    return inner.inst;
}

inline Type Inst::GetType() const {
    return op == Opcode::Identity ? args[0].GetType() : GetTypeOf(op);
}

}
