// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <span>
#include <vector>

#include "common/common_types.h"

namespace Vulkan::Nvn {

struct FaultRange {
    const char* kind{};
    u64 serial{};
    u64 guest{};
    u64 device{};
    u64 size{};
    bool destroyed{};
    u64 last_use_seq{};
    u64 destroyed_in_seq{};
};

struct FaultMatch {
    std::vector<const FaultRange*> hits;
    const FaultRange* below{};
    const FaultRange* above{};
};

[[nodiscard]] inline FaultMatch FindFaultRanges(std::span<const FaultRange> ranges, u64 address,
                                                u64 precision) {
    precision = (std::max)(precision, u64{1});
    const u64 first = address & ~(precision - 1);
    const u64 last = first + (precision - 1);
    FaultMatch match;
    for (const FaultRange& range : ranges) {
        if (range.device == 0 || range.size == 0) {
            continue;
        }
        const u64 end = range.device + range.size;
        if (range.device <= last && end > first) {
            match.hits.push_back(&range);
        } else if (end <= first) {
            if (!match.below || end > match.below->device + match.below->size) {
                match.below = &range;
            }
        } else if (!match.above || range.device < match.above->device) {
            match.above = &range;
        }
    }
    return match;
}

}
