// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/common_types.h"

namespace Common {

struct MemoryInfo {
    u64 TotalPhysicalMemory{};
    u64 AvailablePhysicalMemory{};
    u64 TotalSwapMemory{};
    u64 CommitUsedMemory{};
    u64 CommitLimitMemory{};
};

[[nodiscard]] const MemoryInfo& GetMemInfo();

}
