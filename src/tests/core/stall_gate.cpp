// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <atomic>
#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "core/arm/stall_gate.h"

using Core::StallGate;

TEST_CASE("Stall gate: help is only accepted while a core compiles", "[core][dynarmic]") {
    StallGate gate;
    CHECK_FALSE(gate.BeginHelp());
    gate.Close();
    gate.Close();
    CHECK(gate.IsClosed());
    CHECK(gate.Open());
    CHECK(gate.IsClosed());
    CHECK(gate.Open());
    CHECK_FALSE(gate.IsClosed());
    CHECK_FALSE(gate.BeginHelp());
}

TEST_CASE("Stall gate: a stuck helper holds the compiling core for a bounded time",
          "[core][dynarmic]") {
    StallGate gate;
    gate.Close();
    REQUIRE(gate.BeginHelp());
    const u64 late_before = Core::g_stall_gate_stats.late_opens;
    const auto start = std::chrono::steady_clock::now();
    CHECK_FALSE(gate.Open());
    CHECK(std::chrono::steady_clock::now() - start >= StallGate::LongestHelperWait);
    CHECK_FALSE(gate.IsClosed());
    CHECK(Core::g_stall_gate_stats.late_opens == late_before + 1);
    gate.EndHelp();
    gate.Close();
    CHECK(gate.Open());
    CHECK(Core::g_stall_gate_stats.late_opens == late_before + 1);
}

TEST_CASE("Stall gate: no core leaves the gate while another core still helps",
          "[core][dynarmic]") {
    StallGate gate;
    std::atomic<u32> helping{};
    std::atomic<u32> overlaps{};
    std::atomic<u32> helped{};
    std::atomic<bool> stop{};
    std::array<std::thread, 3> helpers;
    for (auto& helper : helpers) {
        helper = std::thread{[&] {
            while (!stop) {
                if (gate.BeginHelp()) {
                    ++helping;
                    ++helped;
                    --helping;
                    gate.EndHelp();
                    while (gate.IsClosed() && !stop) {
                        std::this_thread::yield();
                    }
                }
            }
        }};
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    for (u32 i = 0;
         (i < 20'000 || helped == 0) && std::chrono::steady_clock::now() < deadline; ++i) {
        gate.Close();
        if (gate.Open()) {
            overlaps += helping != 0;
        }
    }
    stop = true;
    for (auto& helper : helpers) {
        helper.join();
    }
    CHECK(helped != 0);
    CHECK(overlaps == 0);
}

TEST_CASE("Stall gate: help that begins just before a late opening ends cleanly",
          "[core][dynarmic]") {
    StallGate gate;
    std::atomic<u32> joined{};
    std::atomic<bool> stop{};
    std::thread helper{[&] {
        while (!stop) {
            if (gate.BeginHelp()) {
                ++joined;
                gate.EndHelp();
            }
        }
    }};
    u32 late = 0;
    u32 rounds = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while ((rounds < 200 || joined == 0) && std::chrono::steady_clock::now() < deadline) {
        gate.Close();
        const bool began = gate.BeginHelp();
        late += !gate.Open();
        const bool closed = gate.IsClosed();
        const bool began_again = gate.BeginHelp();
        gate.EndHelp();
        ++rounds;
        if (!began || closed || began_again) {
            break;
        }
    }
    stop = true;
    helper.join();
    CHECK(rounds >= 200);
    CHECK(late == rounds);
    CHECK(joined != 0);
    CHECK_FALSE(gate.IsClosed());
    gate.Close();
    CHECK(gate.Open());
}
