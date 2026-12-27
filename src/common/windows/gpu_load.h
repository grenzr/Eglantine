// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>

#include "common/common_types.h"

namespace Common::Windows {

enum class GpuEngine : u32 {
    Graphics,
    Compute,
    Copy,
    Video,
    Count,
};

inline constexpr size_t GPU_ENGINES = static_cast<size_t>(GpuEngine::Count);

struct GpuEngineTime {
    GpuEngine engine{};
    u64 process_ns{};
    u64 system_ns{};
};

struct GpuLoad {
    struct Share {
        u64 process_ns{};
        u64 other_ns{};
    };

    u64 elapsed_ns{};
    std::array<Share, GPU_ENGINES> engines{};
    u32 clock_mhz{};
    u32 max_clock_mhz{};

    [[nodiscard]] double ProcessPercent(GpuEngine engine) const noexcept;
    [[nodiscard]] double OtherPercent(GpuEngine engine) const noexcept;
    void Add(const GpuLoad& load) noexcept;
};

[[nodiscard]] GpuLoad BusiestGpuEngines(std::span<const GpuEngineTime> before,
                                        std::span<const GpuEngineTime> after, u64 elapsed_ns);

class GpuLoadSampler {
public:
    GpuLoadSampler();
    ~GpuLoadSampler();
    GpuLoadSampler(const GpuLoadSampler&) = delete;
    GpuLoadSampler& operator=(const GpuLoadSampler&) = delete;

    [[nodiscard]] std::optional<GpuLoad> Sample();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
