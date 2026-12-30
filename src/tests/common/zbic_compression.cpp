// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "common/zbic_compression.h"

namespace {
// Adapted from https://github.com/scarletnx/xspe/blob/a2f2d9dea36876a240544fb5bf7c6d0b84d39d4d/tests/os/horizon/zbic.lisp
constexpr std::array<u8, 32> Frame{
    0x5A, 0x42, 0x49, 0x43, 0x20, 0x08, 0xBD, 0x00, 0x00, 0x20, 0x41, 0x42, 0x43, 0x44, 0x01, 0xA8,
    0x84, 0xE4, 0xAB, 0x7F, 0x76, 0x83, 0xE2, 0xC3, 0xCF, 0x83, 0xE1, 0xF7, 0xCF, 0xFC, 0xFF, 0x03};
}

TEST_CASE("ZBIC frame decompresses", "[common]") {
    std::array<u8, 8> output{};
    REQUIRE(Common::Compression::DecompressDataZBIC(output, Frame) == 8);
    REQUIRE(std::ranges::equal(output, std::string_view{"ABCDDDDD"}));
}

TEST_CASE("ZBIC rejects bad input", "[common]") {
    std::array<u8, 4> output{};
    REQUIRE(Common::Compression::DecompressDataZBIC(output, Frame) < 0);
    REQUIRE(Common::Compression::DecompressDataZBIC(output, std::span{Frame}.first(12)) < 0);
}
