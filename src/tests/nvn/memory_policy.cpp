// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "common/literals.h"
#include "common/scope_exit.h"
#include "common/switches.h"
#include "tests/nvn/vulkan_fixture.h"
#include "video_core/renderer_vulkan/nvn/nvn_impl.h"
#include "video_core/renderer_vulkan/nvn/nvn_memory_policy.h"

namespace {

using namespace Common::Literals;
namespace Nvn = Vulkan::Nvn;
using Nvn::ImageCacheBudget;
using Nvn::MemoryFacts;
using Nvn::MemoryPolicy;

TEST_CASE("nvn memory: automatic host import fallback is narrowly scoped", "[nvn]") {
    const auto disabled = MemoryPolicy::AutoDisableHostImport;
    CHECK(disabled(true, true, 16_GiB, 8188_MiB, false));
    CHECK(disabled(true, true, 8_GiB, 7_GiB, false));
    CHECK_FALSE(disabled(false, true, 16_GiB, 8_GiB, false));
    CHECK_FALSE(disabled(true, false, 16_GiB, 8_GiB, false));
    CHECK_FALSE(disabled(true, true, 0, 8_GiB, false));
    CHECK_FALSE(disabled(true, true, 16_GiB + 1, 8_GiB, false));
    CHECK_FALSE(disabled(true, true, 16_GiB, 7_GiB - 1, false));
    CHECK_FALSE(disabled(true, true, 16_GiB, 8_GiB, true));
}

struct Card {
    const char* name;
    u64 heap;
    u64 budget;
    bool amd;
    bool unified;
};

struct Load {
    const char* name;
    u64 others;
    u64 images;
    u64 largest_pool;
    bool mario_kart;
};

constexpr std::array CARDS{
    Card{"4 GB NVIDIA", 4096_MiB, 3400_MiB, false, false},
    Card{"4 GB AMD", 4096_MiB, 3500_MiB, true, false},
    Card{"6 GB NVIDIA", 6144_MiB, 5300_MiB, false, false},
    Card{"6 GB AMD", 6128_MiB, 5500_MiB, true, false},
    Card{"8 GB NVIDIA", 8188_MiB, 7300_MiB, false, false},
    Card{"8 GB AMD", 8176_MiB, 7500_MiB, true, false},
    Card{"12 GB NVIDIA", 12282_MiB, 11242_MiB, false, false},
    Card{"12 GB AMD", 12272_MiB, 11400_MiB, true, false},
    Card{"16 GB NVIDIA", 16376_MiB, 15100_MiB, false, false},
    Card{"16 GB AMD", 16368_MiB, 15400_MiB, true, false},
    Card{"integrated", 16384_MiB, 2304_MiB, true, true},
};

constexpr std::array LOADS{
    Load{"Pokopia", 1852_MiB, 993_MiB, 3500_MiB, false},
    Load{"Tears of the Kingdom", 1752_MiB, 3946_MiB, 0, false},
    Load{"Fire Emblem", 2121_MiB, 3363_MiB, 0, false},
    Load{"Wonder", 1147_MiB, 600_MiB, 0, false},
    Load{"Mario Kart World", 4755_MiB, 3619_MiB, 0, true},
};

u64 OldImageCache(const Card& card, bool mario_kart) {
    const bool small = mario_kart && card.heap <= 8_GiB;
    const u64 percent = card.budget <= 6144_MiB ? 45 : 60;
    const u64 cap = small ? (card.amd ? 2816_MiB : 3072_MiB) : 4096_MiB;
    return (std::min)(card.budget * percent / 100, cap);
}

u64 OldReserve(const Card& card, bool mario_kart) {
    return mario_kart && card.amd && card.heap <= 8_GiB ? (std::min)(card.budget / 12, 512_MiB) : 0;
}

u64 OldSparsePages(const Card& card, bool mario_kart) {
    const u64 local = mario_kart ? (std::min)(card.heap, card.budget) : card.heap;
    return (std::clamp)(local / 5 * 2, u64{1_GiB}, u64{12_GiB});
}

MemoryFacts Facts(const Card& card, u64 others, u64 images) {
    return {card.heap, card.budget, others + images, images, card.unified};
}

void SetEnvironment(const char* name, const char* value) {
    Common::Switch::Set(name, *value == '\0' ? std::nullopt
                                             : std::optional<std::string_view>{value});
}

}

