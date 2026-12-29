// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "core/late_frame_watch.h"

using Core::LateFrame;
using Core::LateFrameSample;
using Step = Core::LateFrame::Step;

namespace {

constexpr u64 Ms = 1'000'000;

LateFrameSample Sample(u64 now_ms, u64 cpu_ms, std::optional<u32> svc = {}) {
    LateFrameSample sample;
    sample.now_ns = now_ms * Ms;
    sample.cores[0] = {Common::ThreadClock{cpu_ms, now_ms}, 82, 44, svc, false};
    sample.cores[1].clock = Common::ThreadClock{0, now_ms};
    return sample;
}

}

TEST_CASE("Late frames: frames in time are never sampled", "[core][late-frame]") {
    LateFrame frame;
    CHECK(frame.Next(0, 0, 5'000 * Ms) == Step::Wait);
    for (u64 i = 1; i < 100; ++i) {
        CHECK(frame.Next(i, i * 50 * Ms, i * 50 * Ms + 99 * Ms) == Step::Wait);
    }
}

TEST_CASE("Late frames: one line tells the CPU time and threads of each core",
          "[core][late-frame]") {
    LateFrame frame;
    CHECK(frame.Next(7, 1'000 * Ms, 1'050 * Ms) == Step::Wait);
    REQUIRE(frame.Next(7, 1'000 * Ms, 1'100 * Ms) == Step::Sample);
    frame.Add(Sample(1'100, 40));
    REQUIRE(frame.Next(7, 1'000 * Ms, 1'150 * Ms) == Step::Sample);
    frame.Add(Sample(1'150, 50, 0x21));
    REQUIRE(frame.Next(7, 1'000 * Ms, 1'200 * Ms) == Step::Sample);
    frame.Add(Sample(1'200, 65, 0x21));
    REQUIRE(frame.Next(8, 1'210 * Ms, 1'250 * Ms) == Step::Report);
    const auto text = frame.Take();
    CHECK(text.starts_with("no present for 200 ms after present 7, 3 samples over 100 ms; "
                           "core 0: cpu 25 ms thread 82 priority 44 in svc 0x21 x2 "
                           "thread 82 priority 44 x1; core 1: cpu 0 ms idle x3;"));
    CHECK(frame.Next(8, 1'210 * Ms, 1'300 * Ms) == Step::Wait);
    CHECK(frame.Next(8, 1'210 * Ms, 1'310 * Ms) == Step::Sample);
}

TEST_CASE("Late frames: a game that stops presenting is reported once", "[core][late-frame]") {
    LateFrame frame;
    u64 now = 1'100;
    for (u32 i = 0; i < LateFrame::MaxSamples; ++i, now += 50) {
        REQUIRE(frame.Next(3, 1'000 * Ms, now * Ms) == Step::Sample);
        frame.Add(Sample(now, i));
    }
    CHECK(frame.Next(3, 1'000 * Ms, now * Ms) == Step::Report);
    CHECK(frame.Next(3, 1'000 * Ms, (now + 60'000) * Ms) == Step::Wait);
    CHECK(frame.Next(4, (now + 60'000) * Ms, (now + 60'010) * Ms) == Step::Wait);
    CHECK(frame.Next(4, (now + 60'000) * Ms, (now + 60'100) * Ms) == Step::Sample);
}
