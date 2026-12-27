// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>

namespace FileSys {

constexpr std::size_t MinimumReadPart = 256U << 10;
constexpr std::size_t MaximumReadPart = 8U << 20;

constexpr std::size_t NextReadPart(std::size_t part, std::chrono::microseconds elapsed) {
    if (elapsed < std::chrono::milliseconds{2}) {
        return (std::min)(part * 2, MaximumReadPart);
    }
    if (elapsed > std::chrono::milliseconds{8}) {
        return (std::max)(part / 2, MinimumReadPart);
    }
    return part;
}

}
