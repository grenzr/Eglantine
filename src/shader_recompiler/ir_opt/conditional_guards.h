// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <utility>

#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/value.h"

namespace Shader::Optimization {

[[nodiscard]] inline const IR::Block* ConditionalHeader(const IR::Block* body) {
    const auto predecessors{body->ImmPredecessors()};
    const auto successors{body->ImmSuccessors()};
    if (predecessors.size() != 1 || successors.size() != 1) return nullptr;
    const IR::Block* const header{predecessors[0]};
    const auto targets{header->ImmSuccessors()};
    if (targets.size() != 2 || targets[0] != body || targets[1] != successors[0] ||
        targets[1]->ImmPredecessors().size() != 2 || header->empty() ||
        header->back().GetOpcode() != IR::Opcode::ConditionRef) {
        return nullptr;
    }
    return header;
}

[[nodiscard]] inline std::pair<IR::Value, bool> Condition(IR::Value value) {
    bool negated{};
    while (const IR::Inst* inst = value.TryInstRecursive()) {
        if (inst->GetOpcode() == IR::Opcode::LogicalNot) negated = !negated;
        else if (inst->GetOpcode() != IR::Opcode::ConditionRef) break;
        value = inst->Arg(0);
    }
    return {value.Resolve(), negated};
}

[[nodiscard]] inline std::optional<bool> KnownPredicate(IR::Value guard, IR::Value predicate) {
    const auto [condition, negated] = Condition(predicate);
    const auto match = [&](IR::Value term) -> std::optional<bool> {
        const auto [other, inverted] = Condition(term);
        if (condition == other) {
            return negated == inverted;
        }
        return std::nullopt;
    };
    if (const auto result = match(guard)) {
        return result;
    }
    const auto* inst = guard.TryInstRecursive();
    if (inst && inst->GetOpcode() == IR::Opcode::LogicalAnd) {
        if (const auto result = match(inst->Arg(0))) {
            return result;
        }
        return match(inst->Arg(1));
    }
    return std::nullopt;
}

}
