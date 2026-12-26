// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/settings.h"
#include "tests/nvn/vulkan_fixture.h"
#include "video_core/renderer_vulkan/nvn/nvn_features.h"
#include "video_core/renderer_vulkan/nvn/nvn_frame_gen.h"
#include "video_core/renderer_vulkan/present/util.h"
#include "video_core/renderer_vulkan/vk_present_manager.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"

namespace {

using Vulkan::Nvn::ClassifyPresentFrameGen;
using Vulkan::Nvn::FrameGenTypeName;
using Vulkan::Nvn::FrameGenTypeSupported;
using Vulkan::Nvn::NotAppliedWarning;
using Vulkan::Nvn::PresentFrameGenAction;
using Vulkan::Nvn::PresentFrameNeedsStorage;
using Vulkan::Nvn::PresentRecording;
using Settings::FrameGenType;

constexpr std::array<FrameGenType, 2> Types{FrameGenType::Lsfg, FrameGenType::Fsr3};

#ifdef HAS_LSFG
constexpr bool Available = true;
#else
constexpr bool Available = false;
#endif

}

TEST_CASE("NVN frame gen: the support gate classifies every frame generation type",
          "[nvn][frame-gen]") {
    for (const FrameGenType type : Types) {
        INFO("type " << FrameGenTypeName(type));
        CHECK(FrameGenTypeSupported(type) == Available);
        CHECK(ClassifyPresentFrameGen(false, type) == PresentFrameGenAction::Off);
        CHECK(ClassifyPresentFrameGen(true, type) ==
              (Available ? PresentFrameGenAction::Interpolate : PresentFrameGenAction::NotApplied));
        CHECK(PresentFrameNeedsStorage(false, false, type) == false);
        CHECK(PresentFrameNeedsStorage(true, false, type) == true);
        CHECK(PresentFrameNeedsStorage(false, true, type) == FrameGenTypeSupported(type));
        CHECK(PresentFrameNeedsStorage(true, true, type) == true);
    }
    CHECK(ClassifyPresentFrameGen(true, static_cast<FrameGenType>(7)) ==
          PresentFrameGenAction::NotApplied);
    CHECK(ClassifyPresentFrameGen(false, static_cast<FrameGenType>(7)) ==
          PresentFrameGenAction::Off);
}

TEST_CASE("NVN frame gen: type names cover both backends", "[nvn][frame-gen]") {
    CHECK(std::string_view{FrameGenTypeName(FrameGenType::Lsfg)} == "Lsfg");
    CHECK(std::string_view{FrameGenTypeName(FrameGenType::Fsr3)} == "Fsr3");
    CHECK(std::string_view{FrameGenTypeName(static_cast<FrameGenType>(99))} == "unknown");
}

TEST_CASE("NVN frame gen: the not-applied warning fires once per type", "[nvn][frame-gen]") {
    NotAppliedWarning warning;
    CHECK(warning.ShouldWarn(FrameGenType::Lsfg));
    CHECK_FALSE(warning.ShouldWarn(FrameGenType::Lsfg));
    CHECK_FALSE(warning.ShouldWarn(FrameGenType::Lsfg));
    CHECK(warning.ShouldWarn(FrameGenType::Fsr3));
    CHECK_FALSE(warning.ShouldWarn(FrameGenType::Fsr3));
    CHECK(warning.ShouldWarn(FrameGenType::Lsfg));
    CHECK_FALSE(warning.ShouldWarn(FrameGenType::Lsfg));
}

#ifdef HAS_LSFG

namespace {

constexpr u32 FRAME_WIDTH = 256;
constexpr u32 FRAME_HEIGHT = 128;
constexpr u32 BAR_WIDTH = 48;
constexpr u32 BAR_STEP = 8;

class FrameGenRig {
public:
    explicit FrameGenRig(NvnTest::HeadlessVulkan& vulkan_)
        : vulkan{vulkan_}, device{*vulkan.device}, allocator{device},
          pool{device.GetLogical().CreateCommandPool({
              .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
              .pNext = nullptr,
              .flags = 0,
              .queueFamilyIndex = device.GetGraphicsFamily(),
          })},
          buffer{allocator.CreateBuffer(
              {
                  .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                  .pNext = nullptr,
                  .flags = 0,
                  .size = FRAME_WIDTH * FRAME_HEIGHT * 4,
                  .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                  .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                  .queueFamilyIndexCount = 0,
                  .pQueueFamilyIndices = nullptr,
              },
              Vulkan::MemoryUsage::Download)} {}