TEST_CASE("NVN memory policy keeps every earlier decision on cards with an ample budget",
          "[nvn][nvn-memory-policy]") {
    for (const Card& card : CARDS) {
        if (card.heap <= 8_GiB || card.unified) {
            continue;
        }
        INFO(card.name);
        for (u64 budget = 0; budget <= card.heap; budget += 256_MiB) {
            REQUIRE_FALSE(MemoryPolicy::Limited(card.heap, budget, false));
            REQUIRE_FALSE(MemoryPolicy::Limited(card.heap, budget, true));
            REQUIRE(MemoryPolicy::SparsePages(card.heap, budget, false) ==
                    (std::clamp)(card.heap / 5 * 2, u64{1_GiB}, u64{12_GiB}));
        }
        CHECK(MemoryPolicy::Reserve(card.budget, false) == 0);
        CHECK(MemoryPolicy::PoolMirrors(card.budget, 4096_MiB, false) == 4096_MiB);
        for (u64 used = 0; used <= card.budget + 2_GiB; used += 64_MiB) {
            const MemoryFacts facts = Facts(card, used, 0);
            REQUIRE(MemoryPolicy::ImageCache(facts, false) == OldImageCache(card, true));
            REQUIRE(MemoryPolicy::ImageCache(facts, false) == OldImageCache(card, false));
            REQUIRE_FALSE(MemoryPolicy::PoolInHostMemory(facts, 4_GiB, false));
            const auto before = Nvn::MeasureStoragePressure(card.budget, used, 300_MiB);
            const auto now = MemoryPolicy::Pressure(card.budget, used, 300_MiB, false);
            REQUIRE(before.excess == now.excess);
            REQUIRE(before.hard == now.hard);
        }
    }
}

TEST_CASE("NVN memory policy covers the small card rules of Mario Kart World for every game",
          "[nvn][nvn-memory-policy]") {
    std::string table = "\ncard | game | image cache MiB old/new | reserve old/new | mirrors "
                        "old/new | sparse pages old/new | largest pool old/new\n";
    for (const Card& card : CARDS) {
        const bool limited =
            MemoryPolicy::Limited(card.heap, card.budget, false, card.unified);
        for (const Load& load : LOADS) {
            INFO(card.name << ", " << load.name);
            const MemoryFacts facts = Facts(card, load.others, load.images);
            const u64 cache = MemoryPolicy::ImageCache(facts, limited);
            const u64 reserve = MemoryPolicy::Reserve(card.budget, limited);
            const u64 mirrors = MemoryPolicy::PoolMirrors(card.budget, 4096_MiB, limited);
            const MemoryFacts start = Facts(card, 476_MiB, 0);
            const bool host =
                load.largest_pool != 0 &&
                MemoryPolicy::PoolInHostMemory(start, load.largest_pool, limited);
            table += fmt::format(
                "{} | {} | {}/{} | {}/{} | 4096/{} | {}/{} | {}\n", card.name, load.name,
                OldImageCache(card, load.mario_kart) >> 20, cache >> 20,
                OldReserve(card, load.mario_kart) >> 20, reserve >> 20, mirrors >> 20,
                OldSparsePages(card, load.mario_kart) >> 20,
                MemoryPolicy::SparsePages(card.heap, card.budget, limited) >> 20,
                load.largest_pool == 0 ? "-" : host ? "video/system" : "video/video");
            CHECK(cache <= OldImageCache(card, false));
            if (load.mario_kart) {
                CHECK(cache <= OldImageCache(card, true));
                CHECK(reserve >= OldReserve(card, true));
            }
            if (load.others + 2816_MiB < MemoryPolicy::Usable(card.budget, limited)) {
                CHECK(load.others + cache <= MemoryPolicy::Usable(card.budget, limited));
            }
        }
    }
    WARN(table);
}

