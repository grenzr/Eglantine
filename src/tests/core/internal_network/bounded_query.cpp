// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/thread.h"
#include "core/internal_network/bounded_query.h"

using namespace std::chrono_literals;

namespace {

struct SlowSource {
    std::atomic<int> calls{};
    std::atomic<int> value{1};
    std::atomic<bool> empty{};
    std::atomic<bool> hold{};
    Common::Event entered;
    Common::Event release;

    std::vector<int> Query() {
        ++calls;
        if (hold) {
            entered.Set();
            release.Wait();
        }
        return empty ? std::vector<int>{} : std::vector<int>{value.load()};
    }
};

}

TEST_CASE("Bounded query: a slow query gives the last answer, then the new one", "[core][network]") {
    auto source = std::make_shared<SlowSource>();
    Network::BoundedQuery<std::vector<int>> query{[source] { return source->Query(); }};
    REQUIRE(query.Get(10s) == std::vector{1});

    source->value = 2;
    source->hold = true;
    auto late = std::async(std::launch::async, [&] { return query.Get(20ms); });
    REQUIRE(source->entered.WaitFor(10s));
    const bool returned = late.wait_for(10s) == std::future_status::ready;
    const int calls = source->calls;
    const auto again = returned ? query.Get(1ms) : std::vector<int>{};
    const int calls_after = source->calls;
    source->hold = false;
    source->release.Set();
    REQUIRE(returned);
    REQUIRE(late.get() == std::vector{1});
    REQUIRE(again == std::vector{1});
    REQUIRE(calls == 2);
    REQUIRE(calls_after == 2);

    std::vector<int> fresh;
    for (int i = 0; i < 100 && fresh != std::vector{2}; ++i) {
        fresh = query.Get(100ms);
    }
    REQUIRE(fresh == std::vector{2});
}

TEST_CASE("Bounded query: without an answer to give, the query is waited for", "[core][network]") {
    for (const bool had_empty_answer : {false, true}) {
        auto source = std::make_shared<SlowSource>();
        Network::BoundedQuery<std::vector<int>> query{[source] { return source->Query(); }};
        if (had_empty_answer) {
            source->empty = true;
            REQUIRE(query.Get(1ms).empty());
            source->empty = false;
        }
        source->hold = true;
        auto first = std::async(std::launch::async, [&] { return query.Get(1ms); });
        const bool entered = source->entered.WaitFor(10s);
        const bool waited = first.wait_for(100ms) == std::future_status::timeout;
        source->hold = false;
        source->release.Set();
        REQUIRE(entered);
        REQUIRE(waited);
        REQUIRE(first.get() == std::vector{1});
    }
}

TEST_CASE("Bounded query: a prefetch does not wait and is shared", "[core][network]") {
    auto source = std::make_shared<SlowSource>();
    source->hold = true;
    Network::BoundedQuery<std::vector<int>> query{[source] { return source->Query(); }};
    query.Prefetch();
    query.Prefetch();
    const bool entered = source->entered.WaitFor(10s);
    source->hold = false;
    source->release.Set();
    REQUIRE(entered);
    REQUIRE(query.Get(1ms) == std::vector{1});
    REQUIRE(source->calls <= 2);
}
