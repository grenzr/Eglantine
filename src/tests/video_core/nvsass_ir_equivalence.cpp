// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ampere/control_flow.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/translate/translate.h"
#include "shader_recompiler/frontend/ampere/translate_program.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/decode.h"
#include "shader_recompiler/frontend/maxwell/opcodes.h"
#include "shader_recompiler/frontend/maxwell/translate/translate.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/program_header.h"

namespace {

using Shader::Ampere::AnalyzeProgram;
using Shader::Ampere::CanIfConvertPredicated;
using Shader::Ampere::Instruction;
using Shader::Ampere::IsDirectTier1Opcode;
using Shader::Ampere::IsDirectTier2Opcode;
using Shader::Ampere::LoweringOptions;
using Shader::Ampere::TranslateBlock;
using Shader::Ampere::TranslateProgram;
using Shader::Ampere::UsesUniformGuardPredicate;

constexpr u32 Sched = 0x000fe200U;
constexpr Instruction AmpExit{{0x0000794dU, 0U, 0x03800000U, Sched}};
constexpr Instruction AmpNop{{0x00007918U, 0U, 0U, Sched}};

[[nodiscard]] u64 Fnv1a64(std::string_view data, u64 hash = 14695981039346656037ULL) noexcept {
    for (const char ch : data) {
        hash ^= static_cast<u8>(ch);
        hash *= 1099511628211ULL;
    }
    return hash;
}

[[nodiscard]] u64 Fnv1aU64(u64 value, u64 hash = 14695981039346656037ULL) noexcept {
    for (u32 i = 0; i < 8; ++i) {
        hash ^= (value >> (i * 8U)) & 0xffU;
        hash *= 1099511628211ULL;
    }
    return hash;
}

[[nodiscard]] std::string NormalizeIrDump(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            nl = text.size();
        }
        std::string_view line = text.substr(pos, nl - pos);
        if (line.size() >= 19 && line[0] == '[' && line[17] == ']' && line[18] == ' ') {
            line.remove_prefix(19);
        }
        out.append(line);
        if (nl < text.size()) {
            out.push_back('\n');
            pos = nl + 1;
        } else {
            break;
        }
    }
    return out;
}

void MaybeDumpText(const char* name, std::string_view content) {
    const char* dir = std::getenv("EGLANTINE_DUMP_IR_DIR");
    if (dir == nullptr || dir[0] == '\0') {
        return;
    }
    const std::filesystem::path dir_path{dir};
    std::filesystem::create_directories(dir_path);
    std::ofstream out(dir_path / name, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

class MaxwellTestEnv final : public Shader::Environment {
public:
    explicit MaxwellTestEnv(std::span<const u64> insns, Shader::Stage s = Shader::Stage::Fragment)
        : code{insns} {
        stage = s;
        is_proprietary_driver = true;
        start_address = 0x50;
        std::memset(&sph, 0, sizeof(sph));
        if (s == Shader::Stage::Fragment) {
            sph.ps.omap.target = 0xf;
        }
    }

    u64 ReadInstruction(u32 address) override {
        if (address < 0x50U) {
            return 0;
        }
        const u32 rel = address - 0x50U;
        if ((rel % 32U) == 0U) {
            return 0;
        }
        const u32 group = rel / 32U;
        const u32 slot = (rel % 32U) / 8U - 1U;
        const size_t idx = static_cast<size_t>(group) * 3U + slot;
        return idx < code.size() ? code[idx] : 0xE30000000007000FULL;
    }
    u32 ReadCbufValue(u32 cbuf_index, u32 cbuf_offset) override {
        return 0x100U + cbuf_index * 16U + cbuf_offset;
    }
    Shader::TextureType ReadTextureType(u32) override {
        return Shader::TextureType::Color2D;
    }
    Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override {
        return Shader::TexturePixelFormat::A8B8G8R8_UNORM;
    }
    bool IsTexturePixelFormatInteger(u32) override {
        return false;
    }
    u32 ReadViewportTransformState() override {
        return 1;
    }
    u32 TextureBoundBuffer() const override {
        return 2;
    }
    u32 LocalMemorySize() const override {
        return 256;
    }
    u32 SharedMemorySize() const override {
        return 16 * 1024;
    }
    std::array<u32, 3> WorkgroupSize() const override {
        return {32, 1, 1};
    }
    bool HasHLEMacroState() const override {
        return false;
    }
    std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32, u32) override {
        return std::nullopt;
    }
    void Dump(u64, u64) override {}

private:
    std::span<const u64> code;
};

class AmpereTestEnv final : public Shader::Environment {
public:
    explicit AmpereTestEnv(Shader::Stage s = Shader::Stage::Compute,
                           std::vector<u32> c1_words = {})
        : c1{std::move(c1_words)} {
        stage = s;
        is_proprietary_driver = true;
        start_address = (s == Shader::Stage::Compute) ? sizeof(Shader::ProgramHeader) : 0;
        std::memset(&sph, 0, sizeof(sph));
        if (s == Shader::Stage::Fragment) {
            sph.ps.omap.target = 0xf;
        }
    }

    u64 ReadInstruction(u32) override {
        return 0;
    }
    bool IsNativeProgram() const override {
        return true;
    }
    u32 ReadCbufValue(u32 cbuf_index, u32 cbuf_offset) override {
        if (cbuf_index == 1 && (cbuf_offset / 4U) < c1.size()) {
            return c1[cbuf_offset / 4U];
        }
        return 0x101U + cbuf_index * 16U + cbuf_offset;
    }
    Shader::TextureType ReadTextureType(u32) override {
        return Shader::TextureType::Color2D;
    }
    Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override {
        return Shader::TexturePixelFormat::A8B8G8R8_UNORM;
    }
    bool IsTexturePixelFormatInteger(u32) override {
        return false;
    }
    u32 ReadViewportTransformState() override {
        return 1;
    }
    u32 TextureBoundBuffer() const override {
        return 2;
    }
    u32 LocalMemorySize() const override {
        return 256;
    }
    u32 SharedMemorySize() const override {
        return 16 * 1024;
    }
    std::array<u32, 3> WorkgroupSize() const override {
        return {32, 1, 1};
    }
    bool HasHLEMacroState() const override {
        return false;
    }
    std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32, u32) override {
        return std::nullopt;
    }
    void Dump(u64, u64) override {}

private:
    std::vector<u32> c1;
};

