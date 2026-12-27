// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "common/thread_worker.h"

#ifdef _WIN32
#include <windows.h>
#endif

TEST_CASE("ThreadWorker: destruction drops the queued backlog", "[common]") {
    constexpr int NumWorkers = 4;
    std::atomic<int> started{};
    std::atomic<bool> release{};
    auto workers = std::make_unique<Common::ThreadWorker>(NumWorkers, "TestWorker");
    for (int i = 0; i < NumWorkers; ++i) {
        workers->QueueWork([&started, &release, i] {
            ++started;
            while (!release) {
                std::this_thread::yield();
            }
            if (i == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds{100});
            }
        });
    }
    while (started != NumWorkers) {
        std::this_thread::yield();
    }
    for (int i = 0; i < 64; ++i) {
        workers->QueueWork([&started] {
            ++started;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        });
    }
    std::jthread releaser{[&release] {
        std::this_thread::sleep_for(std::chrono::milliseconds{50});
        release = true;
    }};
    workers.reset();
    REQUIRE(started == NumWorkers);
}

TEST_CASE("ThreadWorker: WaitForRequests finishes the queue", "[common]") {
    std::atomic<int> done{};
    Common::ThreadWorker workers{3, "TestWorker"};
    for (int i = 0; i < 100; ++i) {
        workers.QueueWork([&done] { ++done; });
    }
    workers.WaitForRequests();
    REQUIRE(done == 100);
}

#ifdef _WIN32
TEST_CASE("RaisableThread: a raise never lowers a thread and restore undoes it", "[common]") {
    std::jthread{[] {
        Common::SetCurrentThreadPriority(Common::ThreadPriority::Low);
        Common::RaisableThread low;
        low.Raise(Common::ThreadPriority::Normal);
        CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_NORMAL);
        {
            Common::RaisableThread nested;
            nested.Raise();
            CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL);
            nested.Restore();
        }
        CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_NORMAL);
        low.Restore();
        CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_BELOW_NORMAL);

        Common::SetCurrentThreadPriority(Common::ThreadPriority::High);
        Common::RaisableThread high;
        high.Raise(Common::ThreadPriority::Normal);
        CHECK(GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL);
    }}.join();
}
#endif
