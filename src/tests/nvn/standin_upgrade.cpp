// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/renderer_vulkan/nvn/nvn_standin_upgrade.h"

namespace {

using Vulkan::Nvn::BcChunk;
using Vulkan::Nvn::SplitBcUpgrade;
using Vulkan::Nvn::StandinUpgradePolicy;
using Vulkan::Nvn::StandinUpgrades;

constexpr u64 MIB = u64{1} << 20;

}

TEST_CASE("NVN BC7 upgrades: chunks cover every texel of every layer once",
          "[nvn][standin-upgrade]") {
    struct Case {
        u32 width, height, layers, tile_width, tile_height, max_texels;
    };
    for (const Case& c : {Case{2048, 2048, 1, 32, 1024, 64 << 10},
                          Case{1024, 1024, 6, 16, 512, 256 << 10},
                          Case{1000, 700, 2, 24, 768, 64 << 10}, Case{64, 48, 9, 32, 128, 8192},
                          Case{7, 3, 1, 32, 32, 16}, Case{4096, 64, 1, 32, 64, 1}}) {
        INFO(c.width << "x" << c.height << "x" << c.layers << " chunk " << c.max_texels);
        std::vector<u8> seen(size_t{c.width} * c.height * c.layers);
        for (const BcChunk& chunk : SplitBcUpgrade(3, c.layers, c.width, c.height, c.tile_width,
                                                   c.tile_height, c.max_texels)) {
            REQUIRE(chunk.level == 3);
            REQUIRE(chunk.x % c.tile_width == 0);
            REQUIRE(chunk.y % c.tile_height == 0);
            REQUIRE(chunk.x + chunk.width <= c.width);
            REQUIRE(chunk.y + chunk.height <= c.height);
            REQUIRE(chunk.first_layer + chunk.layers <= c.layers);
            const u64 texels = u64{chunk.width} * chunk.height * chunk.layers;
            REQUIRE((texels <= c.max_texels ||
                     (chunk.width <= c.tile_width && chunk.height <= c.tile_height)));
            for (u32 layer = chunk.first_layer; layer < chunk.first_layer + chunk.layers; ++layer) {
                for (u32 y = chunk.y; y < chunk.y + chunk.height; ++y) {
                    for (u32 x = chunk.x; x < chunk.x + chunk.width; ++x) {
                        ++seen[(size_t{layer} * c.height + y) * c.width + x];
                    }
                }
            }
        }
        REQUIRE(std::ranges::all_of(seen, [](u8 count) { return count == 1; }));
    }
    CHECK(SplitBcUpgrade(0, 1, 0, 4, 32, 32, 1024).empty());
}

TEST_CASE("NVN BC7 upgrades: memory room, back-off and GPU time policy",
          "[nvn][standin-upgrade]") {
    using Policy = StandinUpgradePolicy;
    const Policy::Memory roomy{.cache = 1000 * MIB, .cache_budget = 4096 * MIB,
                               .occupied = 4000 * MIB, .device_budget = 11242 * MIB};
    CHECK(Policy::HasRoom(roomy, 2 * MIB, 4 * MIB));
    Policy::Memory cache_full = roomy;
    cache_full.cache = 3300 * MIB;
    CHECK_FALSE(Policy::HasRoom(cache_full, 2 * MIB, 4 * MIB));
    CHECK(Policy::HasRoom(cache_full, 4 * MIB, 4 * MIB));
    cache_full.cache = 4097 * MIB;
    CHECK_FALSE(Policy::HasRoom(cache_full, 4 * MIB, 4 * MIB));
    Policy::Memory device_full = roomy;
    device_full.occupied = 8500 * MIB;
    CHECK_FALSE(Policy::HasRoom(device_full, 4 * MIB, 4 * MIB));
    CHECK(Policy::UnderPressure(8500 * MIB, 11242 * MIB));
    CHECK_FALSE(Policy::UnderPressure(8000 * MIB, 11242 * MIB));
    CHECK(Policy::UnderPressure(0, 0));

    CHECK(Policy::QuietPresents(0) == 60);
    CHECK(Policy::QuietPresents(1) == 240);
    CHECK(Policy::QuietPresents(9) == Policy::QuietPresents(5));

    CHECK(Policy::Texels(5000) == 100'000);
    CHECK(Policy::Texels(0) == Policy::MAX_TEXELS);
    CHECK(Policy::Texels(500'000) == Policy::MIN_TEXELS);
    u32 cost = Policy::FIRST_PS_PER_TEXEL;
    CHECK(Policy::Average(cost, 100, 1'000'000) == cost);
    for (u32 i = 0; i < 64; ++i) {
        cost = Policy::Average(cost, 1'000'000, 2'000'000);
    }
    CHECK(cost >= 1990);
    CHECK(cost <= 2010);

    for (const u32 ps : {500u, 5000u, 50'000u, 500'000u}) {
        INFO("ps per texel " << ps);
        const u64 texels = Policy::Texels(ps);
        CHECK(texels * ps / 1000 <= Policy::Rest(texels, ps) * Policy::GPU_NS);
    }
    CHECK_FALSE(Policy::Turn(false, 9, 10));
    CHECK(Policy::Turn(false, 10, 10));
    CHECK_FALSE(Policy::Turn(true, 25, 10));
    CHECK(Policy::Turn(true, 26, 10));
}

TEST_CASE("NVN BC7 upgrades: a dropped upgrade waits for another try", "[nvn][standin-upgrade]") {
    StandinUpgrades upgrades;
    CHECK(upgrades.Idle());
    upgrades.Drop();
    CHECK(upgrades.waiting.empty());
    CHECK(upgrades.dropped == 0);
    upgrades.active = std::make_unique<StandinUpgrades::Active>();
    upgrades.Drop();
    CHECK_FALSE(upgrades.active);
    CHECK(upgrades.waiting.size() == 1);
    CHECK(upgrades.dropped == 1);
    CHECK_FALSE(upgrades.Idle());
}