Shader::HostTranslateInfo MakeHostInfo() {
    Shader::HostTranslateInfo info{};
    info.support_float16 = true;
    info.support_int64 = true;
    info.support_float64 = true;
    info.min_ssbo_alignment = 16;
    info.support_viewport_index_layer = true;
    info.support_conditional_barrier = true;
    return info;
}

constexpr u64 Mw(u16 top16, u32 rd = 2, u32 ra = 4, u32 op20 = 6, u32 rc = 0, u32 pred = 7,
                 u64 extra = 0) noexcept {
    return (u64{top16} << 48) | (u64{rc & 0xffU} << 39) | (u64{op20} << 20) |
           (u64{pred & 0xfU} << 16) | (u64{ra & 0xffU} << 8) | u64{rd & 0xffU} | extra;
}

constexpr u64 MwCbuf(u16 top16, u32 rd = 2, u32 ra = 4, u32 bank = 2, u32 word_off = 4,
                     u32 rc = 0, u64 extra = 0) noexcept {
    return (u64{top16} << 48) | (u64{rc & 0xffU} << 39) | (u64{bank & 0x1fU} << 34) |
           (u64{word_off & 0x3fffU} << 20) | (u64{7} << 16) | (u64{ra & 0xffU} << 8) |
           u64{rd & 0xffU} | extra;
}

constexpr u64 MwImm20(u16 top16, u32 rd = 2, u32 ra = 4, u32 imm = 0x42, bool neg = false,
                      u32 rc = 0, u64 extra = 0) noexcept {
    return (u64{top16} << 48) | (u64{neg ? 1U : 0U} << 56) | (u64{rc & 0xffU} << 39) |
           (u64{imm & 0x7ffffU} << 20) | (u64{7} << 16) | (u64{ra & 0xffU} << 8) |
           u64{rd & 0xffU} | extra;
}

constexpr u64 MwImm32(u16 top16, u32 rd = 2, u32 ra = 4, u32 imm32 = 0x3f800000U,
                      u64 extra = 0) noexcept {
    return (u64{top16} << 48) | (u64{imm32} << 20) | (u64{7} << 16) | (u64{ra & 0xffU} << 8) |
           u64{rd & 0xffU} | extra;
}

constexpr Instruction Amp(u32 opcode, u32 rd, u32 ra, u32 w1, u32 w2, u32 pred = 7) noexcept {
    return Instruction{{(opcode & 0xfffU) | ((pred & 0xfU) << 12) | ((rd & 0xffU) << 16) |
                            ((ra & 0xffU) << 24),
                        w1, w2, Sched}};
}

constexpr u32 AmpCbuf(u32 bank, u32 byte_off) noexcept {
    return ((bank & 0x1fU) << 22) | ((byte_off & 0xffffU) << 6);
}

std::string TranslateMaxwellSingleBlock(std::span<const u64> insns,
                                        Shader::Stage stage = Shader::Stage::Fragment) {
    MaxwellTestEnv env{insns, stage};
    Shader::ObjectPool<Shader::IR::Inst> inst_pool;
    Shader::ObjectPool<Shader::IR::Block> block_pool;
    Shader::IR::Block* block = block_pool.Create(inst_pool);
    const u32 count = static_cast<u32>(insns.size());
    const u32 groups = count / 3U;
    const u32 rem = count % 3U;
    const u32 end_off = 0x50U + groups * 32U + (rem == 0U ? 0U : (rem + 1U) * 8U);
    Shader::Maxwell::Translate(env, block, 0x58U, end_off);
    return Shader::IR::DumpBlock(*block);
}

std::string TranslateMaxwellFullProgram(std::span<const u64> insns,
                                        Shader::Stage stage = Shader::Stage::Fragment) {
    MaxwellTestEnv env{insns, stage};
    Shader::ObjectPool<Shader::IR::Inst> inst_pool;
    Shader::ObjectPool<Shader::IR::Block> block_pool;
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, Shader::Maxwell::Location{0x58U}};
    const Shader::IR::Program program{
        Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, MakeHostInfo())};
    return Shader::IR::DumpProgram(program);
}

std::string TranslateAmpereBlockDirect(std::span<const Instruction> code,
                                       Shader::Stage stage = Shader::Stage::Compute,
                                       const LoweringOptions& options = {}) {
    AmpereTestEnv env{stage};
    Shader::ObjectPool<Shader::IR::Inst> inst_pool;
    Shader::ObjectPool<Shader::IR::Block> block_pool;
    Shader::IR::Block* block = block_pool.Create(inst_pool);
    u32 req_tex = env.TextureBoundBuffer();
    const u32 begin = Shader::Ampere::AmpereLocationBase;
    const u32 end = begin + static_cast<u32>(code.size() * sizeof(Instruction));
    TranslateBlock(env, block, code, begin, end, options, false, req_tex, nullptr, false, false);
    return Shader::IR::DumpBlock(*block);
}

std::string TranslateAmpereFullProgram(std::span<const Instruction> code,
                                       Shader::Stage stage = Shader::Stage::Compute,
                                       const LoweringOptions& options = {},
                                       std::vector<u32> c1 = {}) {
    AmpereTestEnv env{stage, std::move(c1)};
    Shader::ObjectPool<Shader::IR::Inst> inst_pool;
    Shader::ObjectPool<Shader::IR::Block> block_pool;
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    const auto analysis = AnalyzeProgram(code, options);
    REQUIRE(analysis);
    const Shader::IR::Program program{TranslateProgram(
        inst_pool, block_pool, flow_pool, env, code, options, analysis.uses_async_copy,
        &analysis.branch_targets, MakeHostInfo())};
    return Shader::IR::DumpProgram(program);
}

}

