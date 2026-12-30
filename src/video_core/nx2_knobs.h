// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdlib>

#include "common/common_types.h"
#include "common/settings.h"
#include "common/switches.h"

namespace VideoCommon::Nx2Knob {

enum : u8 {
    InlineDefer = 3,
    FlushDraws32 = 5,
    FlushDraws512 = 6,
    BackWait = 9,
    HostImport = 10,
    NanSafeMinMax = 11,
    FreshBuffers = 12,
    TerrainTrace = 13,
    SkipMkwMovieUpload = 14,
    StrictFpContraction = 15,
};

[[nodiscard]] inline bool Live(bool start_value, u8 knob) {
    return start_value !=
           ((Settings::values.debug_knobs.GetValue() & (1U << (knob & 0xF))) != 0);
}

inline bool g_nan_safe_min_max_start{};
inline const Common::Switch::Latch g_nan_safe_min_max_start_latch{[] {
    g_nan_safe_min_max_start = [] {
        const char* const value = Common::Switch::Get("EDEN_NX2_NAN_SAFE_MIN_MAX");
        return value == nullptr || value[0] != '0';
    }();
}};

[[nodiscard]] inline bool NanSafeMinMaxOn() {
    return Live(g_nan_safe_min_max_start, NanSafeMinMax);
}

[[nodiscard]] inline bool FreshBuffersOn() {
    return Live(false, FreshBuffers);
}

[[nodiscard]] inline bool StrictFpContractionOn() {
    return Live(false, StrictFpContraction);
}

}