TEST_CASE("NVN memory policy does not thrash around its limits", "[nvn][nvn-memory-policy]") {
    bool limited = false;
    u32 changes = 0;
    for (u32 i = 0; i < 1000; ++i) {
        const u64 budget = i % 2 == 0 ? 8_GiB - 100_MiB : 8_GiB + 700_MiB;
        const bool next = MemoryPolicy::Limited(16_GiB, budget, limited, true);
        changes += next != limited;
        limited = next;
    }
    CHECK(changes == 1);
    CHECK_FALSE(MemoryPolicy::Limited(16_GiB, 9_GiB + 1, true, true));
    CHECK(MemoryPolicy::Limited(8_GiB, 8_GiB, false));
    CHECK(MemoryPolicy::Limited(8_GiB, 0, false));
    CHECK_FALSE(MemoryPolicy::Limited(12_GiB, 0, false));

    ImageCacheBudget budget;
    u64 current = budget.Next(6_GiB, 4_GiB, 0, true);
    CHECK(current == 4_GiB);
    CHECK(budget.Next(current, 4_GiB - 64_MiB, 1, true) == 4_GiB);
    CHECK(budget.Next(current, 3_GiB, 2, true) == 3_GiB);
    current = 3_GiB;
    for (u64 present = 3; present < 5000; ++present) {
        const u64 wanted = present % 100 == 0 ? 3_GiB : 4_GiB;
        const u64 next = budget.Next(current, wanted, present, true);
        REQUIRE(next == current);
    }
    CHECK(budget.Next(current, 3_GiB, 5000, true) == current);
    CHECK(budget.Next(current, 4_GiB, 5001, true) == current);
    CHECK(budget.Next(current, 4_GiB, 5600, true) == current);
    CHECK(budget.Next(current, 4_GiB, 5601, true) == 4_GiB);
}

TEST_CASE("NVN memory policy puts only large pools that do not fit in system memory",
          "[nvn][nvn-memory-policy]") {
    MemoryFacts facts{6_GiB, 5300_MiB, 476_MiB, 0, false};
    CHECK(MemoryPolicy::PoolInHostMemory(facts, 3500_MiB, true));
    CHECK_FALSE(MemoryPolicy::PoolInHostMemory(facts, 1_GiB, true));
    CHECK_FALSE(MemoryPolicy::PoolInHostMemory(facts, 3500_MiB, false));
    facts.occupied = 5300_MiB;
    CHECK_FALSE(MemoryPolicy::PoolInHostMemory(facts, 32_MiB, true));
    CHECK(MemoryPolicy::PoolInHostMemory(facts, 64_MiB, true));
    facts.unified = true;
    CHECK_FALSE(MemoryPolicy::PoolInHostMemory(facts, 3500_MiB, true));
}

TEST_CASE("NVN memory policy waits longer after each failed image", "[nvn][nvn-memory-policy]") {
    u64 present = 0;
    u32 failures = 0;
    for (const u64 delay : {1, 2, 4, 8, 16, 32, 64, 64, 64}) {
        CHECK(MemoryPolicy::RetryDelay(failures) == delay);
        present += MemoryPolicy::RetryDelay(failures++);
    }
    CHECK(present == 255);
    CHECK(MemoryPolicy::RetryDelay(~u32{0}) == 64);
}

TEST_CASE("NVN memory policy is not changed on a large card by a passing budget dip",
          "[nvn][nvn-memory-policy][vulkan]") {
    auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan || vulkan->device->GetMainHeapSize() <= 9_GiB || vulkan->device->IsIntegrated()) {
        SKIP("requires a discrete GPU with more than 9 GiB");
    }
    Nvn::Context::Impl impl(*vulkan->device, vulkan->submit_mutex, nullptr,
                            {.background_backing = false});
    impl.storage_cache_budget_auto = true;
    const auto pool_type = impl.CreatePoolMirrorBuffer(0x1000, 64_MiB).Location().memory_type;
    u64 present = 0;
    for (const u64 budget : {11242_MiB, 7300_MiB, 3000_MiB, 6100_MiB, 8800_MiB, 1024_MiB,
                             11242_MiB, 5000_MiB, 11242_MiB}) {
        INFO("budget MiB: " << (budget >> 20));
        for (u32 i = 0; i < 700; i += 2) {
            impl.stats.presents = present += 2;
            impl.UpdateMemoryPolicy({.budget = budget, .occupied = 6345_MiB});
            REQUIRE_FALSE(impl.LimitedVram());
            REQUIRE(impl.storage_cache_budget == 4096_MiB);
            REQUIRE(impl.pool_mirror_budget.load() == ~u64{0});
        }
        CHECK(impl.CreatePoolMirrorBuffer(0x1000, 64_MiB).Location().memory_type == pool_type);
    }

    impl.image_cache_budget = {};
    impl.UpdateMemoryPolicy({.budget = 5000_MiB, .occupied = 1000_MiB});
    CHECK(impl.storage_cache_budget == 2250_MiB);
    for (u32 i = 0; i < 700; i += 2) {
        impl.stats.presents = present += 2;
        impl.UpdateMemoryPolicy({.budget = 11242_MiB, .occupied = 1000_MiB});
    }
    CHECK(impl.storage_cache_budget == 4096_MiB);
}

