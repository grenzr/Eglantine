// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <span>
#include <vector>

#include "common/common_types.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ir/basic_block.h"

namespace Shader::Ampere {

/// Debug tap (EDEN_NX2_REG_TAP): before the instruction at byte offset `pc`, set R`dst` to
/// R`value` (is_register; converted from unsigned to float when to_float) or to the 32-bit
/// constant `value`.
struct RegisterTap {
    u32 pc{};
    u32 dst{};
    bool is_register{};
    bool to_float{};
    f32 scale{1.0f}; ///< Applied to a converted (to_float) value.
    u32 value{};
};

/// Taps TranslateBlock applies on this thread until reset with nullptr.
void SetRegisterTaps(const std::vector<RegisterTap>* taps);

void TranslateBlock(Environment& env, IR::Block* block, std::span<const Instruction> code,
                    u32 begin_offset, u32 end_offset, const LoweringOptions& options,
                    bool uses_async_copy, u32& required_texture_buffer,
                    const std::vector<u8>* branch_targets, bool mkw_zero_depth_fallback = false,
                    bool strict_fp_contraction = false);

} // namespace Shader::Ampere
