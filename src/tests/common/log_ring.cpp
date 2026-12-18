// SPDX-FileCopyrightText: Copyright 2027 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>
#include "common/exception_boundary.h"

TEST_CASE("The log ring drops a failed format without losing the previous line", "[common]") {
    std::mutex mutex;
    std::atomic<std::size_t> capacity{1};
    std::deque<Common::Log::RingLine> lines;
    u64 sequence = 1;

    Common::Log::TryAppendRingLine(mutex, capacity, lines, sequence, "original\n", {});
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().text == "original");

    Common::Log::TryAppendRingLine(mutex, capacity, lines, sequence, "{", {});
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().text == "original");
    CHECK(sequence == 2);
}
