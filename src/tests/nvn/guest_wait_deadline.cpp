// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "common/host_compile_clock.h"
#include "core/hle/nvn/hle_runtime.h"

using namespace std::chrono_literals;
using Common::GuestWaitDeadline;
using Common::HostCompileClock;

TEST_CASE("A guest wait limit grows by the time the replay compiles shaders", "[nvn]") {
    HostCompileClock clock;
    GuestWaitDeadline deadline{clock, 4s};
    REQUIRE(deadline.Extension() == 0ns);
    {
        const HostCompileClock::Scope compiling{clock};
        std::this_thread::sleep_for(20ms);
        REQUIRE(deadline.Extension() >= 20ms);
        std::this_thread::sleep_for(5ms);
    }
    REQUIRE(deadline.Extension() >= 5ms);
    REQUIRE(deadline.Extension() == 0ns);
}

TEST_CASE("Short guest waits and polls keep their limit", "[nvn]") {
    HostCompileClock clock;
    GuestWaitDeadline poll{clock, 1ms};
    GuestWaitDeadline infinite{clock, -1ns};
    const HostCompileClock::Scope compiling{clock};
    std::this_thread::sleep_for(5ms);
    REQUIRE(poll.Extension() == 0ns);
    REQUIRE(infinite.Extension() == 0ns);
}

TEST_CASE("Compile time from before a guest wait does not extend it", "[nvn]") {
    HostCompileClock clock;
    {
        const HostCompileClock::Scope compiling{clock};
        std::this_thread::sleep_for(5ms);
    }
    GuestWaitDeadline deadline{clock, 4s};
    REQUIRE(deadline.Extension() == 0ns);
}

TEST_CASE("A fence that arrives after a long shader compile is not a timeout", "[nvn]") {
    Core::NvnHle::Hle::Runtime runtime;
    std::atomic<bool> done{};
    const auto wait = [&] {
        return runtime.WaitUntil(nullptr, [&] { return done.load(); }, 1s,
                                 std::source_location::current());
    };
    std::jthread replay{[&] {
        {
            const HostCompileClock::Scope compiling{Common::g_replay_compile_clock};
            std::this_thread::sleep_for(1300ms);
        }
        done = true;
    }};
    REQUIRE(wait());
    replay.join();

    done = false;
    REQUIRE_FALSE(wait());
}
