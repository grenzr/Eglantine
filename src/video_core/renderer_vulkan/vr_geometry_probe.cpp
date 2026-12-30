// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <fmt/format.h>
#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/switches.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_frame_dump.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vr_geometry_probe.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace VideoCommon::VR {

std::string DumpDir() {
    std::string dir;
    if (const char* const env = Common::Switch::Get("EDEN_VR_DUMP_DIR"); env != nullptr && *env != '\0') {
        dir = env;
    } else {
        dir = Common::FS::PathToUTF8String(
            Common::FS::GetEdenPath(Common::FS::EdenPath::DumpDir) / "vr-dump");
    }
    std::replace(dir.begin(), dir.end(), '\\', '/');
    while (dir.size() > 1 && dir.back() == '/') {
        dir.pop_back();
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(dir), ec);
    return dir;
}

} // namespace VideoCommon::VR

namespace Vulkan {

GeometryStereoProbe::GeometryStereoProbe(const Device& device_, MemoryAllocator& allocator_,
                                         Scheduler& scheduler_, TextureCacheRuntime& runtime_)
    : device{device_}, allocator{allocator_}, scheduler{scheduler_}, runtime{runtime_},
      storage{device_, allocator_, scheduler_}, images{device_, allocator_, scheduler_} {}

void GeometryStereoProbe::BeginFrame(bool capturing) {
    // Eyes sample last frame's canonical images as history; their camera is what the guest's own
    // render used: the original game camera unless that render was the left eye.
    history_offset = canonical_rendered ? canonical_offset : VideoCommon::VR::CameraOffset{};
    history_frustum = canonical_rendered ? canonical_frustum : VideoCommon::VR::EyeFrustum{};
    settings = VideoCommon::VR::geometry_probe.Snapshot();
    if (!settings.reuse_images) {
        // Only completed images live in idle slots. Checked-out images keep their own owners.
        image_pool.clear();
        image_pool_bytes = 0;
        VideoCommon::VR::geometry_probe.image_pool_bytes.store(0);
    }
    // A connected headset's own per-eye frustums win over the single diagnostic stereo_fov.
    const auto headset = VideoCommon::VR::geometry_probe.HeadsetFrustums();
    headset_ready = VideoCommon::VR::LiveFrustumsReady(settings, headset);
    if (settings.continuous && (!was_continuous || live_frame_limit != settings.live_frame_limit)) {
        live_frame_limit = settings.live_frame_limit;
        live_frames_remaining = settings.live_frame_limit;
    }
    was_continuous = settings.continuous;
    if (!settings.continuous && stereo_present.continuous) {
        ReleasePresented();
    }
    for (size_t eye = 0; eye < 2; ++eye) {
        eye_frustum[eye] = headset[0].valid && headset[1].valid ? headset[eye] : settings.fov;
    }
    if (!(headset[0].valid && headset[1].valid) && settings.bench) {
        // Headset lenses are mirror images; the bench gives the right eye the mirrored frustum.
        eye_frustum[1] = VideoCommon::VR::MirrorFrustum(settings.fov);
    }
    VideoCommon::VR::camera_override.SetDetect(settings.enabled);
    camera_target = next_camera_target;
    next_camera_target = {};
    next_camera_pixels = 0;
    has_draw_clear = false;
    mirrored_clears = 0;
    progress_serial = 0;
    display_extent = {};
    ui_prerender_seen = false;
    canonical_camera_draws = unsafe_skips = 0;
    transformed_draws = unchanged_draws = transform_skips = {};
    bank_draws = {};
    screen_lens_draws = inverse_camera_draws = camera_form_draws = {};
    ui_camera_draws = {};
    ++frame;
    draws = skipped = 0;
    canonical_left_frame = VideoCommon::VR::UseCanonicalLeft(
        settings, Rendering(capturing), camera_target[0] != VK_NULL_HANDLE);
    canonical_rendered = canonical_left_frame;
    if (canonical_left_frame) {
        // The canonical render draws from the frame's first upload, before any eye target exists.
        frame_base = settings.mount;
        VideoCommon::VR::camera_override.ActiveOffset(frame_base);
        frame_poses = VideoCommon::VR::geometry_probe.HeadsetPoses();
        canonical_offset = EyeOffset(0);
        canonical_frustum = eye_frustum[0];
    }
}

bool GeometryStereoProbe::Matches(const Framebuffer& source) const {
    return num_images != 0 && source.NumImages() == num_images &&
           source.RenderPassKeyBase() == source_key && source.RenderArea().width == extent.width &&
           source.RenderArea().height == extent.height && source.Images() == source_images;
}

void GeometryStereoProbe::WaitForImages() {
    const auto start = std::chrono::steady_clock::now();
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Finish();
    auto& control = VideoCommon::VR::geometry_probe;
    control.wait_calls.fetch_add(1, std::memory_order_relaxed);
    control.wait_us.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(
                                  std::chrono::steady_clock::now() - start).count(),
                              std::memory_order_relaxed);
}

void GeometryStereoProbe::Destroy() {
    if (num_images == 0) {
        return;
    }
    WaitForImages();
    ClearWorkingAfterWait();
}

