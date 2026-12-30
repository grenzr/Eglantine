// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "common/core_pinning.h"

TEST_CASE("CPU list parser accepts sysfs lists and rejects malformed ones", "[core_pinning]") {
    CHECK(Common::ParseCpuList("0-3,8,10-11") ==
          std::vector<u32>{0, 1, 2, 3, 8, 10, 11});
    CHECK(Common::ParseCpuList("8-11\n") == std::vector<u32>{8, 9, 10, 11});
    CHECK(Common::ParseCpuList("").empty());
    CHECK(Common::ParseCpuList("3-1").empty());
    CHECK(Common::ParseCpuList("0-5000").empty());
    CHECK(Common::ParseCpuList("0,,1").empty());
    CHECK(Common::ParseCpuList("x").empty());
}

TEST_CASE("GPU thread planning places front and back on separate physical cores",
          "[core_pinning]") {
    std::vector<Common::LogicalProcessor> hybrid;
    const std::array<u32, 4> p_cores{0, 4, 8, 12};
    for (u32 i = 0; i < 4; ++i) {
        hybrid.push_back({i * 2, p_cores[i], 1, 0});
        hybrid.push_back({i * 2 + 1, p_cores[i], 1, 0});
    }
    for (u32 i = 0; i < 4; ++i) {
        hybrid.push_back({8 + i, 20 + i, 0, 0});
    }
    const Common::GpuThreadPinning plan = Common::PlanGpuThreadPinning(hybrid);
    CHECK(plan.performance_cores == 4);
    CHECK(plan.front == std::vector<u32>{2, 3});
    CHECK(plan.back == std::vector<u32>{4, 5});
    CHECK(plan.render == plan.guest);
    for (const u32 cpu : {0U, 1U, 6U, 7U, 8U, 9U, 10U, 11U}) {
        CHECK(std::ranges::find(plan.guest, cpu) != plan.guest.end());
    }
    for (const u32 cpu : plan.front) {
        CHECK(std::ranges::find(plan.back, cpu) == plan.back.end());
        CHECK(std::ranges::find(plan.guest, cpu) == plan.guest.end());
    }
    for (const u32 cpu : plan.back) {
        CHECK(std::ranges::find(plan.guest, cpu) == plan.guest.end());
    }
}

TEST_CASE("GPU thread planning reserves render core only on eight-core hosts", "[core_pinning]") {
    std::vector<Common::LogicalProcessor> eight;
    for (u32 core = 0; core < 8; ++core) {
        eight.push_back({core * 2, core, 1, 0});
        eight.push_back({core * 2 + 1, core, 1, 0});
    }
    const Common::GpuThreadPinning dedicated = Common::PlanGpuThreadPinning(eight);
    CHECK(dedicated.render_core_dedicated);
    CHECK(dedicated.front == std::vector<u32>{2, 3});
    CHECK(dedicated.back == std::vector<u32>{4, 5});
    CHECK(dedicated.render == std::vector<u32>{6, 7});
    CHECK(std::ranges::find(dedicated.guest, 6U) == dedicated.guest.end());
    CHECK(std::ranges::find(dedicated.guest, 8U) != dedicated.guest.end());

    std::vector<Common::LogicalProcessor> six = eight;
    six.resize(12);
    const Common::GpuThreadPinning shared = Common::PlanGpuThreadPinning(six);
    CHECK_FALSE(shared.render_core_dedicated);
    CHECK(shared.front == std::vector<u32>{2, 3});
    CHECK(shared.back == std::vector<u32>{4, 5});
    CHECK(shared.render == shared.guest);
}

TEST_CASE("GPU thread planning falls back without enough distinct cores", "[core_pinning]") {
    CHECK(Common::PlanGpuThreadPinning({}).front.empty());
    std::vector<Common::LogicalProcessor> two;
    two.push_back({0, 0, 1, 0});
    two.push_back({1, 0, 1, 0});
    two.push_back({2, 1, 1, 0});
    two.push_back({3, 1, 1, 0});
    const Common::GpuThreadPinning small = Common::PlanGpuThreadPinning(two);
    CHECK(small.front.empty());
    CHECK(small.back.empty());
    std::vector<Common::LogicalProcessor> four_smt;
    for (u32 i = 0; i < 4; ++i) {
        four_smt.push_back({i * 2, i, 1, 0});
        four_smt.push_back({i * 2 + 1, i, 1, 0});
    }
    const Common::GpuThreadPinning fallback = Common::PlanGpuThreadPinning(four_smt);
    CHECK(fallback.front.empty());
    CHECK(fallback.back.empty());
}
