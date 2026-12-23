// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spirv/unified1/spirv.hpp11>

#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"

namespace {
using namespace Shader;

std::vector<std::vector<u32>> Instructions(const std::vector<u32>& code, spv::Op opcode) {
    std::vector<std::vector<u32>> result;
    for (size_t offset = 5; offset < code.size();) {
        const u32 size = code[offset] >> 16;
        REQUIRE(size != 0);
        REQUIRE(offset + size <= code.size());
        if ((code[offset] & 0xffffU) == static_cast<u32>(opcode)) {
            const auto words = std::span{code}.subspan(offset + 1, size - 1);
            result.emplace_back(words.begin(), words.end());
        }
        offset += size;
    }
    return result;
}

struct Fixture {
    ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::Program program;
    Profile profile{};

    explicit Fixture(bool aliasing) {
        program.stage = Stage::Compute;
        program.workgroup_size = {1, 1, 1};
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.syntax_list = {{{.block = &block}, IR::AbstractSyntaxNode::Type::Block},
                               {{}, IR::AbstractSyntaxNode::Type::Return}};
        profile.supported_spirv = 0x00010300;
        profile.support_int64 = true;
        profile.unified_descriptor_binding = true;
        profile.support_descriptor_aliasing = aliasing;
        auto& info = program.info;
        info.constant_buffer_descriptors = {{0, 1}};
        info.constant_buffer_mask = 1;
        info.constant_buffer_used_sizes[0] = 0x400;
        info.used_constant_buffer_types = IR::Type::U32 | IR::Type::U32x2;
        info.used_storage_buffer_types = IR::Type::U32 | IR::Type::U32x4;
        info.storage_buffers_descriptors = {{0, 0, 1, true}};
    }

    std::vector<u32> Emit(const std::string& name) {
        auto code = Backend::SPIRV::EmitSPIRV(profile, program);
        if (const char* directory = std::getenv("EGLANTINE_SPIRV_SSBO_ALIASING_OUTPUT")) {
            std::filesystem::create_directories(directory);
            std::ofstream file{std::filesystem::path{directory} / (name + ".spv"),
                               std::ios::binary};
            file.write(reinterpret_cast<const char*>(code.data()),
                       static_cast<std::streamsize>(code.size() * sizeof(u32)));
            REQUIRE(file.good());
        }
        return code;
    }
};

IR::Value CbufVector(IR::IREmitter& ir, u32 words) {
    const auto word = [&](u32 index) {
        return ir.GetCbuf(ir.Imm32(0), ir.Imm32(0x80 + index * 4));
    };
    return words == 2 ? ir.CompositeConstruct(word(0), word(1))
                      : ir.CompositeConstruct(word(0), word(1), word(2), word(3));
}

struct StorageBufferVariables {
    std::set<u32> aliased;
    std::map<u32, std::pair<u32, u32>> binding;
    std::set<u32> variables;
};

StorageBufferVariables ParseStorageBuffers(const std::vector<u32>& code) {
    StorageBufferVariables result;
    std::map<u32, u32> set;
    for (const auto& op : Instructions(code, spv::Op::OpDecorate)) {
        const u32 target = op[0];
        const auto decoration = static_cast<spv::Decoration>(op[1]);
        if (decoration == spv::Decoration::Aliased) {
            result.aliased.insert(target);
        } else if (decoration == spv::Decoration::Binding) {
            result.binding[target].second = op[2];
        } else if (decoration == spv::Decoration::DescriptorSet) {
            set[target] = op[2];
        }
    }
    for (const auto& op : Instructions(code, spv::Op::OpVariable)) {
        if (op[2] == static_cast<u32>(spv::StorageClass::StorageBuffer)) {
            result.variables.insert(op[1]);
        }
    }
    for (const u32 variable : result.variables) {
        result.binding[variable].first = set[variable];
    }
    return result;
}
}

TEST_CASE("Storage buffer views sharing a binding are decorated Aliased",
          "[video_core][spirv][storage_aliasing]") {
    for (const bool aliasing : {true, false}) {
        CAPTURE(aliasing);
        Fixture fixture{aliasing};
        IR::IREmitter ir{fixture.block};
        fixture.block.AppendNewInst(IR::Opcode::WriteStorage32,
                                    {ir.Imm32(0), ir.Imm32(0x20), ir.Imm32(0x1234)});
        fixture.block.AppendNewInst(
            IR::Opcode::WriteStorage128,
            {ir.Imm32(0), ir.Imm32(0x40), CbufVector(ir, 4)});
        const auto code = fixture.Emit(std::string{"ssbo-aliasing-"} +
                                       (aliasing ? "alias" : "noalias"));
        const StorageBufferVariables buffers = ParseStorageBuffers(code);

        std::map<std::pair<u32, u32>, std::vector<u32>> groups;
        for (const u32 variable : buffers.variables) {
            const auto& [descriptor_set, binding] = buffers.binding.at(variable);
            groups[{descriptor_set, binding}].push_back(variable);
        }
        bool any_shared = false;
        for (const auto& [key, variables] : groups) {
            if (variables.size() < 2) {
                continue;
            }
            any_shared = true;
            for (const u32 variable : variables) {
                CHECK(buffers.aliased.contains(variable) == aliasing);
            }
        }
        if (aliasing) {
            CHECK(buffers.variables.size() >= 2);
            CHECK(any_shared);
        } else {
            for (const u32 variable : buffers.variables) {
                CHECK_FALSE(buffers.aliased.contains(variable));
            }
        }
    }
}