vk::Image GeometryStereoProbe::AcquireImage(const VkImageCreateInfo& info) {
    auto& control = VideoCommon::VR::geometry_probe;
    const bool reusable = settings.reuse_images && info.pNext == nullptr &&
        info.sharingMode == VK_SHARING_MODE_EXCLUSIVE && info.queueFamilyIndexCount == 0;
    const auto same = [&](const PooledImage& p) {
        const auto& i = p.info;
        return p.idle && i.flags == info.flags && i.imageType == info.imageType &&
            i.format == info.format && i.extent.width == info.extent.width &&
            i.extent.height == info.extent.height && i.extent.depth == info.extent.depth &&
            i.mipLevels == info.mipLevels && i.arrayLayers == info.arrayLayers &&
            i.samples == info.samples && i.tiling == info.tiling && i.usage == info.usage &&
            i.initialLayout == info.initialLayout;
    };
    if (reusable) {
        const auto found = std::ranges::find_if(image_pool, same);
        if (found != image_pool.end()) {
            control.image_reuses.fetch_add(1, std::memory_order_relaxed);
            return std::move(found->idle);
        }
    }
    auto image = allocator.CreateImage(info);
    control.image_allocations.fetch_add(1, std::memory_order_relaxed);
    if (reusable) {
        const u64 bytes = image.GetMemoryBlock().size;
        constexpr u64 budget = 256ULL * 1024 * 1024;
        if (bytes <= budget) {
            for (auto it = image_pool.begin(); it != image_pool.end() &&
                 (image_pool.size() >= 96 || image_pool_bytes > budget - bytes);) {
                if (it->idle) {
                    image_pool_bytes -= it->bytes;
                    it = image_pool.erase(it);
                } else {
                    ++it;
                }
            }
            if (image_pool.size() < 96 && image_pool_bytes <= budget - bytes) {
                image_pool.push_back({info, *image, {}, bytes});
                image_pool_bytes += bytes;
            }
        }
        control.image_pool_bytes.store(image_pool_bytes, std::memory_order_relaxed);
    }
    return image;
}

void GeometryStereoProbe::RecycleImageAfterWait(vk::Image& image) {
    if (!image) {
        return;
    }
    const auto found = std::ranges::find(image_pool, *image, &PooledImage::handle);
    if (settings.reuse_images && found != image_pool.end()) {
        found->idle = std::move(image);
    } else {
        image.reset();
    }
}

void GeometryStereoProbe::ClearWorkingAfterWait() {
    storage.ClearAfterWait();
    images.ClearAfterWait();
    post_target = final_post_target = nullptr;
    // A later target may borrow an earlier target's depth image. Drop every view first.
    for (auto& target : post_targets) {
        for (auto& eye : target->eyes) {
            eye.framebuffer.reset();
            eye.views = {};
        }
    }
    for (auto& target : post_targets) {
        for (auto& eye : target->eyes) {
            for (auto& image : eye.images) {
                RecycleImageAfterWait(image);
            }
        }
    }
    post_targets.clear();
    post_draws = post_bytes = 0;
    for (auto& eye : eyes) {
        eye.framebuffer.reset();
        eye.views = {};
        for (auto& image : eye.images) {
            RecycleImageAfterWait(image);
        }
    }
    num_images = 0;
    extent = {};
    source_images = {};
    eye_clear_pending = {};
}

void GeometryStereoProbe::ReleasePresented() {
    if (!have_presented) {
        return;
    }
    // The headset blit is ordered before this point on the same queue.
    WaitForImages();
    ReleasePresentedAfterWait();
}

void GeometryStereoProbe::ReleasePresentedAfterWait() {
    for (auto& image : presented) {
        RecycleImageAfterWait(image);
    }
    stereo_present = {};
    have_presented = false;
}

void GeometryStereoProbe::NoteCameraTarget(const Framebuffer& source) {
    const auto area = source.RenderArea();
    const u64 pixels = u64{area.width} * area.height;
    if (pixels > next_camera_pixels &&
        VideoCommon::VR::IsGeometryProbeTarget(area.width, area.height, source.NumColorBuffers(),
            source.NumImages(),
            source.RenderPassKeyBase().depth_format != VideoCore::Surface::PixelFormat::Invalid)) {
        next_camera_pixels = pixels;
        next_camera_target = source.Images();
    }
}

void GeometryStereoProbe::CaptureDeferredClear(const Framebuffer& source) {
    has_draw_clear = settings.replay_clears && scheduler.GetDeferredClear(&source, draw_clear);
}

void GeometryStereoProbe::RequestEyeRenderpass(size_t eye) {
    if (eye_clear_pending[eye]) {
        Scheduler::RenderPassClear clear{};
        for (u32 slot = 0; slot < 8; ++slot) {
            if (source_key.color_formats[slot] != VideoCore::Surface::PixelFormat::Invalid) {
                clear.color_clear_mask |= 1u << slot;
            }
        }
        clear.depth_stencil = !settings.canonical_seed &&
                              source_key.depth_format != VideoCore::Surface::PixelFormat::Invalid;
        clear.depth_stencil_value.depthStencil = {1.0f, 0};
        if (has_draw_clear) {
            // A cleared seed means "no canonical image", not guessed clear values. Preserve the
            // game's actual color/depth clear wherever FrameDumpPass deferred one.
            clear.color_values = draw_clear.color_values;
            if (draw_clear.depth_stencil) {
                clear.depth_stencil_value = draw_clear.depth_stencil_value;
            }
        }
        scheduler.RequestRenderpass(EyeFramebuffer(eye), clear);
        eye_clear_pending[eye] = false;
        return;
    }
    if (has_draw_clear) {
        if (eye == 0) {
            ++mirrored_clears;
        }
        scheduler.RequestRenderpass(EyeFramebuffer(eye), draw_clear);
    } else {
        scheduler.RequestRenderpass(EyeFramebuffer(eye));
    }
}

