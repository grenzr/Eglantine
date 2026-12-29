// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "common/common_types.h"

namespace HardwareWarning {

inline constexpr u64 RecommendedSystemMemoryGiB = 16;
inline constexpr u64 RecommendedVideoMemoryGiB = 8;

struct HardwareInfo {
    u64 system_memory{};
    u64 video_memory{};
    bool video_memory_known{};
    bool integrated_graphics{};
    bool software_rendering{};
    std::string gpu_name;
};

struct Result {
    bool low_system_memory{};
    bool low_video_memory{};
    bool integrated_graphics{};
    bool software_rendering{};

    [[nodiscard]] bool Triggered() const {
        return low_system_memory || low_video_memory || integrated_graphics || software_rendering;
    }
};

[[nodiscard]] u64 RoundedGiB(u64 bytes);
[[nodiscard]] Result Evaluate(const HardwareInfo& hardware);

}
