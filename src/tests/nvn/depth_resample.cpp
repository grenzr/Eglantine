// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/common_types.h"
#include "tests/nvn/vulkan_fixture.h"
#include "video_core/renderer_vulkan/nvn/nvn_depth_resample.h"
#include "video_core/vulkan_common/vma.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace {

using namespace Vulkan;

constexpr u32 NATIVE_WIDTH = 96;
constexpr u32 NATIVE_HEIGHT = 48;
constexpr f32 NEAR_DEPTH = 0.75f;

f32 PlaneAt(f32 u, f32 v) {
    return 0.1f + 0.2f * u + 0.3f * v;
}

bool InNearBox(f32 u) {
    return u > 0.5f;
}

}

TEST_CASE("Depth resample keeps planes exact and edges sharp", "[nvn][rescale][gpu]") {
    const u32 scaled_width = GENERATE(72u, 144u, 192u);
    const u32 scaled_height = scaled_width / 2;
    const VkFormat format = GENERATE(VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT);
    const bool stencil = format == VK_FORMAT_D32_SFLOAT_S8_UINT;
    const std::unique_ptr<NvnTest::HeadlessVulkan> vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const Device& device = *vulkan->device;
    if (!Nvn::DepthResampleGpu::Supported(device)) {
        SKIP("no push descriptors");
    }
    const vk::Device& logical = device.GetLogical();
    std::vector<f32> input(size_t{scaled_width} * scaled_height);
    for (u32 y = 0; y < scaled_height; ++y) {
        for (u32 x = 0; x < scaled_width; ++x) {
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(scaled_width);
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(scaled_height);
            input[size_t{y} * scaled_width + x] = InNearBox(u) ? NEAR_DEPTH : PlaneAt(u, v);
        }
    }
    constexpr size_t NATIVE_PIXELS = size_t{NATIVE_WIDTH} * NATIVE_HEIGHT;
    std::vector<f32> depth(NATIVE_PIXELS);
    std::vector<u8> marks(NATIVE_PIXELS);
    VmaAllocator vma = device.CreateThreadSafeAllocator();
    {
        MemoryAllocator allocator(device, vma);
        const auto make_buffer = [&](u64 size, MemoryUsage usage) {
            return allocator.CreateBuffer(
                VkBufferCreateInfo{
                    .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                    .pNext = nullptr,
                    .flags = 0,
                    .size = size,
                    .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                    .queueFamilyIndexCount = 0,
                    .pQueueFamilyIndices = nullptr,
                },
                usage);
        };
        const auto make_image = [&](u32 width, u32 height) {
            return allocator.CreateImage(VkImageCreateInfo{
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
                .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                         VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            });
        };
        const u64 input_size = input.size() * sizeof(f32);
        vk::Buffer upload = make_buffer(input_size + NATIVE_PIXELS, MemoryUsage::Upload);
        std::memcpy(upload.Mapped().data(), input.data(), input_size);
        for (size_t i = 0; i < NATIVE_PIXELS; ++i) {
            upload.Mapped().data()[input_size + i] = static_cast<u8>(i * 7);
        }
        upload.Flush();
        constexpr u64 DEPTH_BYTES = NATIVE_PIXELS * sizeof(f32);
        vk::Buffer download = make_buffer(DEPTH_BYTES + NATIVE_PIXELS, MemoryUsage::Download);
        vk::Image scaled = make_image(scaled_width, scaled_height);
        vk::Image native = make_image(NATIVE_WIDTH, NATIVE_HEIGHT);
        Nvn::DepthResampleGpu resample(device);

        vk::CommandPool pool = logical.CreateCommandPool({
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .queueFamilyIndex = device.GetGraphicsFamily(),
        });
        vk::CommandBuffers buffers = pool.Allocate(1);
        const VkCommandBuffer raw = buffers[0];
        const vk::CommandBuffer cmd{raw, device.GetDispatchLoader()};
        cmd.Begin({
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        });
        const VkImageAspectFlags aspect =
            VK_IMAGE_ASPECT_DEPTH_BIT | (stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
        const auto transition = [&](VkImage image, VkImageLayout from, VkImageLayout to) {
            const VkImageMemoryBarrier barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {aspect, 0, 1, 0, 1},
            };
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, {}, {},
                                std::span{&barrier, 1});
        };
        const auto region = [](u64 offset, VkImageAspectFlags part, u32 width, u32 height) {
            return VkBufferImageCopy{
                .bufferOffset = offset,
                .bufferRowLength = 0,
                .bufferImageHeight = 0,
                .imageSubresource = {part, 0, 0, 1},
                .imageOffset = {0, 0, 0},
                .imageExtent = {width, height, 1},
            };
        };
        transition(*scaled, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        transition(*native, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        cmd.CopyBufferToImage(*upload, *scaled, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                              region(0, VK_IMAGE_ASPECT_DEPTH_BIT, scaled_width, scaled_height));
        if (stencil) {
            cmd.CopyBufferToImage(
                *upload, *native, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                region(input_size, VK_IMAGE_ASPECT_STENCIL_BIT, NATIVE_WIDTH, NATIVE_HEIGHT));
        }
        transition(*scaled, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        transition(*native, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        const std::shared_ptr<void> objects =
            resample.Record(cmd, {*scaled, format, {scaled_width, scaled_height}, stencil},
                            {*native, format, {NATIVE_WIDTH, NATIVE_HEIGHT}, stencil});
        REQUIRE(objects);
        transition(*native, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        cmd.CopyImageToBuffer(*native, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, *download,
                              region(0, VK_IMAGE_ASPECT_DEPTH_BIT, NATIVE_WIDTH, NATIVE_HEIGHT));
        if (stencil) {
            cmd.CopyImageToBuffer(
                *native, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, *download,
                region(DEPTH_BYTES, VK_IMAGE_ASPECT_STENCIL_BIT, NATIVE_WIDTH, NATIVE_HEIGHT));
        }
        const VkMemoryBarrier to_host{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        };
        cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, to_host,
                            {}, {});
        cmd.End();
        vk::Fence fence = logical.CreateFence({
            .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
        });
        const VkSubmitInfo submit{
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 0,
            .pWaitSemaphores = nullptr,
            .pWaitDstStageMask = nullptr,
            .commandBufferCount = 1,
            .pCommandBuffers = &raw,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        REQUIRE(device.GetGraphicsQueue().Submit(submit, *fence) == VK_SUCCESS);
        REQUIRE(fence.Wait() == VK_SUCCESS);
        download.Invalidate();
        std::memcpy(depth.data(), download.Mapped().data(), DEPTH_BYTES);
        std::memcpy(marks.data(), download.Mapped().data() + DEPTH_BYTES, NATIVE_PIXELS);
    }
    vmaDestroyAllocator(vma);

    f32 plane_error = 0.0f;
    size_t between = 0;
    size_t wrong_marks = 0;
    for (u32 y = 1; y + 1 < NATIVE_HEIGHT; ++y) {
        for (u32 x = 1; x + 1 < NATIVE_WIDTH; ++x) {
            const size_t index = size_t{y} * NATIVE_WIDTH + x;
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(NATIVE_WIDTH);
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(NATIVE_HEIGHT);
            const f32 plane_distance = std::abs(depth[index] - PlaneAt(u, v));
            const f32 near_distance = std::abs(depth[index] - NEAR_DEPTH);
            const bool at_edge = x + 2 >= NATIVE_WIDTH / 2 && x <= NATIVE_WIDTH / 2 + 1;
            if (at_edge) {
                between += (std::min)(plane_distance, near_distance) > 0.01f ? 1 : 0;
            } else {
                plane_error = (std::max)(plane_error, InNearBox(u) ? near_distance : plane_distance);
            }
            wrong_marks += stencil && marks[index] != static_cast<u8>(index * 7) ? 1 : 0;
        }
    }
    CHECK(plane_error < 1.0e-5f);
    CHECK(between == 0);
    CHECK(wrong_marks == 0);
}