    [[nodiscard]] Vulkan::Frame MakeFrame(u32 index, bool storage = true) const {
        Vulkan::Frame frame{};
        frame.width = FRAME_WIDTH;
        frame.height = FRAME_HEIGHT;
        frame.index = index;
        frame.format = VK_FORMAT_R8G8B8A8_UNORM;
        frame.image = allocator.CreateImage({
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = frame.format,
            .extent = {FRAME_WIDTH, FRAME_HEIGHT, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        });
        if (storage) {
            frame.storage_view =
                Vulkan::CreateWrappedImageView(device, frame.image, frame.format);
        }
        return frame;
    }

    void Draw(const Vulkan::Frame& frame, u32 bar_x) {
        const auto bytes = buffer.Mapped();
        for (u32 y = 0; y < FRAME_HEIGHT; ++y) {
            for (u32 x = 0; x < FRAME_WIDTH; ++x) {
                const bool bar = x >= bar_x && x < bar_x + BAR_WIDTH;
                u8* const pixel = bytes.data() + (y * FRAME_WIDTH + x) * 4;
                pixel[0] = pixel[1] = pixel[2] = bar ? 230 : 25;
                pixel[3] = 255;
            }
        }
        buffer.Flush();
        Run([&](Vulkan::vk::CommandBuffer cmdbuf) {
            Barrier(cmdbuf, *frame.image, VK_IMAGE_LAYOUT_UNDEFINED);
            cmdbuf.CopyBufferToImage(*buffer, *frame.image, VK_IMAGE_LAYOUT_GENERAL, Region());
            Barrier(cmdbuf, *frame.image, VK_IMAGE_LAYOUT_GENERAL);
        });
    }

    [[nodiscard]] std::vector<u8> Row(const Vulkan::Frame& frame) {
        Run([&](Vulkan::vk::CommandBuffer cmdbuf) {
            Barrier(cmdbuf, *frame.image, VK_IMAGE_LAYOUT_GENERAL);
            cmdbuf.CopyImageToBuffer(*frame.image, VK_IMAGE_LAYOUT_GENERAL, *buffer, Region());
            Barrier(cmdbuf, *frame.image, VK_IMAGE_LAYOUT_GENERAL);
        });
        buffer.Invalidate();
        const auto bytes = buffer.Mapped();
        std::vector<u8> row(FRAME_WIDTH);
        for (u32 x = 0; x < FRAME_WIDTH; ++x) {
            row[x] = bytes[((FRAME_HEIGHT / 2) * FRAME_WIDTH + x) * 4];
        }
        return row;
    }

    void Run(const std::function<void(Vulkan::vk::CommandBuffer)>& record) {
        const auto buffers = pool.Allocate(1);
        const VkCommandBuffer handle = buffers[0];
        const Vulkan::vk::CommandBuffer cmdbuf{handle, device.GetDispatchLoader()};
        cmdbuf.Begin({
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        });
        record(cmdbuf);
        cmdbuf.End();
        const auto fence = device.GetLogical().CreateFence({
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
            .pCommandBuffers = &handle,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        {
            std::scoped_lock lock{vulkan.submit_mutex};
            REQUIRE(device.GetGraphicsQueue().Submit(submit, *fence) == VK_SUCCESS);
        }
        REQUIRE(fence.Wait() == VK_SUCCESS);
    }

    NvnTest::HeadlessVulkan& vulkan;
    const Vulkan::Device& device;
    mutable Vulkan::MemoryAllocator allocator;

private:
    [[nodiscard]] static VkBufferImageCopy Region() {
        return {
            .bufferOffset = 0,
            .bufferRowLength = 0,
            .bufferImageHeight = 0,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageOffset = {0, 0, 0},
            .imageExtent = {FRAME_WIDTH, FRAME_HEIGHT, 1},
        };
    }

    static void Barrier(Vulkan::vk::CommandBuffer cmdbuf, VkImage image, VkImageLayout from) {
        cmdbuf.PipelineBarrier(
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0,
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                .oldLayout = from,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            });
    }

    Vulkan::vk::CommandPool pool;
    Vulkan::vk::Buffer buffer;
};

f64 BarCentre(const std::vector<u8>& row) {
    f64 weight = 0.0;
    f64 sum = 0.0;
    for (size_t x = 0; x < row.size(); ++x) {
        const f64 value = std::max(0.0, static_cast<f64>(row[x]) - 30.0);
        weight += value;
        sum += value * static_cast<f64>(x);
    }
    return weight > 0.0 ? sum / weight : -1.0;
}

struct SavedFrameGenSettings {
    bool enabled{Settings::values.frame_gen.GetValue()};
    FrameGenType type{Settings::values.frame_gen_type.GetValue()};
    u32 multiplier{Settings::values.frame_gen_multiplier.GetValue()};
    u32 target_rate{Settings::values.frame_gen_target_rate.GetValue()};

    ~SavedFrameGenSettings() {
        Settings::values.frame_gen.SetValue(enabled);
        Settings::values.frame_gen_type.SetValue(type);
        Settings::values.frame_gen_multiplier.SetValue(multiplier);
        Settings::values.frame_gen_target_rate.SetValue(target_rate);
    }
};

}

TEST_CASE("NVN frame gen: Fsr3 frames show motion between the two presented frames",
          "[nvn][frame-gen]") {
    auto vulkan = NvnTest::MakeHeadlessVulkan();
    if (!vulkan) {
        SKIP("no Vulkan device");
    }
    const VkFormatProperties properties =
        vulkan->device->GetPhysical().GetFormatProperties(VK_FORMAT_R8G8B8A8_UNORM);
    if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) == 0) {
        SKIP("no storage support for the frame format");
    }
    const SavedFrameGenSettings saved;
    Settings::values.frame_gen.SetValue(true);
    Settings::values.frame_gen_type.SetValue(FrameGenType::Fsr3);
    Settings::values.frame_gen_multiplier.SetValue(3);
    Settings::values.frame_gen_target_rate.SetValue(0);

