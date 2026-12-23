// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include "common/literals.h"
#include "video_core/texture_cache/memory_budget.h"

using namespace Common::Literals;

TEST_CASE("Idle texture retention never delays pressure-driven collection",
          "[video_core][texture_cache_budget]") {
    using VideoCommon::TextureCacheCollectionAge;
    for (const u64 idle_age : {u64{0}, u64{50}, u64{600}, u64{3600}, ~u64{0}}) {
        CAPTURE(idle_age);
        CHECK(TextureCacheCollectionAge(true, false, idle_age) == 25);
        CHECK(TextureCacheCollectionAge(true, true, idle_age) == 10);
    }
    CHECK(TextureCacheCollectionAge(false, false, 50) == 50);
    CHECK(TextureCacheCollectionAge(false, false, 600) == 600);
    CHECK(TextureCacheCollectionAge(false, false, 0) == 50);
    CHECK(TextureCacheCollectionAge(false, false, ~u64{0}) == 3600);
}

TEST_CASE("Texture cache burst reserve protects scene changes on large budgets",
          "[video_core][texture_cache_budget]") {
    using VideoCommon::TextureCacheBurstLimit;
    using VideoCommon::TextureCacheBurstReserve;
    CHECK(TextureCacheBurstReserve(0, false, 0) == 0);
    CHECK(TextureCacheBurstReserve(4_GiB, false, 0) == 0);
    CHECK(TextureCacheBurstReserve(8_GiB - 1, false, 0) == 0);
    CHECK(TextureCacheBurstReserve(8_GiB, false, 0) == 1_GiB);
    CHECK(TextureCacheBurstReserve(12_GiB, false, 0) == 1_GiB);
    CHECK(TextureCacheBurstReserve(4_GiB, true, 512_MiB) == 512_MiB);
    CHECK(TextureCacheBurstReserve(12_GiB, true, 0) == 0);
    CHECK(TextureCacheBurstReserve(12_GiB, true, 2_GiB) == 2_GiB);

    CHECK(TextureCacheBurstLimit(5_GiB, 0) == 5_GiB);
    CHECK(TextureCacheBurstLimit(5_GiB, 1_GiB) == 4_GiB);
    CHECK(TextureCacheBurstLimit(10_GiB, 1_GiB) == 9_GiB);
    CHECK(TextureCacheBurstLimit(5_GiB, 8_GiB) == 2560_MiB);
    CHECK(TextureCacheBurstLimit(1_MiB, ~u64{0}) == 512_KiB);
    CHECK(TextureCacheBurstLimit(0, 1_GiB) == 0);
    for (const u64 budget : {1_GiB, 4_GiB, 8_GiB, 10_GiB, 16_GiB, 64_GiB}) {
        const u64 limit = (std::max)(u64{5_GiB}, budget / 8 * 5);
        const u64 reserve = TextureCacheBurstReserve(budget, false, 0);
        const u64 bounded = TextureCacheBurstLimit(limit, reserve);
        CAPTURE(budget);
        CHECK(bounded <= limit);
        CHECK(bounded >= limit / 2);
    }
}

TEST_CASE("Native texture cache limits follow available budget and retain small card limits",
          "[video_core][texture_cache_budget]") {
    using VideoCommon::NativeTextureCacheCriticalLimit;
    CHECK(NativeTextureCacheCriticalLimit(13_GiB, 14_GiB, 5_GiB) == 13_GiB);
    CHECK(NativeTextureCacheCriticalLimit(13_GiB + 512_MiB, 14_GiB + 512_MiB, 9_GiB) == 13_GiB + 512_MiB);
    CHECK(NativeTextureCacheCriticalLimit(6_GiB, 7_GiB, 5_GiB) == 5_GiB);
    CHECK(NativeTextureCacheCriticalLimit(6_GiB, 8_GiB, 5_GiB) == 5_GiB);
    CHECK(NativeTextureCacheCriticalLimit(3_GiB, 0, 5_GiB) == 3_GiB);
    CHECK(NativeTextureCacheCriticalLimit(4_GiB, 14_GiB, 5_GiB) == 4_GiB);
    CHECK(NativeTextureCacheCriticalLimit(256_MiB, 1_GiB, 5_GiB) == 256_MiB);

    u64 previous{};
    for (u64 mib = 0; mib <= 32768; mib += 17) {
        const u64 budget = mib << 20;
        const u64 critical_budget = budget - (std::min)(budget, u64{2_GiB});
        const u64 limit = NativeTextureCacheCriticalLimit(critical_budget, budget, 5_GiB);
        CAPTURE(mib);
        CHECK(limit <= critical_budget);
        CHECK(limit >= (std::min)(critical_budget, u64{5_GiB}));
        CHECK(limit >= previous);
        if (budget <= 8_GiB) {
            CHECK(limit == (std::min)(critical_budget, u64{5_GiB}));
        }
        previous = limit;
    }
}
