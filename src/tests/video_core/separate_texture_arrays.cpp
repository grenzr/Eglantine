// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <span>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#define SPV_ENABLE_UTILITY_CODE
#include <spirv/unified1/spirv.hpp11>

#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/shader_info.h"

namespace {

using namespace Shader;
namespace SPIRV = Shader::Backend::SPIRV;

Shader::TextureDescriptor MakeTexture(u32 count, bool bindless = false) {
    return Shader::TextureDescriptor{
        .type = Shader::TextureType::Color2D,
        .is_depth = false,
        .is_multisample = false,
        .is_integer = false,
        .has_secondary = false,
        .cbuf_index = 0,
        .cbuf_offset = 0,
        .shift_left = 0,
        .secondary_cbuf_index = 0,
        .secondary_cbuf_offset = 0,
        .secondary_shift_left = 0,
        .count = count,
        .size_shift = 0,
        .handle_program = ~0U,
        .bindless = bindless,
        .element_stride = 0,
    };
}

std::vector<u32> EmitFragment(std::span<const Shader::TextureDescriptor> descriptors,
                              bool separate, Stage stage = Stage::Fragment) {
    ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    ir.Prologue();
    ir.Epilogue();
    IR::Program program{};
    program.stage = stage;
    if (stage == Stage::Compute) {
        program.workgroup_size = {32, 1, 1};
    }
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    program.syntax_list = {{{.block = &block}, IR::AbstractSyntaxNode::Type::Block},
                           {{}, IR::AbstractSyntaxNode::Type::Return}};
    program.info.texture_descriptors.assign(descriptors.begin(), descriptors.end());
    Shader::Profile profile{};
    profile.supported_spirv = 0x00010500;
    profile.unified_descriptor_binding = true;
    profile.separate_texture_arrays = separate;
    Shader::RuntimeInfo runtime{};
    Shader::Backend::Bindings bindings{};
    return SPIRV::EmitSPIRV(profile, runtime, program, bindings);
}

struct VariableDecoration {
    u32 binding{~0U};
    u32 set{~0U};
};

std::unordered_map<u32, VariableDecoration> ReadDecorations(const std::vector<u32>& code) {
    std::unordered_map<u32, VariableDecoration> result;
    for (size_t offset = 5; offset < code.size();) {
        const u32 count = code[offset] >> 16;
        REQUIRE(count != 0);
        const auto op = static_cast<spv::Op>(code[offset] & 0xffff);
        if (op == spv::Op::OpVariable) {
            result.try_emplace(code[offset + 1]);
        } else if (op == spv::Op::OpDecorate) {
            const u32 target = code[offset + 1];
            const auto decoration = static_cast<spv::Decoration>(code[offset + 2]);
            if (decoration == spv::Decoration::Binding) {
                result[target].binding = code[offset + 3];
            } else if (decoration == spv::Decoration::DescriptorSet) {
                result[target].set = code[offset + 3];
            }
        }
        offset += count;
    }
    return result;
}

}

TEST_CASE("Separate texture arrays have explicit size bounds",
          "[video_core][separate_texture_arrays]") {
    CHECK_FALSE(IsSeparateTextureArray(MakeTexture(0)));
    CHECK_FALSE(IsSeparateTextureArray(MakeTexture(63)));
    CHECK(IsSeparateTextureArray(MakeTexture(64)));
    CHECK(IsSeparateTextureArray(MakeTexture(4096)));
    CHECK_FALSE(IsSeparateTextureArray(MakeTexture(4097)));
    CHECK_FALSE(IsSeparateTextureArray(MakeTexture(1024, true)));

    Shader::Info info{};
    info.texture_descriptors.push_back(MakeTexture(4));
    info.texture_descriptors.push_back(MakeTexture(1024));
    info.texture_descriptors.push_back(MakeTexture(4097));
    info.texture_descriptors.push_back(MakeTexture(64));
    CHECK(NumSeparateTextureElements(info) == 1088);
}

TEST_CASE("Graphics shaders place large texture arrays in the separate set",
          "[video_core][spirv][separate_texture_arrays]") {
    std::array descriptors{MakeTexture(1024), MakeTexture(4), MakeTexture(64)};
    const auto with_separate = EmitFragment(descriptors, true);
    const auto without_separate = EmitFragment(descriptors, false);

    std::vector<VariableDecoration> separated_decorations;
    for (const auto& [id, decoration] : ReadDecorations(with_separate)) {
        if (decoration.set == Shader::SEPARATE_TEXTURE_ARRAY_SET) {
            separated_decorations.push_back(decoration);
        }
    }
    std::ranges::sort(separated_decorations, {}, &VariableDecoration::binding);
    REQUIRE(separated_decorations.size() == 2);
    CHECK(separated_decorations[0].binding == 0);
    CHECK(separated_decorations[1].binding == 1);

    std::vector<VariableDecoration> small_decorations;
    for (const auto& [id, decoration] : ReadDecorations(with_separate)) {
        if (decoration.set == 0 && decoration.binding != ~0U) {
            small_decorations.push_back(decoration);
        }
    }
    REQUIRE(small_decorations.size() == 1);
    CHECK(small_decorations[0].binding == 0);

    u32 bound_variables{};
    for (const auto& [id, decoration] : ReadDecorations(without_separate)) {
        if (decoration.binding != ~0U) {
            ++bound_variables;
            CHECK(decoration.set == 0);
        }
    }
    CHECK(bound_variables == 3);
}

TEST_CASE("Compute shaders keep large texture arrays in set zero",
          "[video_core][spirv][separate_texture_arrays]") {
    std::array descriptors{MakeTexture(1024)};
    const auto code = EmitFragment(descriptors, true, Stage::Compute);
    bool found{};
    for (const auto& [id, decoration] : ReadDecorations(code)) {
        if (decoration.binding != ~0U) {
            found = true;
            CHECK(decoration.set == 0);
        }
    }
    CHECK(found);
}