    FrameGenRig rig{*vulkan};
    const Vulkan::Frame frame = rig.MakeFrame(0);
    const Vulkan::Frame plain = rig.MakeFrame(1, false);
    const std::array extras{rig.MakeFrame(2), rig.MakeFrame(3)};
    std::vector<std::shared_ptr<void>> keepalive;
    Vulkan::Nvn::PresentFrameGen frame_gen;

    const auto present = [&](const Vulkan::Frame& presented, size_t capacity) {
        size_t extra = 0;
        rig.Run([&](Vulkan::vk::CommandBuffer cmdbuf) {
            const PresentRecording recording{.cmdbuf = cmdbuf, .keepalive = &keepalive};
            extra = frame_gen.Process(rig.device, rig.allocator, presented,
                                      {FRAME_WIDTH, FRAME_HEIGHT}, recording, capacity);
            for (size_t generation = 0; generation < extra; ++generation) {
                frame_gen.GenerateInto(rig.device, recording, extras[generation], generation);
            }
        });
        return extra;
    };

    u32 bar_x = 16;
    size_t generated = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
    while (generated == 0 && std::chrono::steady_clock::now() < deadline) {
        bar_x = bar_x + BAR_STEP + BAR_WIDTH + 16 > FRAME_WIDTH ? 16 : bar_x + BAR_STEP;
        rig.Draw(frame, bar_x);
        generated = present(frame, extras.size());
        if (generated != 0 && bar_x == 16) {
            generated = 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    REQUIRE(generated == 2);
    REQUIRE_FALSE(keepalive.empty());

    const f64 current = BarCentre(rig.Row(frame));
    const f64 first = BarCentre(rig.Row(extras[0]));
    const f64 second = BarCentre(rig.Row(extras[1]));
    INFO("previous " << current - BAR_STEP << " first " << first << " second " << second
                     << " current " << current);
    CHECK(first > current - BAR_STEP + 0.5);
    CHECK(second > first + 0.5);
    CHECK(second < current - 0.5);

    CHECK(present(frame, 0) == 0);
    CHECK(present(plain, extras.size()) == 0);
    Settings::values.frame_gen.SetValue(false);
    keepalive.clear();
    CHECK(present(frame, extras.size()) == 0);
    CHECK(keepalive.empty());
}

#endif