bool GeometryStereoProbe::Prepare(const Framebuffer& source, bool camera_draw) {
    post_target = nullptr;
    if (!settings.enabled) {
        return false;
    }
    if (!camera_draw) {
        // Other draws only join a pair already started, or start it on the target the camera
        // drew to last frame, so that the eyes begin from the target's cleared state.
        if (num_images != 0) {
            return Matches(source);
        }
        if (camera_target[0] == VK_NULL_HANDLE || source.Images() != camera_target) {
            return false;
        }
    }
    const auto& key = source.RenderPassKeyBase();
    const auto area = source.RenderArea();
    const u32 colors = source.NumColorBuffers();
    if (u64{area.width} * area.height > best_pixels) {
        best_pixels = u64{area.width} * area.height;
        best_area = area.width;
        best_height_hint = area.height;
        best_colors = source.NumColorBuffers();
        best_images = source.NumImages();
        best_samples = static_cast<u32>(source.Samples());
        best_resolve = key.resolve_color || key.resolve_depth_stencil;
        best_rescaled = source.IsRescaled();
        best_format = static_cast<u32>(key.color_formats[0]);
    }
    if (!VideoCommon::VR::IsGeometryProbeTarget(area.width, area.height, colors,
            source.NumImages(), key.depth_format != VideoCore::Surface::PixelFormat::Invalid) ||
         source.Samples() != VK_SAMPLE_COUNT_1_BIT || key.resolve_color ||
         key.resolve_depth_stencil) {
        return false;
    }
    // Framebuffer attachments are the colour slots in order, then depth/stencil.
    std::array<VideoCore::Surface::PixelFormat, 9> image_formats{};
    u32 color_slot{};
    for (u32 slot = 0; slot < 8 && color_slot < colors; ++slot) {
        if (key.color_formats[slot] == VideoCore::Surface::PixelFormat::Invalid) {
            continue;
        }
        image_formats[color_slot++] = key.color_formats[slot];
    }
    if (color_slot != colors) {
        return false;
    }
    for (u32 i = colors; i < source.NumImages(); ++i) {
        image_formats[i] = key.depth_format;
    }
    for (u32 i = 0; i < source.NumImages(); ++i) {
        if (image_formats[i] == VideoCore::Surface::PixelFormat::Invalid) {
            return false;
        }
    }
    if (num_images != 0) {
        if (Matches(source)) {
            return true;
        }
        // Keep the largest suitable target: the main geometry pass draws the scene.
        if (u64{area.width} * area.height <= u64{extent.width} * extent.height) {
            return false;
        }
        Destroy();
    }
    for (u32 i = 0; i < source.NumImages(); ++i) {
        const auto& range = source.ImageRanges()[i];
        if (range.baseMipLevel != 0 || range.levelCount != 1 || range.baseArrayLayer != 0 ||
            range.layerCount != 1) {
            return false;
        }
    }
    extent = area;
    if (!canonical_left_frame) {
        frame_base = settings.mount;
        VideoCommon::VR::camera_override.ActiveOffset(frame_base);
        frame_poses = VideoCommon::VR::geometry_probe.HeadsetPoses();
    }
    source_images = source.Images();
    source_key = key;
    num_images = source.NumImages();
    const bool clear_seed = !settings.canonical_seed || settings.clear_seed_color;
    eye_clear_pending = {clear_seed, clear_seed};
    scheduler.RequestOutsideRenderPassOperationContext();
    for (auto& eye : eyes) {
        std::array<VkImage, 9> handles{};
        std::array<VkImageView, 9> views{};
        for (u32 i = 0; i < num_images; ++i) {
            const auto range = source.ImageRanges()[i];
            const bool color = (range.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
            const auto format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true,
                image_formats[i]).format;
            eye.images[i] = AcquireImage(VkImageCreateInfo{
                .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                .imageType = VK_IMAGE_TYPE_2D,
                .format = format,
                .extent = {extent.width, extent.height, 1},
                .mipLevels = 1,
                .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .tiling = VK_IMAGE_TILING_OPTIMAL,
                 .usage = VkImageUsageFlags{VK_IMAGE_USAGE_TRANSFER_SRC_BIT} | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                          VK_IMAGE_USAGE_SAMPLED_BIT |
                         (color ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT :
                                  VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT),
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            });
            handles[i] = *eye.images[i];
            eye.views[i] = device.GetLogical().CreateImageView(VkImageViewCreateInfo{
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = handles[i],
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = format,
                .components = {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                               VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY},
                .subresourceRange = range,
            });
            views[i] = *eye.views[i];
            const VkImage src = source_images[i], dst = handles[i];
            const VkExtent3D copy_extent{extent.width, extent.height, 1};
            scheduler.Record([src, dst, range, copy_extent,
                              seed = settings.canonical_seed](vk::CommandBuffer command) {
                    const std::array barriers{
                        VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, src, range},
                        VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                            0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                            VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED,
                            VK_QUEUE_FAMILY_IGNORED, dst, range}};
                    command.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, nullptr, nullptr, barriers);
                    if (seed) {
                        for (VkImageAspectFlags aspect : {VK_IMAGE_ASPECT_COLOR_BIT,
                                 VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
                            if ((range.aspectMask & aspect) == 0) {
                                continue;
                            }
                            const VkImageCopy copy{
                                .srcSubresource = {aspect, 0, 0, 1},
                                .dstSubresource = {aspect, 0, 0, 1}, .extent = copy_extent};
                            command.CopyImage(src, VK_IMAGE_LAYOUT_GENERAL, dst,
                                              VK_IMAGE_LAYOUT_GENERAL, copy);
                        }
                    }
                    auto after = barriers;
                    after[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                    after[0].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                    after[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    after[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                    after[1].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                    command.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, nullptr, nullptr, after);
                });
        }
        eye.framebuffer = std::make_unique<Framebuffer>(runtime, source,
            std::span<const VkImage>{handles.data(), num_images},
            std::span<const VkImageView>{views.data(), num_images});
    }
    for (u32 i = 0; i < num_images; ++i) {
        const auto format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true,
                                                       image_formats[i]).format;
        images.Register(source_images[i], {*eyes[0].images[i], *eyes[1].images[i]}, format,
                        extent, image_formats[i]);
    }
    return true;
}

