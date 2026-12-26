// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/fs/path_util.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "tests/nvn/vulkan_fixture.h"
#include "video_core/post_processing/fx_chain.h"
#include "video_core/renderer_vulkan/nvn/nvn_present_chain.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"

namespace {

using Settings::AntiAliasing;
using Vulkan::Nvn::PresentChain;
using Vulkan::Nvn::PresentPassRequest;
using Vulkan::Nvn::PresentPicture;

using Pixel = std::array<u8, 4>;
using Keepalive = std::vector<std::shared_ptr<void>>;

constexpr u32 SOURCE_WIDTH = 256;
constexpr u32 SOURCE_HEIGHT = 192;
constexpr u32 CROP_X = 32;
constexpr u32 CROP_Y = 16;
constexpr Pixel OUTSIDE{255, 0, 255, 255};
constexpr Pixel DARK{20, 40, 60, 255};
constexpr Pixel BRIGHT{220, 200, 180, 255};
constexpr Pixel TOP{100, 100, 100, 255};

struct PictureResult {
    PresentPicture picture;
    std::vector<Pixel> pixels;

    [[nodiscard]] const Pixel& At(u32 x, u32 y) const {
        return pixels[y * picture.width + x];
    }
};

bool Near(const Pixel& left, const Pixel& right, int tolerance = 2) {
    for (size_t i = 0; i < 3; ++i) {
        if (std::abs(int{left[i]} - int{right[i]}) > tolerance) {
            return false;
        }
    }
    return true;
}

Pixel Inverted(const Pixel& pixel) {
    return {static_cast<u8>(255 - pixel[0]), static_cast<u8>(255 - pixel[1]),
            static_cast<u8>(255 - pixel[2]), 255};
}

Pixel SourcePixel(u32 x, u32 y, u32 crop_width, u32 crop_height) {
    if (x < CROP_X || y < CROP_Y || x >= CROP_X + crop_width || y >= CROP_Y + crop_height) {
        return OUTSIDE;
    }
    const u32 column = x - CROP_X;
    const u32 row = y - CROP_Y;
    if (row < 8) {
        return TOP;
    }
    return column * 2 > row + crop_width / 2 ? BRIGHT : DARK;
}

struct Rig {
    struct Flight {
        Vulkan::vk::Fence fence;
        Vulkan::vk::CommandBuffers cmdbufs;
        Keepalive keepalive;
    };

    explicit Rig(NvnTest::HeadlessVulkan& vulkan_)
        : vulkan{vulkan_}, device{*vulkan.device}, allocator{device} {
        pool = device.GetLogical().CreateCommandPool({
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
            .queueFamilyIndex = device.GetGraphicsFamily(),
        });
    }

    ~Rig() {
        Drain(0);
    }

    void Drain(size_t left) {
        while (flights.size() > left) {
            REQUIRE(flights.front().fence.Wait() == VK_SUCCESS);
            flights.pop_front();
        }
    }

