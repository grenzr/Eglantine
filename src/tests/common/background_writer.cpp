// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/background_writer.h"
#include "common/common_types.h"

using namespace std::chrono_literals;

TEST_CASE("Background writer keeps every line in order", "[common]") {
    std::string out;
    {
        Common::BackgroundWriter writer{[&](std::string_view text, u64) { out.append(text); }};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&writer, t] {
                for (int i = 0; i < 500; ++i) {
                    writer.Append(std::to_string(t) + ' ' + std::to_string(i) + '\n');
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    int next[4]{};
    std::size_t at = 0;
    while (at < out.size()) {
        const std::size_t end = out.find('\n', at);
        REQUIRE(end != std::string::npos);
        const int t = out[at] - '0';
        REQUIRE(std::stoi(out.substr(at + 2, end - at - 2)) == next[t]);
        ++next[t];
        at = end + 1;
    }
    for (const int count : next) {
        CHECK(count == 500);
    }
}

TEST_CASE("Background writer does not hold callers while the disk is stuck", "[common]") {
    std::atomic_bool entered{false};
    std::string out;
    Common::BackgroundWriter writer{[&](std::string_view text, u64) {
        if (!entered.exchange(true)) {
            entered.notify_all();
            std::this_thread::sleep_for(1s);
        }
        out.append(text);
    }};
    writer.Append("first\n");
    entered.wait(false);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) {
        writer.Append("next\n");
    }
    CHECK_FALSE(writer.Drain(5ms));
    CHECK(std::chrono::steady_clock::now() - start < 500ms);
    REQUIRE(writer.Drain(30s));
    CHECK(out.size() == 6 + 100 * 5);
    CHECK(out.starts_with("first\nnext\n"));
}

TEST_CASE("Background writer reports dropped lines where they were lost", "[common]") {
    std::atomic_bool stuck{true};
    std::atomic_bool entered{false};
    std::string out;
    Common::BackgroundWriter writer{[&](std::string_view text, u64 dropped) {
                                        entered = true;
                                        entered.notify_all();
                                        stuck.wait(true);
                                        out.append(text);
                                        if (dropped != 0) {
                                            out += "lost " + std::to_string(dropped) + '\n';
                                        }
                                    },
                                    8};
    CHECK(writer.Append("first\n"));
    entered.wait(false);
    CHECK(writer.Append("second\n"));
    CHECK_FALSE(writer.Append("third\n"));
    CHECK_FALSE(writer.Append("4"));
    stuck = false;
    stuck.notify_all();
    REQUIRE(writer.Drain(30s));
    CHECK(writer.Append("fifth\n"));
    writer.Finish();
    CHECK(out == "first\nsecond\nlost 2\nfifth\n");
}

TEST_CASE("Background writer writes a line without being asked to flush", "[common]") {
    std::atomic_bool written{false};
    Common::BackgroundWriter writer{[&](std::string_view, u64) {
        written = true;
        written.notify_all();
    }};
    writer.Append("error\n");
    written.wait(false);
    CHECK(written);
}

TEST_CASE("Background writer finishes waiting lines and then writes directly", "[common]") {
    std::string out;
    std::thread::id last;
    Common::BackgroundWriter writer{[&](std::string_view text, u64) {
        std::this_thread::sleep_for(20ms);
        out.append(text);
        last = std::this_thread::get_id();
    }};
    for (int i = 0; i < 10; ++i) {
        writer.Append(std::to_string(i));
    }
    writer.Finish();
    CHECK(out == "0123456789");
    CHECK(last != std::this_thread::get_id());
    CHECK(writer.Append("late"));
    CHECK(out == "0123456789late");
    CHECK(last == std::this_thread::get_id());
    CHECK(writer.Drain(0ms));
    writer.Finish();
}