void GeometryStereoProbe::ResolveUiBackground(PostTarget& target) {
    if (!target.skip_initial_pass) {
        return;
    }
    target.skip_initial_pass = false;
    if (target.colors != 1 || !target.eyes[0].images[0] || !target.eyes[1].images[0]) {
        return;
    }
    for (size_t eye = 0; eye < 2; ++eye) {
        std::array<float, 4> p;
        if (!VideoCommon::VR::ProjectionTerms(eye_frustum[eye], p)) {
            continue;
        }
        const float centre_x = -p[1] - p[0] * UiEyeX(eye) / VideoCommon::VR::UiPanelDistance;
        const float centre_y = -p[3];
        const float scale_x = p[0] * VideoCommon::VR::UiPanelHalfWidth / VideoCommon::VR::UiPanelDistance;
        const float scale_y = p[2] * VideoCommon::VR::UiPanelHalfHeight / VideoCommon::VR::UiPanelDistance;
        const auto clamp_x = [&](float ndc) {
            return static_cast<int32_t>(std::lround(std::clamp(
                (ndc + 1) * .5f * target.extent.width, 0.0f,
                static_cast<float>(target.extent.width))));
        };
        const auto clamp_y = [&](float ndc) {
            return static_cast<int32_t>(std::lround(std::clamp(
                (1 - ndc) * .5f * target.extent.height, 0.0f,
                static_cast<float>(target.extent.height))));
        };
        const VkOffset3D dst0{clamp_x(centre_x - scale_x), clamp_y(centre_y + scale_y), 0};
        const VkOffset3D dst1{clamp_x(centre_x + scale_x), clamp_y(centre_y - scale_y), 1};
        const VkImage src = target.source_images[0];
        const VkImage dst = *target.eyes[eye].images[0];
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        scheduler.Record([src, dst, range, dst0, dst1, extent = target.extent](
                             vk::CommandBuffer cmd) {
            const std::array barriers{
                VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, src, range},
                VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                    0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL,
                    VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                    dst, range}};
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, nullptr, nullptr, barriers);
            const VkImageBlit blit{
                {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                {VkOffset3D{0, 0, 0},
                 VkOffset3D{static_cast<int32_t>(extent.width),
                            static_cast<int32_t>(extent.height), 1}},
                {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {dst0, dst1}};
            cmd.BlitImage(src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL,
                          std::span{&blit, 1}, VK_FILTER_LINEAR);
            auto after = barriers;
            after[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            after[0].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            after[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            after[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                0, nullptr, nullptr, after);
        });
    }
}

bool GeometryStereoProbe::PreparePostProcess(const Framebuffer& source, GPUVAddr color_address,
                                             bool allow_ui_bootstrap) {
    if (!settings.replay_postprocess ||
        (num_images == 0 && post_targets.empty() && !allow_ui_bootstrap)) {
        return false;
    }
    for (auto& target : post_targets) {
        if (target->source_images == source.Images() &&
            source.RenderArea().width == target->extent.width &&
            source.RenderArea().height == target->extent.height &&
            source.RenderPassKeyBase() == target->key) {
            post_target = target.get();
            return true;
        }
    }
    const auto& key = source.RenderPassKeyBase();
    const auto area = source.RenderArea();
    const auto& range = source.ImageRanges()[0];
    using namespace VideoCore::Surface;
    const u32 colors = source.NumColorBuffers();
    const auto first_color = std::ranges::find_if(key.color_formats, [](PixelFormat f) {
        return f != PixelFormat::Invalid;
    });
    const auto format = first_color != key.color_formats.end() ? *first_color : PixelFormat::Invalid;
    const bool has_depth = key.depth_format != PixelFormat::Invalid;
    const bool two_color = colors == 2 && key.color_formats[0] == key.color_formats[1];
    const bool aliased_color = two_color && source.Images()[0] == source.Images()[1] &&
        source.ImageRanges()[0].aspectMask == source.ImageRanges()[1].aspectMask;
    const bool array_mask = aliased_color && range.baseArrayLayer == 0 &&
                            source.ImageRanges()[1].baseArrayLayer == 1;
    if (colors == 2) {
        static unsigned traced{};
        if (traced++ < 16) {
            const auto& second_range = source.ImageRanges()[1];
            LOG_INFO(Render_Vulkan,
                "VR mask target: aliased={} enabled={} formats={}/{} images={}/{} "
                "size={}x{} dependent={} known={}/{} samples={} resolve={}/{} depth={} "
                "range0={}/{}/{}/{}/{} range1={}/{}/{}/{}/{} budget={}/{}",
                aliased_color, settings.replay_mask, static_cast<u32>(format),
                static_cast<u32>(key.color_formats[1]), colors, source.NumImages(),
                area.width, area.height, images.HasDependency(),
                images.Contains(source.Images()[0]), images.Contains(source.Images()[1]),
                static_cast<u32>(source.Samples()), key.resolve_color, key.resolve_depth_stencil,
                has_depth, range.aspectMask, range.baseMipLevel, range.levelCount,
                range.baseArrayLayer, range.layerCount, second_range.aspectMask,
                second_range.baseMipLevel, second_range.levelCount, second_range.baseArrayLayer,
                second_range.layerCount, post_targets.size(), post_bytes);
        }
    }
    const bool known_color = colors == 1 && images.Contains(source.Images()[0]);
    // Only the HDR colour pyramid (bloom); small depth/min-max pyramids keep their canonical use.
    const bool hdr_chain = settings.screen_chain && colors == 1 && !has_depth &&
        (format == PixelFormat::R16G16B16A16_FLOAT || format == PixelFormat::B10G11R11_FLOAT);
    const bool ui_bootstrap = allow_ui_bootstrap && settings.retarget_ui && num_images == 0 &&
        post_targets.empty() && format == PixelFormat::B10G11R11_FLOAT &&
        VideoCommon::VR::IsStereoUiBootstrapTarget(area.width, area.height, colors,
                                                   source.NumImages(), has_depth);
    if ((!images.HasDependency() && !known_color && !ui_bootstrap) ||
        !VideoCommon::VR::IsStereoDependencyTarget(area.width, area.height, colors,
                                                    source.NumImages(), has_depth,
                                                    settings.replay_mask && array_mask,
                                                    hdr_chain) ||
        (known_color && images.ReadsImage(source.Images()[0])) ||
        (colors != 0 && ((colors != 1 && images.Contains(source.Images()[0])) ||
                        (colors == 2 && images.Contains(source.Images()[1])) ||
                        format == PixelFormat::Invalid ||
                        GetFormatType(format) != SurfaceType::ColorTexture ||
                        DefaultBlockWidth(format) != 1 || DefaultBlockHeight(format) != 1)) ||
        source.Samples() != VK_SAMPLE_COUNT_1_BIT ||
        key.resolve_color || key.resolve_depth_stencil ||
        range.baseMipLevel != 0 || range.levelCount != 1 || range.baseArrayLayer != 0 ||
        range.layerCount != 1) {
        return false;
    }
    std::array<VkFormat, 3> attachment_formats{};
    std::array<u32, 3> attachment_layers{1, 1, 1};
    u64 needed{};
    for (u32 attachment = 0; attachment < source.NumImages(); ++attachment) {
        const auto& r = source.ImageRanges()[attachment];
        if (r.baseMipLevel != 0 || r.levelCount != 1 ||
            (r.baseArrayLayer != 0 && !(array_mask && attachment == 1)) || r.layerCount != 1) {
            return false;
        }
        attachment_layers[attachment] = array_mask && attachment < colors ? 2u : 1u;
        const auto guest_format = attachment < colors ? format : key.depth_format;
        attachment_formats[attachment] = MaxwellToVK::SurfaceFormat(
            device, FormatType::Optimal, true, guest_format).format;
        if (images.Contains(source.Images()[attachment]) &&
            images.EyeImage(source.Images()[attachment], 0, attachment_formats[attachment], area,
                            attachment_layers[attachment]) ==
                VK_NULL_HANDLE) {
            return false;
        }
        if (!images.Contains(source.Images()[attachment]) && !(aliased_color && attachment == 1)) {
            needed += u64{area.width} * area.height * attachment_layers[attachment] * 2 *
                      (attachment < colors ? BytesPerBlock(format) : 8u);
        }
    }
    if (post_targets.size() >= (settings.screen_chain ? 40u : 20u) ||
        post_bytes + needed > 192ULL * 1024 * 1024) {
        return false;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    // The bootstrap pass is the canonical fullscreen background. A later pass redraws the whole
    // foreground panel. Leaving that first pass out of the eyes prevents a second unremapped map.
    for (auto& existing : post_targets) {
        ResolveUiBackground(*existing);
    }
    auto target = std::make_unique<PostTarget>();
    target->skip_initial_pass = ui_bootstrap;
    target->source_images = source.Images();
    target->color_address = color_address;
    target->key = key;
    target->colors = colors;
    target->color_layers = array_mask ? 2u : 1u;
    target->extent = area;
    target->format = format;
    target->depth_format = key.depth_format;
    std::array<std::array<VkImage, 2>, 3> replacements{};
    for (size_t eye = 0; eye < 2; ++eye) {
        auto& output = target->eyes[eye];
        std::array<VkImage, 3> handles{};
        std::array<VkImageView, 3> views{};
        for (u32 attachment = 0; attachment < source.NumImages(); ++attachment) {
            const auto attachment_range = source.ImageRanges()[attachment];
            const bool color = attachment < colors;
            const auto attachment_format = attachment_formats[attachment];
            VkImage dst = images.EyeImage(source.Images()[attachment], eye, attachment_format, area,
                                          attachment_layers[attachment]);
            if (aliased_color && attachment == 1) {
                dst = handles[0];
            }
            const bool borrowed = dst != VK_NULL_HANDLE;
            if (!borrowed) {
                output.images[attachment] = AcquireImage(VkImageCreateInfo{
                    .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                    .imageType = VK_IMAGE_TYPE_2D,
                    .format = attachment_format,
                    .extent = {area.width, area.height, 1},
                    .mipLevels = 1,
                    .arrayLayers = attachment_layers[attachment],
                    .samples = VK_SAMPLE_COUNT_1_BIT,
                    .tiling = VK_IMAGE_TILING_OPTIMAL,
                    .usage = static_cast<VkImageUsageFlags>(color ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT :
                                                                  VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) |
                             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                             VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                    .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                });
                dst = *output.images[attachment];
            }
            handles[attachment] = dst;
            replacements[attachment][eye] = dst;
            output.views[attachment] = device.GetLogical().CreateImageView(VkImageViewCreateInfo{
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = dst,
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = attachment_format,
                .subresourceRange = attachment_range,
            });
            views[attachment] = *output.views[attachment];
            if (!borrowed) {
                auto copy_range = attachment_range;
                copy_range.layerCount = attachment_layers[attachment];
                scheduler.Record([src = source.Images()[attachment], dst, range = copy_range,
                                  area, ui_bootstrap](vk::CommandBuffer cmd) {
                    const std::array before{
                        VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                            VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, src, range},
                        VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                            0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                            VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED,
                            VK_QUEUE_FAMILY_IGNORED, dst, range}};
                    cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                        0, nullptr, nullptr, before);
                    if (ui_bootstrap) {
                        // The canonical course screen already contains its map. Seeding it here
                        // would leave a second, unremapped map behind the head-locked UI panel.
                        cmd.ClearColorImage(dst, VK_IMAGE_LAYOUT_GENERAL, VkClearColorValue{},
                                            std::span{&range, 1});
                    } else {
                        for (VkImageAspectFlags aspect : {VK_IMAGE_ASPECT_COLOR_BIT,
                                                          VK_IMAGE_ASPECT_DEPTH_BIT,
                                                          VK_IMAGE_ASPECT_STENCIL_BIT}) {
                            if ((range.aspectMask & aspect) == 0) {
                                continue;
                            }
                            const VkImageCopy copy{{aspect, 0, 0, range.layerCount}, {},
                                                  {aspect, 0, 0, range.layerCount}, {},
                                                  {area.width, area.height, 1}};
                            cmd.CopyImage(src, VK_IMAGE_LAYOUT_GENERAL, dst,
                                          VK_IMAGE_LAYOUT_GENERAL, copy);
                        }
                    }
                    auto after = before;
                    for (auto& barrier : after) {
                        barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
                        barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                        barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                    }
                    cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                        0, nullptr, nullptr, after);
                });
            }
        }
        output.framebuffer = std::make_unique<Framebuffer>(runtime, source,
            std::span<const VkImage>{handles.data(), source.NumImages()},
            std::span<const VkImageView>{views.data(), source.NumImages()},
            std::span<const u32>{attachment_layers.data(), source.NumImages()});
    }
    for (u32 attachment = 0; attachment < source.NumImages(); ++attachment) {
        if (!images.Contains(source.Images()[attachment])) {
            images.Register(source.Images()[attachment], replacements[attachment],
                            attachment_formats[attachment], area,
                            attachment < colors ? format : key.depth_format,
                            attachment_layers[attachment]);
        }
    }
    post_bytes += needed;
    post_target = target.get();
    post_targets.push_back(std::move(target));
    return true;
}