    void Run(const std::function<void(Vulkan::vk::CommandBuffer, Keepalive&)>& record) {
        Flight flight;
        flight.cmdbufs = pool.Allocate(1);
        const Vulkan::vk::CommandBuffer cmdbuf{flight.cmdbufs[0], device.GetDispatchLoader()};
        cmdbuf.Begin({
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        });
        static constexpr VkMemoryBarrier BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        };
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, BARRIER);
        record(cmdbuf, flight.keepalive);
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0,
                               VkMemoryBarrier{
                                   .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                   .pNext = nullptr,
                                   .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                                   .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                               });
        cmdbuf.End();
        flight.fence = device.GetLogical().CreateFence({
            .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
        });
        const VkCommandBuffer handle = *cmdbuf;
        const VkSubmitInfo submit{
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 0,
            .pWaitSemaphores = nullptr,
            .pWaitDstStageMask = nullptr,
            .commandBufferCount = 1,
            .pCommandBuffers = &handle,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        {
            std::scoped_lock lock{vulkan.submit_mutex};
            REQUIRE(device.GetGraphicsQueue().Submit(submit, *flight.fence) == VK_SUCCESS);
        }
        flights.push_back(std::move(flight));
    }

    static void Transition(Vulkan::vk::CommandBuffer cmdbuf, VkImage image, VkImageLayout from,
                           VkImageLayout to) {
        cmdbuf.PipelineBarrier(
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0,
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            });
    }

    [[nodiscard]] Vulkan::vk::Image MakeImage(VkFormat format, u32 width, u32 height) const {
        return allocator.CreateImage({
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        });
    }

    [[nodiscard]] Vulkan::vk::Buffer MakeBuffer(size_t size, VkBufferUsageFlags usage,
                                                Vulkan::MemoryUsage memory) const {
        return allocator.CreateBuffer(
            {
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = size,
                .usage = usage,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            },
            memory);
    }

    [[nodiscard]] Vulkan::vk::Image MakeSource(VkFormat format, u32 crop_width, u32 crop_height) {
        std::vector<Pixel> pixels(size_t{SOURCE_WIDTH} * SOURCE_HEIGHT);
        for (u32 y = 0; y < SOURCE_HEIGHT; ++y) {
            for (u32 x = 0; x < SOURCE_WIDTH; ++x) {
                pixels[y * SOURCE_WIDTH + x] = SourcePixel(x, y, crop_width, crop_height);
            }
        }
        const size_t size = pixels.size() * sizeof(Pixel);
        auto staging = MakeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                  Vulkan::MemoryUsage::Upload);
        std::memcpy(staging.Mapped().data(), pixels.data(), size);
        staging.Flush();
        auto image = MakeImage(format, SOURCE_WIDTH, SOURCE_HEIGHT);
        Run([&](Vulkan::vk::CommandBuffer cmdbuf, Keepalive&) {
            Transition(cmdbuf, *image, VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            cmdbuf.CopyBufferToImage(*staging, *image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                     VkBufferImageCopy{
                                         .bufferOffset = 0,
                                         .bufferRowLength = 0,
                                         .bufferImageHeight = 0,
                                         .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                         .imageOffset = {0, 0, 0},
                                         .imageExtent = {SOURCE_WIDTH, SOURCE_HEIGHT, 1},
                                     });
            Transition(cmdbuf, *image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        });
        Drain(0);
        return image;
    }

    PictureResult Present(PresentChain& chain, VkImage source) {
        PictureResult result;
        Vulkan::vk::Image converted;
        Vulkan::vk::Buffer readback;
        Run([&](Vulkan::vk::CommandBuffer cmdbuf, Keepalive& keepalive) {
            result.picture = chain.Record(cmdbuf, source, CROP_X, CROP_Y, keepalive);
            const PresentPicture& picture = result.picture;
            const VkFormat format = picture.format == VK_FORMAT_R16G16B16A16_SFLOAT
                                        ? VK_FORMAT_R8G8B8A8_UNORM
                                        : picture.format;
            converted = MakeImage(format, picture.width, picture.height);
            readback = MakeBuffer(size_t{picture.width} * picture.height * sizeof(Pixel),
                                  VK_BUFFER_USAGE_TRANSFER_DST_BIT, Vulkan::MemoryUsage::Download);
            Transition(cmdbuf, picture.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
            Transition(cmdbuf, *converted, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
            const VkOffset3D end{static_cast<s32>(picture.width), static_cast<s32>(picture.height),
                                 1};
            cmdbuf.BlitImage(picture.image, VK_IMAGE_LAYOUT_GENERAL, *converted,
                             VK_IMAGE_LAYOUT_GENERAL,
                             VkImageBlit{
                                 .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                 .srcOffsets = {{0, 0, 0}, end},
                                 .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                 .dstOffsets = {{0, 0, 0}, end},
                             },
                             VK_FILTER_NEAREST);
            Transition(cmdbuf, *converted, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
            cmdbuf.CopyImageToBuffer(*converted, VK_IMAGE_LAYOUT_GENERAL, *readback,
                                     VkBufferImageCopy{
                                         .bufferOffset = 0,
                                         .bufferRowLength = 0,
                                         .bufferImageHeight = 0,
                                         .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                         .imageOffset = {0, 0, 0},
                                         .imageExtent = {picture.width, picture.height, 1},
                                     });
        });
        Drain(0);
        readback.Invalidate();
        result.pixels.resize(size_t{result.picture.width} * result.picture.height);
        std::memcpy(result.pixels.data(), readback.Mapped().data(),
                    result.pixels.size() * sizeof(Pixel));
        return result;
    }

    NvnTest::HeadlessVulkan& vulkan;
    const Vulkan::Device& device;
    mutable Vulkan::MemoryAllocator allocator;
    Vulkan::vk::CommandPool pool;
    std::deque<Flight> flights;
};

PresentPassRequest Request(u32 width, u32 height, AntiAliasing anti_aliasing,
                           u64 post_generation = 0) {
    return {
        .texture_format = VK_FORMAT_R8G8B8A8_UNORM,
        .raw_format = VK_FORMAT_R8G8B8A8_UNORM,
        .width = width,
        .height = height,
        .anti_aliasing = anti_aliasing,
        .post_generation = post_generation,
    };
}

void CheckPicture(const PictureResult& result, u32 width, u32 height) {
    REQUIRE(result.picture.width == width);
    REQUIRE(result.picture.height == height);
    CHECK(Near(result.At(1, 1), TOP));
    CHECK(Near(result.At(width - 2, 1), TOP));
    CHECK(Near(result.At(4, height - 4), DARK));
    CHECK(Near(result.At(width - 4, height / 2), BRIGHT));
    CHECK(std::ranges::none_of(result.pixels, [](const Pixel& pixel) {
        return pixel[0] > 200 && pixel[1] < 60;
    }));
}

size_t BlendedPixels(const PictureResult& result) {
    return static_cast<size_t>(std::ranges::count_if(result.pixels, [](const Pixel& pixel) {
        return !Near(pixel, TOP, 4) && !Near(pixel, DARK, 4) && !Near(pixel, BRIGHT, 4);
    }));
}

}

TEST_CASE("NVN present chain: nothing requested builds nothing", "[nvn][present-chain]") {
    CHECK_FALSE(Request(1280, 720, AntiAliasing::None).WantsPasses());
    CHECK(Request(1280, 720, AntiAliasing::Fxaa).WantsPasses());
    CHECK(Request(1280, 720, AntiAliasing::Smaa).WantsPasses());
    CHECK(Request(1280, 720, AntiAliasing::None, 1).WantsPasses());

    PresentPassRequest request = Request(1280, 720, AntiAliasing::Fxaa);
    request.texture_format = VK_FORMAT_R8G8B8A8_SRGB;
    CHECK_FALSE(request.NeedsSrgbPicture());
    request.srgb_frame = true;
    CHECK(request.NeedsSrgbPicture());
    request.texture_format = VK_FORMAT_R8G8B8A8_UNORM;
    CHECK_FALSE(request.NeedsSrgbPicture());

    const auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    Rig rig{*vulkan};
    PresentChain chain{rig.device, rig.allocator};
    CHECK_FALSE(chain.Prepare(Request(128, 96, AntiAliasing::None)));
    CHECK_FALSE(chain.Prepare(Request(0, 96, AntiAliasing::Fxaa)));
    CHECK_FALSE(chain.IsBuilding());
}

TEST_CASE("NVN present chain: anti-aliasing covers the crop only", "[nvn][present-chain]") {
    const auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    Rig rig{*vulkan};
    PresentChain chain{rig.device, rig.allocator};
    for (const auto anti_aliasing : {AntiAliasing::Fxaa, AntiAliasing::Smaa}) {
        INFO("anti-aliasing " << static_cast<u32>(anti_aliasing));
        const auto source = rig.MakeSource(VK_FORMAT_R8G8B8A8_UNORM, 160, 128);
        REQUIRE(chain.Prepare(Request(160, 128, anti_aliasing)));
        for (int present = 0; present < 3; ++present) {
            const auto result = rig.Present(chain, *source);
            CheckPicture(result, 160, 128);
            CHECK(BlendedPixels(result) > 20);
            CHECK_FALSE(result.picture.flip_y);
        }
    }
}

TEST_CASE("NVN present chain: flipped and sRGB pictures", "[nvn][present-chain]") {
    const auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    Rig rig{*vulkan};
    PresentChain chain{rig.device, rig.allocator};
    const auto source = rig.MakeSource(VK_FORMAT_R8G8B8A8_SRGB, 160, 128);
    PresentPassRequest request = Request(160, 128, AntiAliasing::Smaa);
    request.texture_format = VK_FORMAT_R8G8B8A8_SRGB;

    REQUIRE(chain.Prepare(request));
    auto result = rig.Present(chain, *source);
    CHECK(result.picture.format == VK_FORMAT_R16G16B16A16_SFLOAT);
    CheckPicture(result, 160, 128);

    request.srgb_frame = true;
    REQUIRE(chain.Prepare(request));
    result = rig.Present(chain, *source);
    CHECK(result.picture.format == VK_FORMAT_R8G8B8A8_SRGB);
    CheckPicture(result, 160, 128);

    request.flip_y = true;
    REQUIRE(chain.Prepare(request));
    result = rig.Present(chain, *source);
    CHECK_FALSE(result.picture.flip_y);
    CHECK(Near(result.At(1, 126), TOP));
    CHECK(Near(result.At(4, 4), DARK));
    CHECK(Near(result.At(156, 64), BRIGHT));
}

TEST_CASE("NVN present chain: changes while presents are in flight", "[nvn][present-chain]") {
    const auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    Rig rig{*vulkan};
    const auto source = rig.MakeSource(VK_FORMAT_R8G8B8A8_UNORM, 160, 128);
    {
        PresentChain chain{rig.device, rig.allocator};
        for (u32 present = 0; present < 48; ++present) {
            const auto anti_aliasing =
                present % 3 == 0 ? AntiAliasing::Fxaa : AntiAliasing::Smaa;
            REQUIRE(chain.Prepare(
                Request(160 - present / 4, 128 - present / 6, anti_aliasing)));
            rig.Run([&](Vulkan::vk::CommandBuffer cmdbuf, Keepalive& keepalive) {
                static_cast<void>(chain.Record(cmdbuf, *source, CROP_X, CROP_Y, keepalive));
            });
            rig.Drain(3);
        }
    }
    rig.Drain(0);
}

#ifdef HAS_RESHADE
TEST_CASE("NVN present chain: the ReShade chain", "[nvn][present-chain]") {
    const auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    using Common::FS::EdenPath;
    const auto saved_root = Common::FS::GetEdenPath(EdenPath::PostShaderDir);
    const bool saved_enabled = Settings::values.post_shader_enabled.GetValue();
    auto& effects = VideoCore::FxChain::Instance();
    const auto saved_entries = effects.Entries();
    const auto root = std::filesystem::temp_directory_path() /
                      ("nvn_present_chain_" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    SCOPE_EXIT {
        effects.SetEntries(saved_entries);
        Settings::values.post_shader_enabled.SetValue(saved_enabled);
        Common::FS::SetEdenPath(EdenPath::PostShaderDir, saved_root);
        std::error_code error;
        std::filesystem::remove_all(root, error);
    };
    std::ofstream{root / "Invert.fx"} << R"(
texture BackBufferTex : COLOR;
sampler BackBuffer { Texture = BackBufferTex; };
void VS(in uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD)
{
    uv = float2(float(id & 2), float((id & 1) << 1));
    pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 PS(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
    return float4(1.0 - tex2D(BackBuffer, uv).rgb, 1.0);
}
technique Invert { pass { VertexShader = VS; PixelShader = PS; } }
)";
    std::ofstream{root / "Broken.fx"} << "technique Broken { pass { VertexShader = Missing; } }";
    Common::FS::SetEdenPath(EdenPath::PostShaderDir, root);

    Settings::values.post_shader_enabled.SetValue(true);
    effects.Clear();
    CHECK(Vulkan::Nvn::RequestedPostGeneration() == 0);
    effects.Append("Invert.fx", "Invert");
    const u64 generation = Vulkan::Nvn::RequestedPostGeneration();
    CHECK(generation != 0);
    Settings::values.post_shader_enabled.SetValue(false);
    CHECK(Vulkan::Nvn::RequestedPostGeneration() == 0);
    Settings::values.post_shader_enabled.SetValue(true);

    Rig rig{*vulkan};
    PresentChain chain{rig.device, rig.allocator};
    const auto wait = [&](const PresentPassRequest& request) {
        bool ready = chain.Prepare(request);
        for (int i = 0; i < 1000 && chain.IsBuilding(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
        REQUIRE_FALSE(chain.IsBuilding());
        ready = chain.Prepare(request);
        return ready;
    };
    const auto check_inverted = [&](const PictureResult& result, u32 width, u32 height) {
        REQUIRE(result.picture.width == width);
        REQUIRE(result.picture.height == height);
        CHECK(Near(result.At(1, 1), Inverted(TOP)));
        CHECK(Near(result.At(4, height - 4), Inverted(DARK)));
        CHECK(Near(result.At(width - 4, height / 2), Inverted(BRIGHT)));
    };

    const auto source = rig.MakeSource(VK_FORMAT_R8G8B8A8_UNORM, 160, 128);
    REQUIRE(wait(Request(160, 128, AntiAliasing::None, generation)));
    check_inverted(rig.Present(chain, *source), 160, 128);
    REQUIRE(chain.Prepare(Request(160, 128, AntiAliasing::Fxaa, generation)));
    check_inverted(rig.Present(chain, *source), 160, 128);

    const auto smaller = rig.MakeSource(VK_FORMAT_R8G8B8A8_UNORM, 120, 96);
    const auto resized = Request(120, 96, AntiAliasing::Fxaa, generation);
    REQUIRE(chain.Prepare(resized));
    CHECK_FALSE(chain.IsBuilding());
    check_inverted(rig.Present(chain, *smaller), 160, 128);
    for (int present = 0; present < 40; ++present) {
        REQUIRE(chain.Prepare(resized));
    }
    REQUIRE(wait(resized));
    check_inverted(rig.Present(chain, *smaller), 120, 96);

    auto srgb = resized;
    srgb.texture_format = VK_FORMAT_R8G8B8A8_SRGB;
    srgb.srgb_frame = true;
    REQUIRE(chain.Prepare(srgb));
    const auto encoded = rig.Present(chain, *smaller);
    CHECK(encoded.picture.format == VK_FORMAT_R8G8B8A8_SRGB);
    check_inverted(encoded, 120, 96);

    effects.Clear();
    effects.Append("Broken.fx", "Broken");
    const u64 broken = Vulkan::Nvn::RequestedPostGeneration();
    CHECK(broken != generation);
    CHECK_FALSE(wait(Request(120, 96, AntiAliasing::None, broken)));
    CHECK_FALSE(chain.IsBuilding());
    CHECK(chain.Prepare(Request(120, 96, AntiAliasing::Fxaa, broken)));
    CheckPicture(rig.Present(chain, *smaller), 120, 96);

    effects.Clear();
    effects.Append("Invert.fx", "Invert");
    {
        PresentChain dropped{rig.device, rig.allocator};
        CHECK_FALSE(dropped.Prepare(
            Request(120, 96, AntiAliasing::None, Vulkan::Nvn::RequestedPostGeneration())));
    }
}
#endif
