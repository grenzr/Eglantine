// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "common/frame_stats.h"
#include "common/scope_exit.h"
#include "common/switches.h"
#include "common/thread_cpu_clock.h"

#ifdef _WIN32
#include "common/windows/gpu_load.h"
#endif

using Common::FrameStats::Cause;
using Common::FrameStats::SlowFrameTracker;

TEST_CASE("Frame stats: a slow frame is one over 1.4 times the recent median",
          "[common][frame-stats]") {
    SlowFrameTracker tracker;
    u64 now = 10'000'000;
    CHECK_FALSE(tracker.Note(700'000, now));
    for (u32 i = 0; i < 64; ++i) {
        now += 16'667;
        CHECK_FALSE(tracker.Note(16'667, now));
    }
    CHECK_FALSE(tracker.Note(23'000, now += 23'000));
    const auto slow = tracker.Note(24'000, now += 24'000);
    REQUIRE(slow);
    CHECK(slow->median_us == 16'667);
    CHECK(slow->unlogged == 0);
}

TEST_CASE("Frame stats: short frames are never slow", "[common][frame-stats]") {
    SlowFrameTracker tracker;
    u64 now = 0;
    for (u32 i = 0; i < 64; ++i) {
        CHECK_FALSE(tracker.Note(4'000, now += 4'000));
    }
    CHECK_FALSE(tracker.Note(7'900, now += 7'900));
    CHECK(tracker.Note(8'100, now += 8'100));
}

TEST_CASE("Frame stats: slow frames past the line limit are counted", "[common][frame-stats]") {
    SlowFrameTracker tracker;
    u64 now = 0;
    for (u32 i = 0; i < 128; ++i) {
        CHECK_FALSE(tracker.Note(16'667, now += 16'667));
    }
    u32 logged = 0;
    for (u32 i = 0; i < 20; ++i) {
        logged += tracker.Note(30'000, now += 30'000).has_value();
    }
    CHECK(logged == 6);
    now += 1'000'000;
    const auto next = tracker.Note(30'000, now);
    REQUIRE(next);
    CHECK(next->unlogged == 14);
}

TEST_CASE("Frame stats: compiles, file reads and memory allocations are always counted",
          "[common][frame-stats]") {
    using Common::FrameStats::AlwaysCounted;
    using Common::FrameStats::CauseNames;
    const auto name = [](Cause cause) {
        return std::string_view{CauseNames[static_cast<size_t>(cause)]};
    };
    CHECK(AlwaysCounted(Cause::JitCompile));
    CHECK(AlwaysCounted(Cause::JitWait));
    CHECK(AlwaysCounted(Cause::FileRead));
    CHECK(AlwaysCounted(Cause::VramAllocate));
    CHECK(AlwaysCounted(Cause::VramFree));
    CHECK(name(Cause::JitCompile) == "jit_compile");
    CHECK(name(Cause::FileRead) == "file_read");
    CHECK(name(Cause::VramFree) == "vram_free");
    CHECK(name(Cause::GuestIdle0) == "guest_idle0");
    CHECK(name(Cause::GuestIdle5) == "guest_idle5");
}

TEST_CASE("Frame stats: idle time is split at each sample and counted once",
          "[common][frame-stats]") {
    Common::FrameStats::IdleClock idle;
    CHECK(idle.Sample(100) == 0);
    CHECK(idle.End(100) == 0);
    idle.Begin(1'000);
    CHECK(idle.Sample(1'400) == 400);
    CHECK(idle.Sample(1'500) == 100);
    CHECK(idle.Sample(1'450) == 0);
    CHECK(idle.End(1'700) == 200);
    CHECK(idle.Sample(2'000) == 0);
}

TEST_CASE("Frame stats: guest core idle time reaches the core's cause", "[common][frame-stats]") {
    const auto total = [](size_t core) {
        return Common::FrameStats::Detail::g_stall_ns[static_cast<size_t>(Cause::GuestIdle0) + core]
            .load();
    };
    const u64 before = total(5);
    const u64 other = total(4);
    {
        const Common::FrameStats::GuestIdleScope idle{5};
        const Common::FrameStats::GuestIdleScope ignored{Common::FrameStats::GuestCores};
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    CHECK(total(5) - before >= 4'000'000);
    CHECK(total(4) == other);
    CHECK(std::string_view{Common::FrameStats::CauseNames[static_cast<size_t>(Cause::GuestIdle5)]} ==
          "guest_idle5");
}

TEST_CASE("Frame stats: CPU time is the running share of the elapsed time",
          "[common][frame-stats]") {
    using Common::CpuNanoseconds;
    using Common::ThreadClock;
    const ThreadClock begin{.cpu = 1'000, .reference = 10'000};
    CHECK(CpuNanoseconds(begin, {.cpu = 1'500, .reference = 12'000}, 8'000) == 2'000);
    CHECK(CpuNanoseconds(begin, {.cpu = 4'000, .reference = 12'000}, 8'000) == 8'000);
    CHECK(CpuNanoseconds(begin, begin, 8'000) == 0);
}

TEST_CASE("Frame stats: overlapping GPU work counts once", "[common][frame-stats]") {
    Common::FrameStats::BusyClock clock;
    CHECK(clock.Add(100, 200) == 100);
    CHECK(clock.Add(150, 250) == 50);
    CHECK(clock.Add(160, 240) == 0);
    CHECK(clock.Add(300, 310) == 10);
    CHECK(clock.Add(400, 390) == 0);
}

TEST_CASE("Frame stats: GPU work reported out of order still counts", "[common][frame-stats]") {
    Common::FrameStats::BusyClock clock;
    CHECK(clock.Add(900, 1'000) == 100);
    CHECK(clock.Add(100, 400) == 300);
    CHECK(clock.Add(300, 500) == 100);
    CHECK(clock.Add(600, 950) == 300);
    CHECK(clock.Add(500, 600) == 100);
    CHECK(clock.Add(100, 1'000) == 0);
    CHECK(clock.Add(50, 1'100) == 150);
}

TEST_CASE("Frame stats: the GPU busy clock forgets old work without counting it twice",
          "[common][frame-stats]") {
    Common::FrameStats::BusyClock clock;
    constexpr u64 Spans = Common::FrameStats::BusyClock::MaxIntervals + 100;
    u64 total = 0;
    for (u64 i = 0; i < Spans; ++i) {
        total += clock.Add(i * 100, i * 100 + 40);
    }
    CHECK(total == Spans * 40);
    CHECK(clock.Add(0, 40) == 0);
    CHECK(clock.Add((Spans - 1) * 100, (Spans - 1) * 100 + 40) == 0);
}

#ifdef _WIN32
TEST_CASE("Frame stats: GPU use is split between this program and the others",
          "[common][frame-stats]") {
    using Common::Windows::BusiestGpuEngines;
    using Common::Windows::GpuEngine;
    using Common::Windows::GpuEngineTime;
    const std::array<GpuEngineTime, 4> before{{{GpuEngine::Graphics, 100, 1'000},
                                               {GpuEngine::Copy, 0, 0},
                                               {GpuEngine::Copy, 10, 10},
                                               {GpuEngine::Video, 50, 50}}};
    const std::array<GpuEngineTime, 4> after{{{GpuEngine::Graphics, 300, 1'700},
                                              {GpuEngine::Copy, 0, 400},
                                              {GpuEngine::Copy, 110, 110},
                                              {GpuEngine::Video, 40, 40}}};
    auto load = BusiestGpuEngines(before, after, 1'000);
    CHECK(load.ProcessPercent(GpuEngine::Graphics) == 20.0);
    CHECK(load.OtherPercent(GpuEngine::Graphics) == 50.0);
    CHECK(load.ProcessPercent(GpuEngine::Copy) == 0.0);
    CHECK(load.OtherPercent(GpuEngine::Copy) == 40.0);
    CHECK(load.ProcessPercent(GpuEngine::Compute) == 0.0);
    CHECK(load.OtherPercent(GpuEngine::Video) == 0.0);
    load.Add(BusiestGpuEngines(after, after, 1'000));
    CHECK(load.ProcessPercent(GpuEngine::Graphics) == 10.0);
    CHECK(BusiestGpuEngines(before, after, 0).OtherPercent(GpuEngine::Graphics) == 0.0);
}

TEST_CASE("Frame stats: the GPU load can be sampled without a renderer",
          "[common][frame-stats]") {
    Common::Windows::GpuLoadSampler sampler;
    CHECK_FALSE(sampler.Sample());
    if (const auto load = sampler.Sample()) {
        CHECK(load->ProcessPercent(Common::Windows::GpuEngine::Graphics) <= 100.0);
    }
}
#endif

TEST_CASE("Frame stats: times go to the CSV in microseconds and counts unchanged",
          "[common][frame-stats]") {
    using Common::FrameStats::Counter;
    CHECK(Common::FrameStats::CounterForCsv(Counter::Draws, 3'000) == 3'000);
    CHECK(Common::FrameStats::CounterForCsv(Counter::GpuBusy, 15'500'000) == 15'500);
}

TEST_CASE("Frame stats: the switch turns them on after static initialisation",
          "[common][frame-stats]") {
    using namespace std::chrono_literals;
    static constexpr std::string_view name{"EDEN_NX2_FRAME_STATS"};
    const char* const current = Common::Switch::Find(name);
    const std::optional<std::string> previous =
        current != nullptr ? std::optional<std::string>{current} : std::nullopt;
    SCOPE_EXIT {
        Common::Switch::Set(name, previous);
    };
    const auto total = [](Cause cause) {
        return Common::FrameStats::Detail::g_stall_ns[static_cast<size_t>(cause)].load();
    };
    const auto timed = [&total](Cause cause, std::string_view at_end) {
        const u64 before = total(cause);
        const auto begin = std::chrono::steady_clock::now();
        {
            Common::FrameStats::Scope scope{cause};
            std::this_thread::sleep_for(20ms);
            Common::Switch::Set(name, at_end);
        }
        const auto elapsed = std::chrono::steady_clock::now() - begin;
        const u64 counted = total(cause) - before;
        CHECK(counted >= 15'000'000);
        CHECK(std::chrono::nanoseconds{counted} <= elapsed + 5ms);
    };

    Common::Switch::Set(name, "0");
    CHECK_FALSE(Common::FrameStats::Enabled());
    const u64 off = total(Cause::DrawPipeline);
    {
        Common::FrameStats::Scope scope{Cause::DrawPipeline};
        std::this_thread::sleep_for(1ms);
    }
    CHECK(total(Cause::DrawPipeline) == off);
    timed(Cause::PoolBacking, "1");

    CHECK(Common::FrameStats::Enabled());
    timed(Cause::DrawPipeline, "1");
    timed(Cause::PoolBacking, "0");
    CHECK_FALSE(Common::FrameStats::Enabled());
}

TEST_CASE("Frame stats: coarse causes are counted without the environment variable",
          "[common][frame-stats]") {
    const auto total = [](Cause cause) {
        return Common::FrameStats::Detail::g_stall_ns[static_cast<size_t>(cause)].load();
    };
    const u64 before = total(Cause::PoolBacking);
    Common::FrameStats::AddStall(Cause::PoolBacking, 5'000);
    CHECK(total(Cause::PoolBacking) == before + 5'000);
    for (const Cause cause : {Cause::UploadBind, Cause::UploadBuffers, Cause::UploadFill,
                              Cause::UploadGpuWait, Cause::UploadJoin}) {
        const u64 upload = total(cause);
        Common::FrameStats::AddStall(cause, 7'000);
        CHECK(total(cause) == upload + 7'000);
        CHECK(std::string_view{Common::FrameStats::CauseNames[static_cast<size_t>(cause)]}
                  .starts_with("upload_"));
    }
    if (!Common::FrameStats::Enabled()) {
        const u64 per_draw = total(Cause::DrawPipeline);
        Common::FrameStats::AddStall(Cause::DrawPipeline, 5'000);
        CHECK(total(Cause::DrawPipeline) == per_draw);
    }
}
