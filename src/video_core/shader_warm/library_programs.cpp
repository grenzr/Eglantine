// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

#include "common/cityhash.h"
#include "video_core/nvn/shader/nvn_program_map.h"
#include "video_core/shader_warm/library_programs.h"
#include "video_core/upscaler.h"

namespace VideoCommon::ShaderWarm {
namespace {

constexpr size_t INSTRUCTION_BYTES = 0x38;
constexpr size_t CODE_BYTES = 0x44;

u32 ControlWord(std::span<const u8> control, size_t offset) {
    u32 value{};
    std::memcpy(&value, control.data() + offset, sizeof(value));
    return value;
}

bool IsCompleteRecord(const ShaderRecord& record, size_t control_bytes, size_t max_code_bytes) {
    const auto& [stage, code, control] = record;
    if (code.empty() || code.size() > max_code_bytes || control.size() < control_bytes) {
        return false;
    }
    const u32 instruction_bytes = ControlWord(control, INSTRUCTION_BYTES);
    return ControlWord(control, CODE_BYTES) == code.size() && instruction_bytes != 0 &&
           instruction_bytes <= code.size();
}

u64 HashRecord(std::span<const u8> control, std::span<const u8> code) {
    const u64 control_hash = Common::CityHash64WithSeed(
        reinterpret_cast<const char*>(control.data()), control.size(), 0);
    return Common::CityHash64WithSeed(reinterpret_cast<const char*>(code.data()), code.size(),
                                      control_hash);
}

LibraryProgram CopyRecord(const ShaderRecord& record) {
    return {{record.control.begin(), record.control.end()},
            {record.code.begin(), record.code.end()}};
}

size_t ProgramBytes(const LibraryProgram& program) {
    return program.control.size() + program.code.size();
}

}

bool IsLibraryArchive(std::string_view path) {
    if (ClassifyGameFile(path) != GameFileKind::ShaderArchive) {
        return false;
    }
    std::string lower{path};
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return !lower.starts_with("effect/") && !lower.ends_with(".bfsha") &&
           !lower.ends_with(".bfsha.zs") && !lower.ends_with(".bfsha.zst");
}

bool LibraryProgramSet::Add(const ShaderRecord& record) {
    return record.stage == ProgramStage::Compute && AddCompute(record);
}

bool LibraryProgramSet::AddCompute(const ShaderRecord& record) {
    if (!IsCompleteRecord(record, Nvn::ComputeControlBytes, max_compute_bytes) ||
        VideoCore::Upscaler::CodeUsesTensorMath(
            record.code.first(ControlWord(record.control, INSTRUCTION_BYTES))) ||
        !seen.insert(HashRecord(record.control, record.code)).second) {
        return false;
    }
    programs.compute.push_back(CopyRecord(record));
    bytes += ProgramBytes(programs.compute.back());
    return true;
}

LibraryPrograms LibraryProgramSet::TakeInOrder() {
    std::ranges::stable_sort(programs.compute, std::ranges::greater{},
                             [](const LibraryProgram& program) {
                                 const size_t size = program.code.size();
                                 const u32 group = !IsLargeLibraryProgram(size)       ? 0
                                                   : size > LateLibraryComputeBytes ? 1
                                                                                    : 2;
                                 return std::pair{group, size};
                             });
    seen.clear();
    bytes = 0;
    return std::exchange(programs, {});
}

}
