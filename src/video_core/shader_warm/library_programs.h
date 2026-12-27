// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <functional>
#include <stop_token>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "common/common_types.h"
#include "video_core/shader_warm/shader_archives.h"

namespace VideoCommon::ShaderWarm {

constexpr size_t MaxLibraryProgramBytes = 24 * 1024;
constexpr size_t LateLibraryComputeBytes = 128 * 1024;
constexpr size_t MaxLibraryComputeBytes = 512 * 1024;
constexpr size_t MaxLibraryArchiveBytes = 32 * 1024 * 1024;

struct LibraryProgram {
    std::vector<u8> control;
    std::vector<u8> code;
};

struct LibraryPrograms {
    std::vector<LibraryProgram> compute;
};

using LibraryProgramSource = std::function<LibraryPrograms(std::stop_token)>;

[[nodiscard]] constexpr bool IsLargeLibraryProgram(size_t code_bytes) {
    return code_bytes > MaxLibraryProgramBytes;
}

[[nodiscard]] bool IsLibraryArchive(std::string_view path);

class LibraryProgramSet {
public:
    explicit LibraryProgramSet(size_t max_compute_bytes_ = MaxLibraryComputeBytes)
        : max_compute_bytes{max_compute_bytes_} {}

    bool Add(const ShaderRecord& record);

    [[nodiscard]] size_t ComputeCount() const {
        return programs.compute.size();
    }
    [[nodiscard]] size_t Bytes() const {
        return bytes;
    }

    [[nodiscard]] LibraryPrograms TakeInOrder();

private:
    bool AddCompute(const ShaderRecord& record);

    size_t max_compute_bytes;
    std::unordered_set<u64> seen;
    LibraryPrograms programs;
    size_t bytes{};
};

}
