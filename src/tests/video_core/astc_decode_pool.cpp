// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/vk_astc_decode_pool.h"

namespace {

using namespace VideoCore::AstcDecodePool;

TEST_CASE("AstcDecodePool: size classes round small dimensions to powers of two and large to 512",
          "[astc_decode_pool]") {
    CHECK(SizeClass(1) == 4);
    CHECK(SizeClass(4) == 4);
    CHECK(SizeClass(5) == 8);
    CHECK(SizeClass(512) == 512);
    CHECK(SizeClass(513) == 1024);
    CHECK(SizeClass(1025) == 1536);
    CHECK(SizeClass(1365) == 1536);
}

TEST_CASE("AstcDecodePool: capacity mips are added only while one layer fits the decode budget",
          "[astc_decode_pool]") {
    CHECK(CapacityLevels(128, 64) == 8);
    CHECK(DecodeChainBytes(64, 64, 2) == 20480);
    CHECK(DecodeChainBytes(64, 64, 8) == 21848);
    CHECK(DecodeLevels(128, 64, 4) == 8);
    CHECK(DecodeLevels(128, 64, 8) == 8);

    CHECK(DecodeChainBytes(8192, 4096, 1) == MaxDecodeBytes);
    CHECK(CapacityLevels(8192, 4096) == 14);
    CHECK(DecodeLevels(8192, 4096, 1) == 1);
    CHECK(DecodeChainBytes(4096, 4096, CapacityLevels(4096, 4096)) <= MaxDecodeBytes);
    CHECK(DecodeLevels(4096, 4096, 1) == CapacityLevels(4096, 4096));
}

TEST_CASE("AstcDecodePool: layer batches keep each decode image within the budget",
          "[astc_decode_pool]") {
    CHECK(BatchLayers(0, 3) == 3);
    CHECK(BatchLayers(u64{32} << 20, 4) == 4);
    CHECK(BatchLayers(u64{32} << 20, 5) == 4);
    CHECK(BatchLayers(u64{8192} * 4096 * 4, 2) == 1);
    CHECK(BatchLayers(MaxDecodeBytes + 1, 3) == 1);
}

TEST_CASE("AstcDecodePool: capacity lookup accepts fitting images and prefers the smaller one",
          "[astc_decode_pool]") {
    const ScratchCapacity small{64, 64, 7, 1};
    const ScratchCapacity medium{128, 64, 8, 1};
    const ScratchCapacity wide{256, 64, 9, 1};
    REQUIRE(Fits(medium, 128, 64, 8, 1));
    REQUIRE_FALSE(Fits(medium, 128, 64, 8, 2));
    REQUIRE_FALSE(Fits(medium, 128, 64, 9, 1));
    REQUIRE_FALSE(Fits(medium, 256, 64, 8, 1));
    REQUIRE(Fits(wide, 128, 64, 8, 1));

    REQUIRE(Smaller(small, medium));
    REQUIRE_FALSE(Smaller(medium, small));
    REQUIRE(Smaller(medium, wide));

    const ScratchCapacity same_bytes_narrow{64, 64, 7, 4};
    const ScratchCapacity same_bytes_wide{128, 64, 7, 2};
    REQUIRE(ScratchBytes(same_bytes_narrow) == ScratchBytes(same_bytes_wide));
    REQUIRE(Smaller(same_bytes_narrow, same_bytes_wide));
}

}
