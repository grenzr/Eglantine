// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "common/loading_signal.h"

using Common::Loading::Detector;
using namespace std::chrono_literals;

namespace {
struct Player {
    Detector detector;
    Detector::Clock::time_point now{};
    u64 total{};
    u64 dispatches{};

    bool Show(u64 work, u32 frames, std::chrono::milliseconds interval = 16ms,
              u64 dispatches_per_frame = 0) {
        bool changed = false;
        for (u32 i = 0; i < frames; ++i) {
            now += interval;
            total += work;
            dispatches += dispatches_per_frame;
            changed |= detector.Note(total, dispatches, now);
        }
        return changed;
    }
};
}

TEST_CASE("Loading signal: frames with little work count as loading after half a second",
          "[common][loading]") {
    Player player;
    CHECK_FALSE(player.Show(10, 20));
    CHECK_FALSE(player.detector.Loading());
    CHECK(player.Show(10, 20));
    CHECK(player.detector.Loading());
}

TEST_CASE("Loading signal: a few simple frames in a scene do not count as loading",
          "[common][loading]") {
    Player player;
    player.Show(500, 60);
    CHECK_FALSE(player.Show(0, 10));
    player.Show(500, 1);
    CHECK_FALSE(player.Show(0, 25));
    CHECK_FALSE(player.detector.Loading());
}

TEST_CASE("Loading signal: loading lasts through the first slow frames of a scene",
          "[common][loading]") {
    Player player;
    player.Show(10, 60);
    REQUIRE(player.detector.Loading());
    CHECK_FALSE(player.Show(500, Detector::BUSY_FRAMES - 1, 400ms));
    CHECK(player.detector.Loading());
    CHECK(player.Show(500, 1));
    CHECK_FALSE(player.detector.Loading());
}

TEST_CASE("Loading signal: a work count that starts again is not a busy frame",
          "[common][loading]") {
    Player player;
    player.Show(500, 60);
    player.total = 0;
    player.Show(0, 1);
    CHECK(player.detector.FrameDraws() == 0);
}

TEST_CASE("Loading signal: a film converted with compute does not count as loading",
          "[common][loading]") {
    Player player;
    CHECK_FALSE(player.Show(4, 600, 16ms, 3));
    CHECK_FALSE(player.detector.Loading());
}

TEST_CASE("Loading signal: a title screen has light frames until the first full frame",
          "[common][loading]") {
    Player player;
    player.Show(107, Detector::LIGHT_FRAMES - 1, 16ms, 14);
    CHECK_FALSE(player.detector.Light());
    player.Show(107, 1, 16ms, 14);
    CHECK(player.detector.Light());
    CHECK_FALSE(player.detector.Loading());
    player.Show(2000, 1, 16ms, 14);
    CHECK_FALSE(player.detector.Light());
    player.Show(107, 600, 16ms, Detector::LIGHT_FRAME_DISPATCHES + 1);
    CHECK_FALSE(player.detector.Light());
}

TEST_CASE("Loading signal: the GPU load is the busy share of the last half second",
          "[common][loading]") {
    using Common::Loading::LoadMeter;
    LoadMeter meter;
    LoadMeter::Clock::time_point now{};
    u64 busy = 5'000'000;
    const auto play = [&](u64 busy_ns_per_frame) {
        for (u32 frame = 0; frame < 120; ++frame) {
            now += 10ms;
            busy += busy_ns_per_frame;
            meter.Note(busy, now);
        }
    };
    CHECK(meter.Share() == 0.0f);
    play(8'000'000);
    CHECK(meter.Share() > 0.75f);
    CHECK(meter.Share() < 0.85f);
    play(2'000'000);
    CHECK(meter.Share() < 0.25f);
}
