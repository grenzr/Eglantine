// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <type_traits>

#include "common/bit_field.h"
#include "common/common_types.h"
#include "shader_recompiler/frontend/ir/flow_test.h"
#include "shader_recompiler/frontend/maxwell/sm53_fields.h"

namespace Shader::Maxwell {

struct Predicate {
    Predicate() = default;
    Predicate(unsigned index_, bool negated_ = false) : index{index_}, negated{negated_} {}
    Predicate(bool value) : index{7}, negated{!value} {}
    Predicate(u64 raw) : index{static_cast<unsigned>(raw & 7)}, negated{(raw & 8) != 0} {}

    unsigned index;
    bool negated;
};

inline bool operator==(const Predicate& lhs, const Predicate& rhs) noexcept {
    return lhs.index == rhs.index && lhs.negated == rhs.negated;
}

inline bool operator!=(const Predicate& lhs, const Predicate& rhs) noexcept {
    return !(lhs == rhs);
}

union Instruction {
    Instruction(u64 raw_) : raw{raw_} {}

    u64 raw;

    union {
        BitField<Sm53::FieldBranchCbufForm.offset, Sm53::FieldBranchCbufForm.width, u64> is_cbuf;
        BitField<Sm53::FieldBranchCcTest.offset, Sm53::FieldBranchCcTest.width, IR::FlowTest>
            flow_test;

        [[nodiscard]] u32 Absolute() const noexcept {
            return Sm53::BranchAddr(raw_branch);
        }

        [[nodiscard]] s32 Offset() const noexcept {
            return Sm53::BranchTarget(raw_branch);
        }

    private:
        u64 raw_branch;
    } branch;

    [[nodiscard]] Predicate Pred() const noexcept {
        return Predicate{Sm53::Pred4(raw)};
    }
};
static_assert(std::is_trivially_copyable_v<Instruction>);

}