TEST_CASE("Maxwell decode and IR translation equivalence", "[nvsass][maxwell]") {
    using Shader::Maxwell::Decode;
    using Shader::Maxwell::NameOf;
    using Shader::Maxwell::Opcode;

    SECTION("Overlapping Maxwell prefix resolution") {
        CHECK(Decode(u64{0xef90U} << 48) == Opcode::LDC);
        CHECK(Decode(u64{0xef98U} << 48) == Opcode::MEMBAR);
        CHECK(Decode(u64{0xef80U} << 48) == Opcode::CCTLL);
        CHECK(Decode(u64{0xeed0U} << 48) == Opcode::LDG);
        CHECK(Decode(u64{0xeed8U} << 48) == Opcode::STG);
        CHECK(Decode(u64{0xeea0U} << 48) == Opcode::STP);
        CHECK(Decode(u64{0xeef0U} << 48) == Opcode::ATOM_cas);
        CHECK(Decode(u64{0xee00U} << 48) == Opcode::ATOMS_cas);
        CHECK(Decode(u64{0x8000U} << 48) == Opcode::IMAD32I);
        CHECK(Decode(u64{0x8400U} << 48) == Opcode::LD);
        CHECK(Decode(u64{0xa000U} << 48) == Opcode::ST);
    }

    SECTION("Maxwell instruction corpus IR") {
        const std::vector<u64> int_alu{
            Mw(0x5c10U),
            MwCbuf(0x4c10U),
            MwImm20(0x3810U, 2, 4, 0x123, true),
            MwImm32(0x1c00U, 2, 4, 0x12345678U),
            Mw(0x5cc0U),
            MwCbuf(0x4cc0U),
            MwImm20(0x38c0U),
            Mw(0x5c18U),
            MwCbuf(0x4c18U),
            MwImm20(0x3818U),
            MwImm32(0x1400U, 2, 4, 0x00000010U),
            Mw(0x5c38U),
            MwCbuf(0x4c38U),
            MwImm20(0x3838U),
            MwImm32(0x1000U, 2, 4, 0x00000007U),
            Mw(0x5a00U),
            MwCbuf(0x5200U),
            MwCbuf(0x4a00U),
            MwImm20(0x3400U),
            Mw(0x5b00U),
            MwCbuf(0x5100U),
            MwCbuf(0x4e00U),
            MwImm20(0x3600U),
            Mw(0x5bd7U, 2, 4, 6, 8, 7, u64{7U} << 48),
            MwCbuf(0x4bd7U, 2, 4, 2, 4, 8, u64{7U} << 48),
            MwImm20(0x38d7U, 2, 4, 0x42, false, 8, u64{7U} << 48),
            Mw(0x5bd8U, 2, 4, 6, 8, 7, u64{7U} << 48),
            MwCbuf(0x1800U, 2, 4, 2, 4, 8, u64{7U} << 48),
            Mw(0x5c40U),
            MwCbuf(0x4c40U),
            MwImm20(0x3840U),
            MwImm32(0x0400U, 2, 4, 0x00ff00ffU),
            Mw(0x5be0U, 2, 4, 6, 8, 7, u64{0x96U} << 28),
            MwCbuf(0x0200U, 2, 4, 2, 4, 8, u64{0x96U} << 48),
            MwImm20(0x3c00U, 2, 4, 0x55, false, 8, u64{0x96U} << 48),
            Mw(0x5c48U),
            MwCbuf(0x4c48U),
            MwImm20(0x3848U, 2, 4, 5),
            Mw(0x5c28U),
            MwCbuf(0x4c28U),
            MwImm20(0x3828U, 2, 4, 3),
            Mw(0x5bf8U),
            MwImm20(0x38f8U, 2, 4, 4),
            Mw(0x5cf8U),
            MwImm20(0x36f8U, 2, 4, 4),
            Mw(0x5c00U),
            MwCbuf(0x4c00U),
            MwImm20(0x3800U, 2, 4, 0x0804U),
            Mw(0x5bf0U),
            MwCbuf(0x53f0U),
            MwCbuf(0x4bf0U),
            MwImm20(0x38f0U),
            Mw(0x5c08U),
            MwCbuf(0x4c08U),
            MwImm20(0x3808U),
            Mw(0x5c30U),
            MwCbuf(0x4c30U),
            MwImm20(0x3830U),
            Mw(0x5ce0U),
            MwCbuf(0x4ce0U),
            MwImm20(0x38e0U),
            Mw(0x5c20U),
            MwCbuf(0x4c20U),
            MwImm20(0x3820U),
            Mw(0x5b40U),
            MwCbuf(0x5340U),
            MwCbuf(0x4b40U),
            MwImm20(0x3540U),
            Mw(0x5b50U),
            MwCbuf(0x4b50U),
            MwImm20(0x3350U),
            Mw(0x5b60U),
            MwCbuf(0x4b60U),
            MwImm20(0x3660U),
            Mw(0x5c98U, 2, 0, 6, 0, 7, u64{0xfU} << 39),
            MwCbuf(0x4c98U, 2, 0, 2, 4, 0, u64{0xfU} << 39),
            MwImm20(0x3898U, 2, 0, 0x11, false, 0, u64{0xfU} << 39),
            MwImm32(0x0100U, 2, 0, 0xdeadbeefU, u64{0xfU} << 12),
            Mw(0x5ca0U),
            MwCbuf(0x4ca0U),
            MwImm20(0x38a0U),
            Mw(0x5090U),
            Mw(0x5098U),
            Mw(0x50a0U),
            Mw(0x5088U),
            MwImm20(0x38e8U, 2, 4, 0xff),
            MwImm20(0x38f0U, 2, 4, 0xff),
        };

        const std::vector<u64> fp_alu{
            Mw(0x5c58U),
            MwCbuf(0x4c58U),
            MwImm20(0x3858U, 2, 4, 0x3f800U),
            MwImm32(0x0800U, 2, 4, 0x40000000U),
            Mw(0x5c68U),
            MwCbuf(0x4c68U),
            MwImm20(0x3868U, 2, 4, 0x3f800U),
            MwImm32(0x1e00U, 2, 4, 0x40400000U),
            Mw(0x5980U),
            MwCbuf(0x5180U),
            MwCbuf(0x4980U),
            MwImm20(0x3280U, 2, 4, 0x3f800U),
            MwImm32(0x0c00U, 2, 4, 0x3f800000U),
            Mw(0x5c60U),
            MwCbuf(0x4c60U),
            MwImm20(0x3860U, 2, 4, 0x3f800U),
            Mw(0x5ba0U),
            MwCbuf(0x53a0U),
            MwCbuf(0x4ba0U),
            MwImm20(0x36a0U, 2, 4, 0x3f800U),
            Mw(0x5800U),
            MwCbuf(0x4800U),
            MwImm20(0x3000U, 2, 4, 0x3f800U),
            Mw(0x5bb0U),
            MwCbuf(0x4bb0U),
            MwImm20(0x36b0U, 2, 4, 0x3f800U),
            Mw(0x50f8U),
            Mw(0x5080U, 2, 4, 4),
            Mw(0x5c90U),
            MwCbuf(0x4c90U),
            Mw(0x5ca8U, 2, 0, 6, 0, 7, (u64{2U} << 8) | (u64{1U} << 10)),
            MwCbuf(0x4ca8U, 2, 0, 2, 4, 0, (u64{2U} << 8) | (u64{1U} << 10)),
            Mw(0x5cb0U, 2, 0, 6, 0, 7, (u64{2U} << 8) | (u64{2U} << 10)),
            MwCbuf(0x4cb0U, 2, 0, 2, 4, 0, (u64{2U} << 8) | (u64{2U} << 10)),
            Mw(0x5cb8U, 2, 0, 6, 0, 7, (u64{2U} << 8) | (u64{2U} << 10)),
            MwCbuf(0x4cb8U, 2, 0, 2, 4, 0, (u64{2U} << 8) | (u64{2U} << 10)),
            MwImm20(0x38b8U, 2, 0, 0x10, false, 0, (u64{2U} << 8) | (u64{2U} << 10)),
            Mw(0x5c70U),
            MwCbuf(0x4c70U),
            MwImm20(0x3870U, 2, 4, 0x3ff00U),
            Mw(0x5c80U),
            MwCbuf(0x4c80U),
            MwImm20(0x3880U, 2, 4, 0x3ff00U),
            Mw(0x5b70U),
            MwCbuf(0x5370U),
            MwCbuf(0x4b70U),
            MwImm20(0x3670U, 2, 4, 0x3ff00U),
            Mw(0x5c50U),
            MwCbuf(0x4c50U),
            MwImm20(0x3850U, 2, 4, 0x3ff00U),
            Mw(0x5900U),
            MwCbuf(0x4900U),
            MwImm20(0x3200U, 2, 4, 0x3ff00U),
            Mw(0x5b80U),
            MwCbuf(0x4b80U),
            MwImm20(0x3680U, 2, 4, 0x3ff00U),
            Mw(0x5d10U),
            MwCbuf(0x4d10U),
            MwImm20(0x3910U),
            MwImm32(0x2c00U, 2, 4, 0x3c003c00U),
            Mw(0x5d20U),
            MwCbuf(0x4d20U),
            MwImm20(0x3920U),
            MwImm32(0x2a00U, 2, 4, 0x3c003c00U),
            Mw(0x5d00U),
            MwCbuf(0x6080U),
            MwCbuf(0x7080U),
            MwImm20(0x7000U),
            MwImm32(0x2800U, 2, 4, 0x3c003c00U),
            Mw(0x5d40U),
            MwCbuf(0x4d40U),
            MwImm20(0x3940U),
            Mw(0x5d50U),
            MwCbuf(0x4d50U),
            MwImm20(0x3950U),
        };

        const std::vector<u64> mem_tex_misc{
            Mw(0xeed0U, 2, 4, 0, 0, 7, u64{4U} << 48),
            Mw(0xeed8U, 2, 4, 0, 0, 7, u64{4U} << 48),
            Mw(0xef48U, 2, 4, 0, 0, 7, u64{4U} << 48),
            Mw(0xef58U, 2, 4, 0, 0, 7, u64{4U} << 48),
            Mw(0xef40U, 2, 4, 0, 0, 7, u64{4U} << 48),
            Mw(0xef50U, 2, 4, 0, 0, 7, u64{4U} << 48),
            MwCbuf(0xef90U, 2, 4, 2, 4, 0, u64{4U} << 48),
            Mw(0xed00U, 2, 4, 6, 0, 7, u64{0U} << 49),
            Mw(0xec00U, 2, 4, 6, 0, 7, u64{0U} << 49),
            Mw(0xebf8U, 2, 4, 0, 0, 7, u64{0U} << 49),
            Mw(0xefd8U, 2, 4, 0x80U),
            Mw(0xeff0U, 2, 4, 0x80U),
            Mw(0xe000U, 2, 4, 0x80U),
            Mw(0xefa0U, 2, 4, 0x80U),
            Mw(0xf0c8U, 2, 0, 0x21U),
            Mw(0xc038U, 2, 4, 6, 0, 7, (u64{0xfU} << 31) | (u64{2U} << 28) | (u64{7U} << 51)),
            Mw(0xd800U, 2, 4, 6, 0, 7, (u64{2U} << 53) | (u64{0xfU} << 49)),
            Mw(0xdc38U, 2, 4, 6, 0, 7, (u64{0xfU} << 31) | (u64{2U} << 28) | (u64{7U} << 51)),
            Mw(0xc800U, 2, 4, 6, 0, 7, (u64{0xfU} << 31) | (u64{2U} << 28) | (u64{7U} << 51)),
            Mw(0xde00U, 2, 4, 6, 0, 7, (u64{0xfU} << 31) | (u64{2U} << 28) | (u64{7U} << 51)),
            Mw(0xdf48U, 2, 4, 0, 0, 7, (u64{0xfU} << 31) | (u64{1U} << 22)),
            Mw(0xdf58U, 2, 4, 6, 0, 7, (u64{0x3U} << 31) | (u64{2U} << 28)),
            Mw(0xeb00U, 2, 4, 0, 0, 7, (u64{4U} << 20) | (u64{3U} << 33) | (u64{1U} << 51) | (u64{1U} << 52)),
            Mw(0xeb20U, 2, 4, 0, 0, 7, (u64{4U} << 20) | (u64{3U} << 33) | (u64{1U} << 51) | (u64{1U} << 52)),
            Mw(0xef98U),
            Mw(0xf0f0U),
            Mw(0x50d8U, 2, 0, 0, 7, 7),
            Mw(0xef10U, 2, 4, 6, 0, 7),
        };

        const std::vector<u64> cfg_prog{
            Mw(0x5c10U, 0, 1, 2),
            Mw(0x5b60U, 0, 0, 2),
            Mw(0xe290U, 0, 0, 0x20U, 0, 7),
            Mw(0xe240U, 0x0f, 0, 0x10U, 0, 0),
            Mw(0x5c58U, 0, 0, 1),
            Mw(0xf0f8U, 0x0f, 0, 0, 0, 7),
            Mw(0xe300U, 0x0f, 0, 0, 0, 7),
        };

        std::string combined;
        combined += "=== MAXWELL INT ===\n" + TranslateMaxwellSingleBlock(int_alu);
        combined += "=== MAXWELL FP ===\n" + TranslateMaxwellSingleBlock(fp_alu);
        combined += "=== MAXWELL MEM ===\n" + TranslateMaxwellSingleBlock(mem_tex_misc, Shader::Stage::Compute);
        combined += "=== MAXWELL CFG ===\n" + TranslateMaxwellFullProgram(cfg_prog);
        combined = NormalizeIrDump(combined);
        MaybeDumpText("maxwell_ir.txt", combined);
        const u64 hash = Fnv1a64(combined);
        INFO("Maxwell IR hash: 0x" << std::hex << hash);
        CHECK(combined.size() == 40938U);
        CHECK(hash == 0xe1729c757000096fULL);
    }
}

