// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <limits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/device_memory_manager.h"

namespace {
using Core::MergeColdHintRanges;
using Interval = std::pair<DAddr, DAddr>;
constexpr DAddr Limit = DAddr{1} << 36;

std::vector<Interval> Merge(std::vector<std::pair<DAddr, u64>> ranges, DAddr limit = Limit) {
    return MergeColdHintRanges(ranges, limit);
}
}

TEST_CASE("Cold hint ranges with empty input merge to nothing", "[memory_manager][cold_hint]") {
    CHECK(Merge({}).empty());
}

TEST_CASE("Cold hint ranges drop zero size and out of range entries", "[memory_manager][cold_hint]") {
    const auto merged = Merge({
        {0, 0},
        {0x1000, 0},
        {Limit, 0x1000},
        {Limit + 0x1000, 0x2000},
    });
    CHECK(merged.empty());
}

TEST_CASE("Cold hint ranges sort and merge overlaps and adjacent entries",
          "[memory_manager][cold_hint]") {
    const auto merged = Merge({
        {0x5000, 0x1000},
        {0x1000, 0x3000},
        {0x2000, 0x1000},
        {0x4000, 0x1000},
        {0x9000, 0x500},
        {0x1000, 0x4000},
    });
    const std::vector<Interval> expected{
        {0x1000, 0x6000},
        {0x9000, 0x9500},
    };
    CHECK(merged == expected);
}

TEST_CASE("Cold hint ranges clamp overflowing and over limit entries",
          "[memory_manager][cold_hint]") {
    const auto max = std::numeric_limits<DAddr>::max();
    const auto merged = Merge({
        {0x100, 0x400},
        {0x2000, max},
        {0x3000, 0x1000},
    }, 0x3000);
    const std::vector<Interval> expected{
        {0x100, 0x500},
        {0x2000, 0x3000},
    };
    CHECK(merged == expected);

    const auto clamped = Merge({
        {0x1000, max},
        {0x4ff0, 0x20},
    }, 0x5000);
    const std::vector<Interval> expected_clamped{{0x1000, 0x5000}};
    CHECK(clamped == expected_clamped);
}
