// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include "common/logging.h"
#include "common/settings.h"
#include "common/thread.h"
#include "video_core/renderer_vulkan/nvn/nvn_present_chain.h"
#include "video_core/renderer_vulkan/present/fxaa.h"
#include "video_core/renderer_vulkan/present/smaa.h"
#include "video_core/renderer_vulkan/present/util.h"
#include "video_core/vulkan_common/vulkan_device.h"

#ifdef HAS_RESHADE
#include "video_core/post_processing/fx_chain.h"
#include "video_core/renderer_vulkan/present/post_process.h"
#else
namespace Vulkan {
class PostProcessChain {};
}
#endif

namespace Vulkan::Nvn {
namespace {

constexpr VkPipelineStageFlags ALL_STAGES = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
constexpr u32 SETTLED_PRESENTS = 30;
constexpr VkAccessFlags ALL_ACCESS = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;

void ImageBarrier(vk::CommandBuffer& cmdbuf, VkImage image, VkImageLayout from, VkImageLayout to) {
    cmdbuf.PipelineBarrier(ALL_STAGES, ALL_STAGES, 0,
                           VkImageMemoryBarrier{
                               .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                               .pNext = nullptr,
                               .srcAccessMask = ALL_ACCESS,
                               .dstAccessMask = ALL_ACCESS,
                               .oldLayout = from,
                               .newLayout = to,
                               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .image = image,
                               .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                           });
}

void BlitPicture(vk::CommandBuffer& cmdbuf, VkImage source, VkExtent2D source_extent,
                 VkImage destination, VkExtent2D extent, bool flip_y) {
    const s32 source_right = static_cast<s32>(source_extent.width);
    const s32 source_bottom = static_cast<s32>(source_extent.height);
    const bool same_size =
        source_extent.width == extent.width && source_extent.height == extent.height;
    const VkImageBlit blit{
        .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .srcOffsets = {{0, flip_y ? source_bottom : 0, 0},
                       {source_right, flip_y ? 0 : source_bottom, 1}},
        .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .dstOffsets = {{0, 0, 0},
                       {static_cast<s32>(extent.width), static_cast<s32>(extent.height), 1}},
    };
    cmdbuf.BlitImage(source, VK_IMAGE_LAYOUT_GENERAL, destination,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, blit,
                     same_size ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
}

}

u64 RequestedPostGeneration() {
#ifdef HAS_RESHADE
    if (!Settings::values.post_shader_enabled.GetValue()) {
        return 0;
    }
    const auto snapshot = VideoCore::FxChain::Instance().Snapshot();
    return snapshot.entries.empty() ? 0 : snapshot.generation + 1;
#else
    return 0;
#endif
}

PresentChain::PresentChain(const Device& device_, MemoryAllocator& allocator_)
    : device{device_}, allocator{allocator_} {}

PresentChain::~PresentChain() = default;

bool PresentChain::FormatsUsable(const PresentPassRequest& request) const {
    const auto supported = [this](VkFormat format, VkFormatFeatureFlags features) {
        return device.IsFormatSupported(format, features, FormatType::Optimal);
    };
    if (!supported(request.raw_format, VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) {
        return false;
    }
    return !request.NeedsSrgbPicture() ||
           (supported(request.raw_format, VK_FORMAT_FEATURE_BLIT_DST_BIT) &&
            supported(request.texture_format, VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT));
}

PresentChain::Picture PresentChain::CreatePicture(VkFormat format, VkExtent2D extent) const {
    Picture picture;
    picture.image = allocator.CreateImage({
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .extent = {extent.width, extent.height, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    });
    picture.view = CreateWrappedImageView(device, picture.image, format);
    return picture;
}

void PresentChain::BuildPasses(const PresentPassRequest& request) {
    const bool same_size = current.width == request.width && current.height == request.height;
    const bool same_pictures = same_size && current.raw_format == request.raw_format &&
                               current.texture_format == request.texture_format &&
                               current.srgb_frame == request.srgb_frame &&
                               current.flip_y == request.flip_y;
    const bool same_aa = same_size && current.anti_aliasing == request.anti_aliasing;
    current = request;
    if (!same_pictures) {
        pictures.reset();
    }
    if (!same_aa) {
        fxaa.reset();
        smaa.reset();
    }
    const VkExtent2D extent{request.width, request.height};
    if (!fxaa && request.anti_aliasing == Settings::AntiAliasing::Fxaa) {
        fxaa = std::make_shared<FXAA>(device, allocator, 1, extent,
                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    } else if (!smaa && request.anti_aliasing == Settings::AntiAliasing::Smaa) {
        smaa = std::make_shared<SMAA>(device, allocator, 1, extent,
                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    }
    UpdatePostProcess(request);
    if (!pictures && (fxaa || smaa || post)) {
        auto created = std::make_shared<Pictures>();
        created->input = CreatePicture(request.raw_format, extent);
        if (request.flip_y && device.IsFormatSupported(request.raw_format,
                                                       VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                                           VK_FORMAT_FEATURE_BLIT_DST_BIT,
                                                       FormatType::Optimal)) {
            created->upright = CreatePicture(request.raw_format, extent);
        }
        if (request.NeedsSrgbPicture()) {
            created->srgb = CreatePicture(request.texture_format, extent);
        }
        pictures = std::move(created);
    }
}

void PresentChain::UpdatePostProcess(const PresentPassRequest& request) {
#ifdef HAS_RESHADE
    if (request.post_generation == 0) {
        post.reset();
        post_input.reset();
        post_target = {};
        wanted_target = {};
        if (post_build.valid() && !IsBuilding()) {
            post_build = {};
        }
        return;
    }
    const PostTarget wanted{{request.width, request.height}, request.post_generation};
    settled_presents =
        wanted.Matches(wanted_target) ? std::min(settled_presents + 1, SETTLED_PRESENTS) : 0;
    wanted_target = wanted;
    if (post_build.valid() && !IsBuilding()) {
        auto finished = std::move(post_build);
        post.reset();
        post_input.reset();
        post_target = build_target;
        try {
            auto built = finished.get();
            post = built->Empty() ? nullptr : std::move(built);
        } catch (const std::exception& exception) {
            LOG_WARNING(Render_Vulkan, "[nvn] post-processing unavailable: {}", exception.what());
        }
    }
    if (post_build.valid() || wanted.Matches(post_target)) {
        return;
    }
    if (wanted.generation == post_target.generation &&
        (!post || settled_presents < SETTLED_PRESENTS)) {
        return;
    }
    build_target = wanted;
    post_build = std::async(
        std::launch::async,
        [this, extent = wanted.extent] {
            Common::SetCurrentThreadName("NvnPostInit");
            return std::make_shared<PostProcessChain>(device, allocator, 1, extent,
                                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        });
#endif
}

bool PresentChain::IsBuilding() const {
    return post_build.valid() &&
           post_build.wait_for(std::chrono::seconds{0}) != std::future_status::ready;
}

bool PresentChain::Prepare(const PresentPassRequest& request) {
    if (!request.WantsPasses() || request.width == 0 || request.height == 0 || failed == request) {
        return false;
    }
    failed.reset();
    try {
        if (!FormatsUsable(request)) {
            failed = request;
            LOG_WARNING(Render_Vulkan,
                        "[nvn] anti-aliasing and post-processing cannot read format {}",
                        static_cast<u32>(request.raw_format));
            return false;
        }
        const bool changed = current != request;
        BuildPasses(request);
        if (changed) {
            LOG_INFO(Render_Vulkan,
                     "[nvn] present passes {}x{}: anti-aliasing {}, post-processing {}",
                     request.width, request.height, static_cast<u32>(request.anti_aliasing),
                     request.post_generation != 0);
        }
    } catch (const std::exception& exception) {
        failed = request;
        current = {};
        pictures.reset();
        fxaa.reset();
        smaa.reset();
        post.reset();
        post_input.reset();
        post_target = {};
        LOG_WARNING(Render_Vulkan, "[nvn] anti-aliasing and post-processing unavailable: {}",
                    exception.what());
        return false;
    }
    return fxaa || smaa || post;
}

bool PresentChain::RecordPostProcess(vk::CommandBuffer& cmdbuf, VkFormat format,
                                     PresentPicture& picture,
                                     std::vector<std::shared_ptr<void>>& keepalive) {
#ifdef HAS_RESHADE
    const VkExtent2D extent = post_target.extent;
    if (extent.width != picture.width || extent.height != picture.height) {
        if (!device.IsFormatSupported(format,
                                      VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                          VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT,
                                      FormatType::Optimal)) {
            return false;
        }
        if (!post_input) {
            post_input = std::make_shared<Picture>(
                CreatePicture(VK_FORMAT_R16G16B16A16_SFLOAT, extent));
        }
        const VkImage resized = *post_input->image;
        ImageBarrier(cmdbuf, picture.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        ImageBarrier(cmdbuf, resized, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        BlitPicture(cmdbuf, picture.image, {picture.width, picture.height}, resized, extent, false);
        ImageBarrier(cmdbuf, resized, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_GENERAL);
        keepalive.push_back(post_input);
        picture.image = resized;
        picture.view = *post_input->view;
        picture.width = extent.width;
        picture.height = extent.height;
    }
    post->Record(device, allocator, cmdbuf, &picture.image, &picture.view, keepalive);
    picture.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    keepalive.push_back(post);
    return true;
#else
    return false;
#endif
}

PresentPicture PresentChain::Record(vk::CommandBuffer cmdbuf, VkImage source, u32 crop_x, u32 crop_y,
                                    std::vector<std::shared_ptr<void>>& keepalive) {
    keepalive.push_back(pictures);
    const VkExtent2D extent{current.width, current.height};
    const VkImage input = *pictures->input.image;
    ImageBarrier(cmdbuf, input, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    cmdbuf.CopyImage(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, input,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VkImageCopy{
                         .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                         .srcOffset = {static_cast<s32>(crop_x), static_cast<s32>(crop_y), 0},
                         .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                         .dstOffset = {0, 0, 0},
                         .extent = {current.width, current.height, 1},
                     });
    ImageBarrier(cmdbuf, input, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);

    VkImage image = input;
    VkImageView view = *pictures->input.view;
    bool flip_y = current.flip_y;
    if (pictures->upright.image) {
        const VkImage upright = *pictures->upright.image;
        ImageBarrier(cmdbuf, upright, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        BlitPicture(cmdbuf, input, extent, upright, extent, flip_y);
        ImageBarrier(cmdbuf, upright, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_GENERAL);
        image = upright;
        view = *pictures->upright.view;
        flip_y = false;
    }

    const VkImage raw_image = image;
    if (fxaa) {
        fxaa->Record(device, cmdbuf, &image, &view, keepalive);
        keepalive.push_back(fxaa);
    }
    if (smaa) {
        smaa->Record(device, cmdbuf, &image, &view, keepalive);
        keepalive.push_back(smaa);
    }
    PresentPicture picture{
        .image = image,
        .view = view,
        .format = image == raw_image ? current.raw_format : VK_FORMAT_R16G16B16A16_SFLOAT,
        .width = current.width,
        .height = current.height,
        .flip_y = flip_y,
    };
    const bool post_applied =
        post && RecordPostProcess(cmdbuf, picture.format, picture, keepalive);
    image = picture.image;
    if (current.NeedsSrgbPicture()) {
        ImageBarrier(cmdbuf, image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        if (post_applied || image != raw_image) {
            ImageBarrier(cmdbuf, raw_image, VK_IMAGE_LAYOUT_UNDEFINED,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            BlitPicture(cmdbuf, image, {picture.width, picture.height}, raw_image, extent, false);
            ImageBarrier(cmdbuf, raw_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_GENERAL);
        }
        const VkImage srgb = *pictures->srgb.image;
        ImageBarrier(cmdbuf, srgb, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        cmdbuf.CopyImage(raw_image, VK_IMAGE_LAYOUT_GENERAL, srgb,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VkImageCopy{
                             .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                             .srcOffset = {0, 0, 0},
                             .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                             .dstOffset = {0, 0, 0},
                             .extent = {current.width, current.height, 1},
                         });
        ImageBarrier(cmdbuf, srgb, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
        picture.image = srgb;
        picture.view = *pictures->srgb.view;
        picture.format = current.texture_format;
        picture.width = current.width;
        picture.height = current.height;
    }
    return picture;
}

}