VideoCommon::VR::CameraOffset GeometryStereoProbe::EyeOffset(size_t eye) const {
    // Pair around the camera the canonical frame is drawn with. The eye targets are seeded from
    // that frame, so a different base camera mixes two viewpoints into each eye.
    auto base = frame_base;
    if (!settings.continuous) {
        base = settings.mount;
        VideoCommon::VR::camera_override.ActiveOffset(base);
    }
    return VideoCommon::VR::OffsetEye(base, (eye == 0 ? -0.5f : 0.5f) * settings.separation);
}

float GeometryStereoProbe::UiEyeX(size_t eye) const {
    float distance_squared = 0;
    for (size_t i = 0; i < 3; ++i) {
        const float d = frame_poses[1].position[i] - frame_poses[0].position[i];
        distance_squared += d * d;
    }
    const float separation = distance_squared >= .03f * .03f && distance_squared <= .1f * .1f ?
                             std::sqrt(distance_squared) : .064f;
    return (eye == 0 ? -.5f : .5f) * separation;
}

void GeometryStereoProbe::CaptureProgress(FrameDump& dump, const Framebuffer& source) {
    if (num_images == 0) {
        if (post_target == nullptr || !post_target->eyes[0].images[0] ||
            !post_target->eyes[1].images[0]) {
            return;
        }
        scheduler.RequestOutsideRenderPassOperationContext();
        const u64 progress = progress_serial++;
        for (size_t eye = 0; eye < 2; ++eye) {
            const auto tags = fmt::format(
                "\"kind\":\"stereo_progress\",\"eye\":\"{}\",\"guest_frame\":{},"
                "\"progress\":{},\"replayed_draws\":{},\"canonical_seed\":false,"
                "\"canonical_camera_draws\":0,\"transformed_draws\":{},\"unchanged_draws\":{},"
                "\"transform_skips\":{},\"unsafe_skips\":0,"
                "\"bank3_draws\":0,\"bank4_draws\":0,\"bank8_draws\":0",
                eye == 0 ? "left" : "right", frame, progress, draws,
                transformed_draws[eye], unchanged_draws[eye], transform_skips[eye]);
            dump.CaptureProbeImage(*post_target->eyes[eye].images[0], post_target->format,
                                   post_target->extent,
                                   fmt::format("stereo-progress-{:03}-{}", progress,
                                               eye == 0 ? "left" : "right"), tags);
        }
        return;
    }
    if (!Matches(source)) {
        return;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    const u64 progress = progress_serial++;
    for (size_t eye = 0; eye < 2; ++eye) {
        const auto tags = fmt::format(
            "\"kind\":\"stereo_progress\",\"eye\":\"{}\",\"guest_frame\":{},"
            "\"progress\":{},\"replayed_draws\":{},\"canonical_seed\":{},"
            "\"canonical_camera_draws\":{},\"transformed_draws\":{},\"unchanged_draws\":{},"
            "\"transform_skips\":{},\"unsafe_skips\":{},"
            "\"bank3_draws\":{},\"bank4_draws\":{},\"bank8_draws\":{}",
            eye == 0 ? "left" : "right", frame, progress, draws, settings.canonical_seed,
            canonical_camera_draws, transformed_draws[eye], unchanged_draws[eye],
            transform_skips[eye], unsafe_skips, bank_draws[eye][3], bank_draws[eye][4],
            bank_draws[eye][8]);
        dump.CaptureProbeImage(*eyes[eye].images[0], source_key.color_formats[0], extent,
                               fmt::format("stereo-progress-{:03}-{}", progress,
                                           eye == 0 ? "left" : "right"),
                               tags);
        const auto depth_tags = fmt::format(
            "\"kind\":\"stereo_depth_progress\",\"eye\":\"{}\",\"guest_frame\":{},"
            "\"progress\":{},\"replayed_draws\":{}",
            eye == 0 ? "left" : "right", frame, progress, draws);
        dump.CaptureProbeImage(*eyes[eye].images[num_images - 1], source_key.depth_format, extent,
                               fmt::format("stereo-progress-{:03}-{}-depth", progress,
                                           eye == 0 ? "left" : "right"), depth_tags);
    }
    const auto canonical_tags = fmt::format(
        "\"kind\":\"stereo_depth_progress\",\"eye\":\"canonical\",\"guest_frame\":{},"
        "\"progress\":{},\"replayed_draws\":{}", frame, progress, draws);
    dump.CaptureProbeImage(source.Images()[num_images - 1], source_key.depth_format, extent,
                           fmt::format("stereo-progress-{:03}-canonical-depth", progress),
                           canonical_tags);
}

void GeometryStereoProbe::NotePresentedImage(const ImageView& view, VkExtent2D visible) {
    // Follow the actual display source, not a guessed last fullscreen target. Later UI passes
    // can change the render-pass key while loading the same private colour attachment.
    if (visible.width == 0 || visible.height == 0 || visible.width > view.size.width ||
        visible.height > view.size.height) {
        return;
    }
    for (auto& target : post_targets) {
        const bool same_image = target->source_images[0] == view.ImageHandle();
        using VideoCore::Surface::PixelFormat;
        const bool display_formats =
            (target->format == PixelFormat::A8B8G8R8_UNORM ||
             target->format == PixelFormat::A8B8G8R8_SRGB) &&
            (view.format == PixelFormat::A8B8G8R8_UNORM ||
             view.format == PixelFormat::A8B8G8R8_SRGB);
        const bool same_display_address = target->color_address != 0 &&
            target->color_address == view.GpuAddr() && display_formats;
        if (target->colors == 1 && (same_image || same_display_address) &&
            target->extent.width == view.size.width && target->extent.height == view.size.height &&
            target->eyes[0].images[0] && target->eyes[1].images[0]) {
            final_post_target = target.get();
            display_extent = visible;
        }
    }
}

void GeometryStereoProbe::FinishFrame(FrameDump& dump) {
    static u32 logged{};
    if (best_area != 0) {
        static bool best_logged{};
        if (!best_logged) {
            best_logged = true;
            LOG_INFO(Render_Vulkan,
                     "VR stereo probe largest target {}x{} colors={} images={} samples={} "
                     "resolve={} rescaled={} format={}",
                     best_area, best_height_hint, best_colors, best_images, best_samples,
                     best_resolve, best_rescaled, best_format);
        }
        best_area = 0;
        best_pixels = 0;
    }
    if (logged < 3 && (draws || skipped || num_images)) {
        ++logged;
        LOG_INFO(Render_Vulkan, "VR stereo probe frame {}: draws={} skipped={} images={} clears={}",
                 frame, draws, skipped, num_images, mirrored_clears);
    }
    if (canonical_left_frame && num_images == 0) {
        // Without a replayed scene the right eye would be a UI-only image beside a canonical left.
        final_post_target = nullptr;
        VideoCommon::VR::geometry_probe.canonical_missing.fetch_add(1, std::memory_order_relaxed);
    }
    if (num_images == 0 && final_post_target == nullptr) {
        if (settings.continuous) {
            stereo_present.ready = false;
            VideoCommon::VR::geometry_probe.live_missing.fetch_add(1);
        }
        auto& control = VideoCommon::VR::geometry_probe;
        control.draws.store(draws, std::memory_order_relaxed);
        control.skipped.store(skipped, std::memory_order_relaxed);
        control.no_camera.store(no_camera, std::memory_order_relaxed);
        return;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    auto& output_eyes = final_post_target ? final_post_target->eyes : eyes;
    const auto output_format = final_post_target ? final_post_target->format
                                                 : source_key.color_formats[0];
    const auto output_extent = display_extent.width != 0 ? display_extent :
                               final_post_target ? final_post_target->extent : extent;
    const bool postprocessed = final_post_target != nullptr;
    const u64 completed_post_draws = post_draws;
    if (canonical_left_frame) {
        // The left eye was never replayed: snapshot the guest's own final image, drawn as left.
        const VkImage src = final_post_target ? final_post_target->source_images[0]
                                              : source_images[0];
        const VkImage dst = *output_eyes[0].images[0];
        const VkExtent2D size = final_post_target ? final_post_target->extent : extent;
        scheduler.Record([src, dst, size](vk::CommandBuffer cmd) {
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            const std::array before{
                VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, src, range},
                VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL,
                    VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                    dst, range}};
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, nullptr, nullptr, before);
            const VkImageCopy copy{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {},
                                   {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {},
                                   {size.width, size.height, 1}};
            cmd.CopyImage(src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, copy);
            auto after = before;
            for (auto& barrier : after) {
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            }
            cmd.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                0, nullptr, nullptr, after);
        });
        VideoCommon::VR::geometry_probe.canonical_frames.fetch_add(1, std::memory_order_relaxed);
    }
    if (dump.Capturing()) {
    for (size_t eye = 0; eye < 2; ++eye) {
        const auto tags = fmt::format(
            "\"kind\":\"stereo_geometry\",\"eye\":\"{}\",\"guest_frame\":{},"
            "\"separation\":{},\"replayed_draws\":{},\"skipped_draws\":{},"
            "\"canonical_seed\":{},\"full_frame_stereo\":false,\"source_rescaled\":{},"
            "\"isolated_storage_bytes\":{},\"isolated_storage_groups\":{},"
            "\"replayed_dispatches\":{},\"descriptor_remaps\":{},"
            "\"mirrored_clears\":{},\"canonical_camera_draws\":{},\"transformed_draws\":{},"
            "\"unchanged_draws\":{},\"transform_skips\":{},\"unsafe_skips\":{},"
            "\"bank3_draws\":{},\"bank4_draws\":{},\"bank8_draws\":{},"
            "\"eye_frustum_valid\":{},\"eye_frustum_tangents\":[{}, {}, {}, {}],"
            "\"postprocessed\":{},\"postprocess_draws\":{},\"seed_color_cleared\":{},"
            "\"lens_retargeted\":{},\"screen_lens_draws\":{},\"mask_replay_enabled\":{},"
            "\"inverse_camera_draws\":{},\"camera_form_draws\":{},\"ui_camera_draws\":{}",
            eye == 0 ? "left" : "right", frame, settings.separation, draws, skipped,
            settings.canonical_seed,
            eyes[eye].framebuffer ? eyes[eye].framebuffer->IsRescaled() : false, storage.Bytes(),
            storage.Groups(), images.Dispatches(), images.Remaps(), mirrored_clears,
            canonical_camera_draws, transformed_draws[eye], unchanged_draws[eye],
            transform_skips[eye], unsafe_skips, bank_draws[eye][3], bank_draws[eye][4],
            bank_draws[eye][8], eye_frustum[eye].valid,
            eye_frustum[eye].tangent[0], eye_frustum[eye].tangent[1],
            eye_frustum[eye].tangent[2], eye_frustum[eye].tangent[3], postprocessed,
            completed_post_draws, settings.clear_seed_color, settings.retarget_lens,
            screen_lens_draws[eye], settings.replay_mask, inverse_camera_draws[eye],
            camera_form_draws[eye], ui_camera_draws[eye]);
        dump.CaptureProbeImage(*output_eyes[eye].images[0], output_format, output_extent,
                              eye == 0 ? "stereo-left" : "stereo-right", tags);
        if (postprocessed && num_images != 0) {
            dump.CaptureProbeImage(*eyes[eye].images[0], source_key.color_formats[0], extent,
                                   eye == 0 ? "stereo-scene-left" : "stereo-scene-right", {});
        }
        if (num_images > 1) {
            const auto depth_tags = fmt::format(
                "\"kind\":\"stereo_depth\",\"eye\":\"{}\",\"guest_frame\":{},"
                "\"replayed_draws\":{}", eye == 0 ? "left" : "right", frame, draws);
            dump.CaptureProbeImage(*eyes[eye].images[num_images - 1], source_key.depth_format,
                                   extent, eye == 0 ? "stereo-left-depth" : "stereo-right-depth",
                                   depth_tags);
        }
    }
    images.Capture(dump, frame);
    for (size_t i = 0; i < post_targets.size(); ++i) {
        const auto& target = *post_targets[i];
        const u32 colors = target.colors;
        for (size_t eye = 0; eye < 2; ++eye) {
            for (u32 attachment = 0; attachment < 3; ++attachment) {
                if (!target.eyes[eye].images[attachment]) {
                    continue;
                }
                const auto tags = fmt::format(
                    "\"kind\":\"stereo_postprocess\",\"eye\":\"{}\",\"guest_frame\":{},"
                    "\"target\":{},\"attachment\":{},\"colors\":{}", eye == 0 ? "left" : "right",
                    frame, i, attachment, target.colors);
                const u32 layers = attachment < colors ? target.color_layers : 1u;
                for (u32 layer = 0; layer < layers; ++layer) {
                    dump.CaptureProbeImage(*target.eyes[eye].images[attachment],
                        attachment < colors ? target.format : target.depth_format, target.extent,
                        fmt::format("stereo-post-{}-{}-{}-layer{}", i, eye, attachment, layer), tags, layer);
                }
            }
        }
    }
    }
    // One completion covers this pair's draws/readbacks and the previous headset blit. No
    // GPU commands are recorded between this wait and clearing the working resources below.
    WaitForImages();
    ReleasePresentedAfterWait();
    // Hand this same-frame pair to the headset presenter; it outlives the diagnostic buffers.
    for (auto& eye : output_eyes) {
        eye.framebuffer.reset();
    }
    for (auto& eye : eyes) {
        eye.framebuffer.reset(); // before the images its views refer to
    }
    for (size_t eye = 0; eye < 2; ++eye) {
        presented[eye] = std::move(output_eyes[eye].images[0]);
        stereo_present.image[eye] = *presented[eye];
    }
    stereo_present.extent = output_extent;
    stereo_present.fov = eye_frustum;
    stereo_present.guest_frame = frame;
    stereo_present.serial = ++present_serial;
    stereo_present.ready = true;
    stereo_present.continuous = settings.continuous;
    stereo_present.poses = frame_poses;
    have_presented = true;
    ClearWorkingAfterWait();
    auto& control = VideoCommon::VR::geometry_probe;
    control.frames.fetch_add(1, std::memory_order_relaxed);
    control.draws.store(draws, std::memory_order_relaxed);
    control.skipped.store(skipped, std::memory_order_relaxed);
    control.post_draws.store(completed_post_draws);
    if (postprocessed) {
        control.post_frames.fetch_add(1);
    }
    if (settings.continuous) {
        control.live_guest_frame.store(frame);
        const auto completed = control.live_frames.fetch_add(1) + 1;
        if (completed == 1 || completed % 120 == 0) {
            LOG_INFO(Render_Vulkan, "VR live: pair={} guest_frame={} draws={} skipped={}",
                     completed, frame, draws, skipped);
        }
        if (VideoCommon::VR::ConsumeLiveFrame(live_frames_remaining)) {
            auto next = control.Snapshot();
            next.continuous = false;
            next.enabled = false;
            control.Set(next);
            stereo_present.ready = false;
            LOG_INFO(Render_Vulkan, "VR live: bounded frame limit reached");
        }
    }
}

void GeometryStereoProbe::NoteNoCamera() {
    ++no_camera;
    if (no_camera != 1) {
        return;
    }
    LOG_INFO(Render_Vulkan, "VR stereo probe: no draw with both a rigid view and the MKW camera projection");
}

void GeometryStereoProbe::NotePrepareFailed(const Framebuffer& source) {
    ++skipped;
    if (reported) {
        return;
    }
    reported = true;
    const auto& key = source.RenderPassKeyBase();
    LOG_INFO(Render_Vulkan,
             "VR stereo probe: framebuffer rejected colors={} images={} format={} {}x{} samples={}",
             source.NumColorBuffers(), source.NumImages(), static_cast<u32>(key.color_formats[0]),
             source.RenderArea().width, source.RenderArea().height,
             static_cast<u32>(source.Samples()));
}

} // namespace Vulkan