TEST_CASE("NVN memory policy places pools and compressed images by a pretend budget",
          "[nvn][nvn-memory-policy][vulkan]") {
    if (Common::Switch::Find("EDEN_NX2_VRAM_LIMIT_MIB") != nullptr) {
        SKIP("EDEN_NX2_VRAM_LIMIT_MIB is already set");
    }
    SetEnvironment("EDEN_NX2_VRAM_LIMIT_MIB", "1024");
    SCOPE_EXIT {
        SetEnvironment("EDEN_NX2_VRAM_LIMIT_MIB", "");
    };
    auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan || vulkan->device->IsIntegrated() || !vulkan->device->IsOptimalBcnSupported() ||
        vulkan->device->GetDeviceMemoryBudget() == 0) {
        SKIP("requires a discrete GPU with BC textures and a memory budget");
    }
    Nvn::Context::Impl impl(*vulkan->device, vulkan->submit_mutex, nullptr,
                            {.background_backing = false});
    const auto memory = vulkan->device->GetDeviceMemoryPressure(impl.vma);
    CHECK(memory.budget <= 1200_MiB);
    impl.UpdateMemoryPolicy(memory);
    REQUIRE(impl.LimitedVram());

    const auto properties = vulkan->device->GetPhysical().GetMemoryProperties().memoryProperties;
    const auto device_local = [&](const Vulkan::vk::Buffer& buffer) {
        return (properties.memoryTypes[buffer.Location().memory_type].propertyFlags &
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
    };
    const auto image_spills = [&] {
        return impl.spills.count[static_cast<size_t>(Vulkan::AllocationKind::StorageImage)].load();
    };
    const auto make_image = [&](VkFormat format, u32 levels) {
        return impl.allocator->CreateImage(
            VkImageCreateInfo{
                .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .imageType = VK_IMAGE_TYPE_2D,
                .format = format,
                .extent = {1024, 1024, 1},
                .mipLevels = levels,
                .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .tiling = VK_IMAGE_TILING_OPTIMAL,
                .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            },
            false, Vulkan::AllocationKind::StorageImage);
    };

    const auto small_pool = impl.CreatePoolMirrorBuffer(0x1000, 16_MiB);
    CHECK(device_local(small_pool));
    const auto large_pool = impl.CreatePoolMirrorBuffer(0x2000, 900_MiB);
    CHECK_FALSE(device_local(large_pool));

    const auto early = make_image(VK_FORMAT_BC7_UNORM_BLOCK, 11);
    CHECK(image_spills() == 0);
    std::vector<Vulkan::vk::Buffer> filler;
    for (u32 i = 0; i < 16; ++i) {
        const auto now = vulkan->device->GetDeviceMemoryPressure(impl.vma);
        if (now.occupied > now.budget / 100 * 80) {
            break;
        }
        filler.push_back(impl.CreateHostBuffer(64_MiB, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                               Vulkan::MemoryUsage::DeviceLocal,
                                               Vulkan::AllocationKind::Other));
    }
    const auto target = make_image(VK_FORMAT_R8G8B8A8_UNORM, 1);
    CHECK(image_spills() == 0);
    const auto late = make_image(VK_FORMAT_BC7_UNORM_BLOCK, 11);
    CHECK(image_spills() == 1);
    impl.allocator->SetLimitedMemory(false);
    const auto off = make_image(VK_FORMAT_BC7_UNORM_BLOCK, 11);
    CHECK(image_spills() == 1);
}