TEST_CASE("Ampere classification and IR translation equivalence", "[nvsass][ampere]") {
    SECTION("Exhaustive 4096 opcode classification tables") {
        u64 tier1_hash = 14695981039346656037ULL;
        u64 tier2_hash = 14695981039346656037ULL;
        u64 ifconv_hash = 14695981039346656037ULL;
        u64 uguard_hash = 14695981039346656037ULL;
        u32 tier1_count = 0;
        u32 tier2_count = 0;
        u32 uguard_supported_count = 0;
        for (u32 op = 0; op < 4096U; ++op) {
            const bool t1 = IsDirectTier1Opcode(op);
            const bool t2 = IsDirectTier2Opcode(op);
            if (t1) {
                ++tier1_count;
            }
            if (t2) {
                ++tier2_count;
            }
            tier1_hash = Fnv1aU64(t1 ? (op | 0x10000U) : op, tier1_hash);
            tier2_hash = Fnv1aU64(t2 ? (op | 0x10000U) : op, tier2_hash);

            const Instruction normal{{op | (7U << 12), 0U, 0U, Sched}};
            const Instruction mode2{{op | (7U << 12), 0U, (2U << 14), Sched}};
            const Instruction width5{{op | (7U << 12), 0U, (5U << 9), Sched}};
            const u64 ic_bits = (u64{CanIfConvertPredicated(normal)} << 0) |
                                (u64{CanIfConvertPredicated(mode2)} << 1) |
                                (u64{CanIfConvertPredicated(width5)} << 2);
            ifconv_hash = Fnv1aU64((u64{op} << 8) | ic_bits, ifconv_hash);

            const bool is_flow = op == 0x947 || op == 0x944 || op == 0x950 || op == 0x949 ||
                                 op == 0x958 || op == 0x94d || op == 0x95b || op == 0x95c;
            if (t1 || t2 || is_flow) {
                const bool ug = UsesUniformGuardPredicate(op);
                if (ug) {
                    ++uguard_supported_count;
                }
                uguard_hash = Fnv1aU64(ug ? (op | 0x10000U) : op, uguard_hash);
            }
        }
        INFO("tier1=" << tier1_count << " h=0x" << std::hex << tier1_hash
                      << " tier2=" << std::dec << tier2_count << " h=0x" << std::hex << tier2_hash
                      << " ifconv=0x" << ifconv_hash << " uguard_sup=" << std::dec
                      << uguard_supported_count << " h=0x" << std::hex << uguard_hash);
        CHECK(tier1_count == 112U);
        CHECK(tier1_hash == 0x2faf1f5f7d6eb5d1ULL);
        CHECK(tier2_count == 150U);
        CHECK(tier2_hash == 0x8b90f6a4793cf315ULL);
        CHECK(ifconv_hash == 0xe7ea3a28d20aba1eULL);
        CHECK(uguard_supported_count == 33U);
        CHECK(uguard_hash == 0x6988025f99f00f9dULL);
    }

    SECTION("Ampere instruction corpus IR") {
        const std::vector<Instruction> alu_prog{
            Amp(0x202, 2, 0, 4, 0x00000f00U),
            Amp(0x802, 3, 0, 0x12345678U, 0x00000f00U),
            Amp(0xa02, 4, 0, AmpCbuf(2, 0x10), 0x00000f00U),
            Amp(0xc02, 5, 0, 6, 0x08000f00U),
            Amp(0x882, 4, 0, 0x00000042U, 0U),
            Amp(0xc82, 5, 0, 4, 0x08000000U),
            Amp(0xb82, 6, 2, AmpCbuf(2, 0x08), (4U << 9)),
            Amp(0xab9, 6, 0, AmpCbuf(2, 0x08), (4U << 9)),
            Amp(0xabb, 7, 4, AmpCbuf(2, 0x08), (4U << 9) | 0x08000000U),
            Amp(0x919, 8, 0, 0U, (33U << 8)),
            Amp(0x9c3, 8, 0, 0U, (33U << 8)),
            Amp(0x210, 2, 4, 6, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0x810, 2, 4, 0x100U, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0xa10, 2, 4, AmpCbuf(2, 0x10), 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0xc10, 2, 4, 6, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0x290, 2, 4, 6, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0x890, 2, 4, 0x20U, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23)),
            Amp(0x211, 2, 4, 6, (2U << 11) | (7U << 17)),
            Amp(0x811, 2, 4, 0x40U, (2U << 11) | (7U << 17)),
            Amp(0xa11, 2, 4, AmpCbuf(2, 0x10), (2U << 11) | (7U << 17)),
            Amp(0xc11, 2, 4, 6, (2U << 11) | (7U << 17)),
            Amp(0x291, 2, 4, 6, (2U << 11) | (7U << 17)),
            Amp(0x891, 2, 4, 0x40U, (2U << 11) | (7U << 17)),
            Amp(0x213, 2, 0, 4, 0U),
            Amp(0xa13, 2, 0, AmpCbuf(2, 0x10), 0U),
            Amp(0xc13, 2, 0, 6, 0U),
            Amp(0x217, 2, 4, 6, (7U << 23)),
            Amp(0x817, 2, 4, 0x10U, (7U << 23)),
            Amp(0xa17, 2, 4, AmpCbuf(2, 0x10), (7U << 23)),
            Amp(0xc17, 2, 4, 6, (7U << 23)),
            Amp(0x224, 2, 4, 6, 8U | (7U << 17)),
            Amp(0x424, 2, 4, 0x10U, 6U | (7U << 17)),
            Amp(0x624, 2, 4, AmpCbuf(2, 0x10), 6U | (7U << 17)),
            Amp(0x824, 2, 4, 0x20U, 8U | (7U << 17)),
            Amp(0xa24, 2, 4, AmpCbuf(2, 0x10), 8U | (7U << 17)),
            Amp(0xc24, 2, 4, 6, 8U | (7U << 17)),
            Amp(0xe24, 2, 4, 6, 8U | (7U << 17)),
            Amp(0x2a4, 2, 4, 6, 8U | (7U << 17)),
            Amp(0x4a4, 2, 4, 0x10U, 6U | (7U << 17)),
            Amp(0x8a4, 2, 4, 0x20U, 8U | (7U << 17)),
            Amp(0x225, 2, 4, 6, 8U | (7U << 17)),
            Amp(0x825, 2, 4, 0x20U, 8U | (7U << 17)),
            Amp(0x2a5, 2, 4, 6, 8U | (7U << 17)),
            Amp(0x8a5, 2, 4, 0x20U, 8U | (7U << 17)),
            Amp(0x212, 2, 4, 6, 8U | (0x96U << 8) | (7U << 17)),
            Amp(0x812, 2, 4, 0xff00U, 8U | (0x96U << 8) | (7U << 17)),
            Amp(0xa12, 2, 4, AmpCbuf(2, 0x10), 8U | (0x96U << 8) | (7U << 17)),
            Amp(0xc12, 2, 4, 6, 8U | (0x96U << 8) | (7U << 17)),
            Amp(0x292, 2, 4, 6, 8U | (0x96U << 8) | (7U << 17)),
            Amp(0x892, 2, 4, 0xff00U, 8U | (0x96U << 8) | (7U << 17)),
            Amp(0x219, 2, 4, 6, 8U),
            Amp(0x419, 2, 4, 0x5U, 6U),
            Amp(0x819, 2, 4, 0x5U, 8U),
            Amp(0xa19, 2, 4, AmpCbuf(2, 0x10), 8U),
            Amp(0xc19, 2, 4, 6, 8U),
            Amp(0x299, 2, 4, 6, 8U),
            Amp(0x499, 2, 4, 0x5U, 6U),
            Amp(0x899, 2, 4, 0x5U, 8U),
            Amp(0x21a, 2, 4, 6, 0U),
            Amp(0x81a, 2, 4, 8U, 0U),
            Amp(0x21b, 2, 4, 6, 0U),
            Amp(0x816, 2, 4, 0x3210U, 8U),
            Amp(0x896, 2, 4, 0x3210U, 8U),
            Amp(0x300, 2, 0, 4, 0U),
            Amp(0xd00, 2, 0, 4, 0U),
            Amp(0x2bd, 2, 0, 4, 0U),
            Amp(0x309, 2, 0, 4, 0U),
            Amp(0xd09, 2, 0, 4, 0U),
            Amp(0x2bf, 2, 0, 4, 0U),
            Amp(0x301, 2, 0, 4, 0U),
            Amp(0x2be, 2, 0, 4, 0U),
            Amp(0x20c, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x80c, 0, 4, 10U, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0xa0c, 0, 4, AmpCbuf(2, 0x10), (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0xc0c, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x28c, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x88c, 0, 4, 10U, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x207, 2, 4, 6, (1U << 23)),
            Amp(0x807, 2, 4, 0x55U, (1U << 23)),
            Amp(0xa07, 2, 4, AmpCbuf(2, 0x10), (1U << 23)),
            Amp(0xc07, 2, 4, 6, (1U << 23)),
            Amp(0x287, 2, 4, 6, (1U << 23)),
            Amp(0x887, 2, 4, 0x55U, (1U << 23)),
            Amp(0x81c, 0, 0, 0U, (1U << 17) | (7U << 20) | (0x80U << 8) | (1U << 23) | (7U << 13) | (7U << 4)),
            Amp(0x89c, 0, 0, 0U, (1U << 17) | (7U << 20) | (0x80U << 8) | (1U << 23) | (7U << 13) | (7U << 4)),
            Amp(0x803, 2, 4, 0xffU, 0U),
            Amp(0x804, 0, 4, 0xffU, 0U),
            Amp(0x883, 2, 4, 0xffU, 0U),
            Amp(0x806, 2, 0, 0U, (1U << 17) | (1U << 23)),
            Amp(0x886, 2, 0, 0U, (1U << 17) | (1U << 23)),
            Amp(0x3c2, 2, 4, 0U, 0U),
            Amp(0x3c4, 2, 4, 0U, (3U << 8)),
            AmpExit,
        };

        const std::vector<Instruction> fp_prog{
            Amp(0x223, 2, 4, 6, 8U),
            Amp(0x423, 2, 4, 0x3f800000U, 6U),
            Amp(0x623, 2, 4, AmpCbuf(2, 0x10), 6U),
            Amp(0x823, 2, 4, 0x3f800000U, 8U),
            Amp(0xa23, 2, 4, AmpCbuf(2, 0x10), 8U),
            Amp(0xc23, 2, 4, 6, 8U),
            Amp(0xe23, 2, 4, 6, 8U),
            Amp(0x220, 2, 4, 6, 0U),
            Amp(0x820, 2, 4, 0x40000000U, 0U),
            Amp(0xa20, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0xc20, 2, 4, 6, 0U),
            Amp(0x221, 2, 4, 6, 0U),
            Amp(0x421, 2, 4, 0x3f800000U, 0U),
            Amp(0x621, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0x821, 2, 4, 0x3f800000U, 0U),
            Amp(0xa21, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0xe21, 2, 4, 6, 0U),
            Amp(0x209, 2, 4, 6, (7U << 23)),
            Amp(0x809, 2, 4, 0x3f800000U, (7U << 23)),
            Amp(0xa09, 2, 4, AmpCbuf(2, 0x10), (7U << 23)),
            Amp(0xc09, 2, 4, 6, (7U << 23)),
            Amp(0x308, 2, 0, 4, (4U << 10)),
            Amp(0xb08, 2, 0, AmpCbuf(2, 0x10), (4U << 10)),
            Amp(0xd08, 2, 0, 4, (4U << 10)),
            Amp(0x208, 2, 4, 6, (1U << 23)),
            Amp(0x808, 2, 4, 0x3f800000U, (1U << 23)),
            Amp(0xa08, 2, 4, AmpCbuf(2, 0x10), (1U << 23)),
            Amp(0x20a, 2, 4, 6, (1U << 12) | (7U << 23)),
            Amp(0x80a, 2, 4, 0x3f800000U, (1U << 12) | (7U << 23)),
            Amp(0xa0a, 2, 4, AmpCbuf(2, 0x10), (1U << 12) | (7U << 23)),
            Amp(0xc0a, 2, 4, 6, (1U << 12) | (7U << 23)),
            Amp(0x20b, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x80b, 0, 4, 0x3f800000U, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0xa0b, 0, 4, AmpCbuf(2, 0x10), (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0xc0b, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x304, 2, 0, 4, (2U << 11) | (1U << 16)),
            Amp(0x310, 2, 0, 4, (3U << 11) | (2U << 16)),
            Amp(0x228, 2, 4, 6, 0U),
            Amp(0xa28, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0x229, 2, 4, 0, 6U),
            Amp(0x629, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0x22b, 2, 4, 6, 8U),
            Amp(0x62b, 2, 4, AmpCbuf(2, 0x10), 6U),
            Amp(0xa2b, 2, 4, AmpCbuf(2, 0x10), 8U),
            Amp(0x23e, 2, 4, 6, 0U),
            Amp(0xa3e, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0xc3e, 2, 4, 6, 0U),
            Amp(0x232, 2, 4, 6, 0U),
            Amp(0x832, 2, 4, 0x3c003c00U, 0U),
            Amp(0xa32, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0x230, 2, 4, 0, 6U),
            Amp(0x430, 2, 4, 0x3c003c00U, 0U),
            Amp(0x630, 2, 4, AmpCbuf(2, 0x10), 0U),
            Amp(0x231, 2, 4, 6, 8U),
            Amp(0x431, 2, 4, 0x3c003c00U, 6U),
            Amp(0x631, 2, 4, AmpCbuf(2, 0x10), 6U),
            Amp(0x831, 2, 4, 0x3c003c00U, 8U),
            Amp(0xa31, 2, 4, AmpCbuf(2, 0x10), 8U),
            Amp(0x233, 2, 4, 0, 6U | (1U << 12)),
            Amp(0x433, 2, 4, 0x3c003c00U, (1U << 12)),
            Amp(0x633, 2, 4, AmpCbuf(2, 0x10), (1U << 12)),
            Amp(0x234, 0, 4, 0, 6U | (1U << 12) | (1U << 17) | (2U << 20)),
            Amp(0x434, 0, 4, 0x3c003c00U, (1U << 12) | (1U << 17) | (2U << 20)),
            Amp(0x634, 0, 4, AmpCbuf(2, 0x10), (1U << 12) | (1U << 17) | (2U << 20)),
            Amp(0x240, 2, 4, 6, (7U << 23)),
            Amp(0x840, 2, 4, 0x3c003c00U, (7U << 23)),
            Amp(0x822, 2, 4, 6, 0U),
            Amp(0x311, 2, 0, 4, (2U << 11) | (3U << 16)),
            Amp(0x312, 2, 0, 4, (3U << 11) | (2U << 16)),
            Amp(0x305, 2, 0, 4, (2U << 11) | (2U << 16)),
            Amp(0xb05, 2, 0, AmpCbuf(2, 0x10), (2U << 11) | (2U << 16)),
            Amp(0xd05, 2, 0, 4, (2U << 11) | (2U << 16)),
            Amp(0x307, 2, 0, 4, (2U << 11) | (2U << 16)),
            Amp(0xb07, 2, 0, AmpCbuf(2, 0x10), (2U << 11) | (2U << 16)),
            Amp(0x306, 2, 0, 4, (2U << 11) | (2U << 16)),
            Amp(0xd06, 2, 0, 4, (2U << 11) | (2U << 16)),
            Amp(0x906, 2, 0, 0x1234U, (2U << 11) | (2U << 16)),
            Amp(0x245, 2, 4, 6, (2U << 16)),
            Amp(0x845, 2, 4, 0x10U, (2U << 16)),
            Amp(0xa45, 2, 4, AmpCbuf(2, 0x10), (2U << 16)),
            Amp(0xc45, 2, 4, 6, (2U << 16)),
            AmpExit,
        };

        const std::vector<Instruction> mem_tex_warp_prog{
            Amp(0x381, 2, 4, 0U, (4U << 9) | (1U << 8)),
            Amp(0x981, 2, 4, 0U, (4U << 9) | (1U << 8)),
            Amp(0x386, 0, 4, 6U, (4U << 9) | (1U << 8)),
            Amp(0x986, 0, 4, 6U, (4U << 9) | (1U << 8)),
            Amp(0x388, 2, 4, 0U, (4U << 9)),
            Amp(0x984, 2, 4, 0U, (4U << 9)),
            Amp(0x988, 0, 4, 6U, (4U << 9)),
            Amp(0x387, 2, 4, 0U, (4U << 9)),
            Amp(0x983, 2, 4, 0U, (4U << 9)),
            Amp(0x987, 0, 4, 6U, (4U << 9)),
            Amp(0x91a, 0, 0, 0U, 0U),
            Amp(0x992, 0, 0, 0U, 0U),
            Amp(0x9ab, 0, 0, 0U, 0U),
            Amp(0x9af, 0, 0, 0U, 0U),
            Amp(0xb1d, 0, 0, 0U, 0U),
            Amp(0xb60, 2, 4, (2U << 22) | (4U << 6) | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0xf60, 2, 4, (4U << 8) | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0x361, 2, 4, 6U | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0xb66, 2, 4, (2U << 22) | (4U << 6) | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0x367, 2, 4, 6U | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0xb69, 2, 4, (2U << 22) | (4U << 6) | (1U << 29), (0x3U << 8) | (255U)),
            Amp(0x36a, 2, 4, 6U | (1U << 29), (0x3U << 8) | (255U)),
            Amp(0xb6c, 2, 4, (2U << 22) | (4U << 6) | (1U << 29), (0xfU << 8) | (255U)),
            Amp(0xb6f, 2, 4, (2U << 22) | (4U << 6), (0xfU << 8) | (255U)),
            Amp(0x370, 2, 4, 6U, (0xfU << 8) | (255U)),
            Amp(0xb97, 2, 4, (2U << 22) | (4U << 6) | (1U << 29), (0xfU << 8)),
            Amp(0xb9b, 0, 4, (2U << 22) | (4U << 6) | (1U << 29), 6U | (0xfU << 8)),
            Amp(0x99c, 0, 4, 6U | (1U << 29), 8U | (0xfU << 8)),
            Amp(0x589, 2, 4, 6U | (0x1fU << 8), (7U << 17)),
            Amp(0x989, 2, 4, (1U << 21) | (0x1fU << 8), 6U | (7U << 17)),
            Amp(0xf89, 2, 4, (1U << 21) | (0x1fU << 8), (7U << 17)),
            Amp(0x3a1, 2, 4, 0U, (1U << 17)),
            AmpExit,
        };

        const std::vector<Instruction> cfg_pred_prog{
            Amp(0x20c, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x210, 2, 4, 6, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23), 1),
            Amp(0x28c, 0, 4, 6, (1U << 12) | (7U << 23) | (1U << 17) | (7U << 20)),
            Amp(0x290, 2, 4, 6, 8U | (7U << 17) | (7U << 20) | (15U << 13) | (15U << 23), 1),
            Amp(0x947, 0, 0, 0x20U, (7U << 23), 1),
            Amp(0x802, 2, 0, 1U, 0x00000f00U),
            Amp(0x947, 0, 0, 0x10U, (7U << 23), 7),
            Amp(0x802, 2, 0, 2U, 0x00000f00U),
            AmpNop,
            AmpExit,
        };

        std::string combined;
        combined += "=== AMPERE ALU ===\n" + TranslateAmpereBlockDirect(alu_prog);
        combined += "=== AMPERE FP ===\n" + TranslateAmpereBlockDirect(fp_prog);
        combined += "=== AMPERE MEM_TEX_WARP ===\n" + TranslateAmpereBlockDirect(mem_tex_warp_prog);
        combined += "=== AMPERE CFG_PRED ===\n" + TranslateAmpereFullProgram(cfg_pred_prog);
        combined = NormalizeIrDump(combined);
        MaybeDumpText("ampere_ir.txt", combined);
        const u64 hash = Fnv1a64(combined);
        INFO("Ampere IR hash: 0x" << std::hex << hash);
        CHECK(combined.size() == 73923U);
        CHECK(hash == 0xa935f7c36391d111ULL);
    }
}
