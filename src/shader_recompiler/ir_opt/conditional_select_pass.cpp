// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/ir/value.h"
#include "shader_recompiler/ir_opt/conditional_guards.h"
#include "shader_recompiler/ir_opt/passes.h"

namespace Shader::Optimization {

void ConditionalSelectPass(IR::Program& program) {
    for (IR::Block* const block : program.post_order_blocks) {
        const IR::Block* const header{ConditionalHeader(block)};
        if (header == nullptr) {
            continue;
        }
        const IR::Value guard{header->back().Arg(0)};
        for (IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::Phi) {
                continue;
            }
            for (size_t arg = 0; arg < inst.NumArgs(); ++arg) {
                IR::Value value{inst.Arg(arg)};
                const IR::Inst* select{value.TryInstRecursive()};
                bool changed{};
                while (select != nullptr && select->GetOpcode() == IR::Opcode::SelectU32) {
                    const std::optional<bool> taken{KnownPredicate(guard, select->Arg(0))};
                    if (!taken) {
                        break;
                    }
                    value = select->Arg(*taken ? 1 : 2);
                    select = value.TryInstRecursive();
                    changed = true;
                }
                if (changed) {
                    inst.SetArg(arg, value);
                }
            }
        }
    }
}

}
