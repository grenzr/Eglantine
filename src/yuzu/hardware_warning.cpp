// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/hardware_warning.h"

namespace HardwareWarning {

namespace {

constexpr u64 GiB = u64{1} << 30;

}

u64 RoundedGiB(u64 bytes) {
    return (bytes + GiB / 2) / GiB;
}

Result Evaluate(const HardwareInfo& hardware) {
    Result result;
    result.low_system_memory = hardware.system_memory != 0 &&
                               RoundedGiB(hardware.system_memory) < RecommendedSystemMemoryGiB;
    result.low_video_memory = hardware.video_memory_known && hardware.video_memory != 0 &&
                              RoundedGiB(hardware.video_memory) < RecommendedVideoMemoryGiB;
    result.integrated_graphics = hardware.integrated_graphics;
    result.software_rendering = hardware.software_rendering;
    return result;
}

}
