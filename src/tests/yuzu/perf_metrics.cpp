// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "yuzu/render/perf_metrics.h"

TEST_CASE("Performance overlay: GPU use is busy time over the last second", "[yuzu][overlay]") {
    PerfBusyWindow window;
    CHECK_FALSE(window.Add(10.0, 5'000'000'000));
    CHECK(window.Add(10.5, 5'100'000'000) == Catch::Approx(20.0));
    CHECK(window.Add(11.0, 5'200'000'000) == Catch::Approx(20.0));
    CHECK(window.Add(11.5, 5'650'000'000) == Catch::Approx(55.0));
    CHECK(window.Add(12.0, 5'650'000'000) == Catch::Approx(45.0));
    CHECK_FALSE(window.Add(12.5, 5'650'000'000));
    CHECK_FALSE(window.Add(13.0, 1'000));
    CHECK(window.Add(13.5, 900'000'000) == Catch::Approx(100.0));
}

TEST_CASE("Performance overlay: the driver figure is split by program", "[yuzu][overlay]") {
    const std::array<PerfProcessShare, 6> samples{
        {{7, 20}, {9, 40}, {7, 10}, {9, 20}, {11, 5}, {7, 30}}};
    const auto share = SplitProcessShares(samples, 7);
    REQUIRE(share.own);
    CHECK(*share.own == Catch::Approx(20.0));
    CHECK(share.others == Catch::Approx(35.0));
    CHECK_FALSE(SplitProcessShares(samples, 8).own);
    CHECK(SplitProcessShares({}, 7).others == 0.0);
}

TEST_CASE("Performance overlay: a missing sample is not repeated for ever", "[yuzu][overlay]") {
    PerfHeldValue<PerfGpuLoad> held;
    const PerfGpuLoad load{.percent = 40.0, .source = PerfGpuSource::SystemCounter};
    CHECK_FALSE(held.Update(0.0, {}, false).percent);
    CHECK(held.Update(1.0, load, true).percent == 40.0);
    CHECK(held.Update(1.5, {}, false).percent == 40.0);
    CHECK_FALSE(held.Update(2.25, {}, false).percent);
}

TEST_CASE("Performance overlay: the last frame always counts", "[yuzu][overlay]") {
    CHECK(PerfFrameTail({}, 1000.0).empty());
    CHECK(PerfFrameTail({16.0, 1500.0}, 1000.0) == std::vector{1500.0});
    CHECK(PerfFrameRate({}, 1000.0) == 0.0);
    CHECK(PerfFrameRate({20.0, 20.0, 20.0}, 1000.0) == Catch::Approx(50.0));
    CHECK(PerfFrameRate({16.0, 2000.0}, 1000.0) == Catch::Approx(0.5));
    CHECK(PerfFrameRate({1800.0, 50.0, 50.0}, 1000.0) == Catch::Approx(2.5));
    CHECK(PerfFrameTail({900.0, 500.0, 400.0}, 1000.0) == std::vector{500.0, 400.0});
}

TEST_CASE("Performance overlay: the limit does not name the GPU without proof",
          "[yuzu][overlay]") {
    const auto limit = [](double ms, double fps, bool thread, PerfGpuLoad gpu) {
        return FindPerfLimit(
            {.median_ms = ms, .fps = fps, .thread_saturated = thread, .gpu = gpu});
    };
    const PerfGpuLoad bound{.percent = 98.0, .source = PerfGpuSource::SystemCounter};
    const PerfGpuLoad light{.percent = 15.0, .source = PerfGpuSource::Timestamps};
    const PerfGpuLoad full{.percent = 97.0, .source = PerfGpuSource::Timestamps};
    const PerfGpuLoad shared{
        .percent = 97.0, .source = PerfGpuSource::Timestamps, .shared = true};
    const PerfGpuLoad device{.percent = 97.0, .source = PerfGpuSource::Device};
    CHECK(limit(33.3, 30.0, false, bound) == PerfLimit::SteadyCap);
    CHECK(limit(16.7, 60.0, false, light) == PerfLimit::SteadyCap);
    CHECK(limit(21.0, 47.0, false, bound) == PerfLimit::Waiting);
    CHECK(limit(21.0, 47.0, true, bound) == PerfLimit::Thread);
    CHECK(limit(21.0, 47.0, false, full) == PerfLimit::Gpu);
    CHECK(limit(21.0, 47.0, false, shared) == PerfLimit::SharedGpu);
    CHECK(limit(33.3, 30.0, false, device) == PerfLimit::SharedGpu);
    CHECK(limit(0.0, 0.0, false, {}) == PerfLimit::Waiting);
}
