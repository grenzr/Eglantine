// SPDX-License-Identifier: GPL-3.0-or-later

#include <fmt/format.h>
#include "common/logging.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_frame_dump.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vr_geometry_probe.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {

GeometryStereoProbe::GeometryStereoProbe(const Device& device_, MemoryAllocator& allocator_,
                                         Scheduler& scheduler_, TextureCacheRuntime& runtime_)
    : device{device_}, allocator{allocator_}, scheduler{scheduler_}, runtime{runtime_},
      storage{device_, allocator_, scheduler_}, images{device_, allocator_, scheduler_} {}

void GeometryStereoProbe::BeginFrame() {
    settings = VideoCommon::VR::geometry_probe.Snapshot();
    // A connected headset's own per-eye frustums win over the single diagnostic stereo_fov.
    const auto headset = VideoCommon::VR::geometry_probe.HeadsetFrustums();
    headset_ready = headset[0].valid && headset[1].valid;
    if (settings.continuous && !was_continuous) {
        live_frames_remaining = settings.live_frame_limit;
    }
    was_continuous = settings.continuous;
    if (!settings.continuous && stereo_present.continuous) {
        ReleasePresented();
    }
    for (size_t eye = 0; eye < 2; ++eye) {
        eye_frustum[eye] = headset[0].valid && headset[1].valid ? headset[eye] : settings.fov;
    }
    VideoCommon::VR::camera_override.SetDetect(settings.enabled);
    camera_target = next_camera_target;
    next_camera_target = {};
    next_camera_pixels = 0;
    has_draw_clear = false;
    mirrored_clears = 0;
    progress_serial = 0;
    canonical_camera_draws = unsafe_skips = 0;
    transformed_draws = unchanged_draws = transform_skips = {};
    bank_draws = {};
    ++frame;
    draws = skipped = 0;
}

bool GeometryStereoProbe::Matches(const Framebuffer& source) const {
    return num_images != 0 && source.NumImages() == num_images &&
           source.RenderPassKeyBase() == source_key && source.RenderArea().width == extent.width &&
           source.RenderArea().height == extent.height && source.Images() == source_images;
}

void GeometryStereoProbe::Destroy(bool keep_images) {
    if (num_images == 0) {
        return;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Finish();
    storage.ClearAfterWait();
    images.ClearAfterWait();
    post_target = final_post_target = nullptr;
    post_targets.clear();
    post_draws = post_bytes = 0;
    for (auto& eye : eyes) {
        eye.framebuffer.reset();
        eye.views = {};
        if (!keep_images) {
            eye.images = {};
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
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Finish();
    for (auto& image : presented) {
        image.reset();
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
        clear.depth_stencil = source_key.depth_format != VideoCore::Surface::PixelFormat::Invalid;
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
    frame_base = settings.mount;
    VideoCommon::VR::camera_override.ActiveOffset(frame_base);
    frame_poses = VideoCommon::VR::geometry_probe.HeadsetPoses();
    source_images = source.Images();
    source_key = key;
    num_images = source.NumImages();
    eye_clear_pending = {!settings.canonical_seed, !settings.canonical_seed};
    scheduler.RequestOutsideRenderPassOperationContext();
    for (auto& eye : eyes) {
        std::array<VkImage, 9> handles{};
        std::array<VkImageView, 9> views{};
        for (u32 i = 0; i < num_images; ++i) {
            const auto range = source.ImageRanges()[i];
            const bool color = (range.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
            const auto format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true,
                image_formats[i]).format;
            eye.images[i] = allocator.CreateImage(VkImageCreateInfo{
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

bool GeometryStereoProbe::PreparePostProcess(const Framebuffer& source) {
    if (!settings.replay_postprocess || num_images == 0) {
        return false;
    }
    for (auto& target : post_targets) {
        if (target->source == source.Images()[0] &&
            source.RenderArea().width == target->extent.width &&
            source.RenderArea().height == target->extent.height &&
            source.RenderPassKeyBase().depth_format == target->depth_format) {
            post_target = target.get();
            return true;
        }
    }
    const auto& key = source.RenderPassKeyBase();
    const auto area = source.RenderArea();
    const auto& range = source.ImageRanges()[0];
    using namespace VideoCore::Surface;
    const auto format = key.color_formats[0];
    if (!images.HasDependency() || images.Contains(source.Images()[0]) ||
        source.NumColorBuffers() != 1 || source.NumImages() > 2 || source.NumImages() == 0 ||
        source.NumImages() != (key.depth_format == PixelFormat::Invalid ? 1u : 2u) ||
        format == PixelFormat::Invalid || source.Samples() != VK_SAMPLE_COUNT_1_BIT ||
        key.resolve_color || key.resolve_depth_stencil ||
        area.width < 640 || area.height < 360 || area.width > 4096 || area.height > 2400 ||
        range.baseMipLevel != 0 || range.levelCount != 1 || range.baseArrayLayer != 0 ||
        range.layerCount != 1 || DefaultBlockWidth(format) != 1 ||
        DefaultBlockHeight(format) != 1 || GetFormatType(format) != SurfaceType::ColorTexture) {
        return false;
    }
    for (u32 attachment = 0; attachment < source.NumImages(); ++attachment) {
        const auto& r = source.ImageRanges()[attachment];
        if (r.baseMipLevel != 0 || r.levelCount != 1 || r.baseArrayLayer != 0 || r.layerCount != 1) {
            return false;
        }
    }
    const u64 needed = u64{area.width} * area.height *
                       (BytesPerBlock(format) + (source.NumImages() == 2 ? 8u : 0u)) * 2;
    if (post_targets.size() >= 12 || post_bytes + needed > 128ULL * 1024 * 1024) {
        return false;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    auto target = std::make_unique<PostTarget>();
    target->source = source.Images()[0];
    target->extent = area;
    target->format = format;
    target->depth_format = key.depth_format;
    const auto vk_format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true, format).format;
    std::array<VkImage, 2> replacements{};
    for (size_t eye = 0; eye < 2; ++eye) {
        auto& output = target->eyes[eye];
        std::array<VkImage, 2> handles{};
        std::array<VkImageView, 2> views{};
        for (u32 attachment = 0; attachment < source.NumImages(); ++attachment) {
        const auto attachment_range = source.ImageRanges()[attachment];
        const bool color = attachment == 0;
        const auto attachment_format = color ? vk_format :
            MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true, key.depth_format).format;
        output.images[attachment] = allocator.CreateImage(VkImageCreateInfo{
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = attachment_format,
            .extent = {area.width, area.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = static_cast<VkImageUsageFlags>(color ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT :
                                                          VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) |
                     VK_IMAGE_USAGE_SAMPLED_BIT |
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        });
        const VkImage dst = *output.images[attachment];
        handles[attachment] = dst;
        if (color) {
            replacements[eye] = dst;
        }
        output.views[attachment] = device.GetLogical().CreateImageView(VkImageViewCreateInfo{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = dst,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = attachment_format,
            .subresourceRange = attachment_range,
        });
        views[attachment] = *output.views[attachment];
        scheduler.Record([src = source.Images()[attachment], dst, range = attachment_range,
                          area](vk::CommandBuffer cmd) {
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
            for (VkImageAspectFlags aspect : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
                                              VK_IMAGE_ASPECT_STENCIL_BIT}) {
                if ((range.aspectMask & aspect) == 0) {
                    continue;
                }
                const VkImageCopy copy{{aspect, 0, 0, 1}, {}, {aspect, 0, 0, 1}, {},
                                       {area.width, area.height, 1}};
                cmd.CopyImage(src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, copy);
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
        output.framebuffer = std::make_unique<Framebuffer>(runtime, source,
            std::span<const VkImage>{handles.data(), source.NumImages()},
            std::span<const VkImageView>{views.data(), source.NumImages()});
    }
    images.Register(source.Images()[0], replacements, vk_format, area, format);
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

void GeometryStereoProbe::CaptureProgress(FrameDump& dump, const Framebuffer& source) {
    if (num_images == 0 || !Matches(source)) {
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
    if (num_images == 0) {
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
    const bool postprocessed = final_post_target != nullptr;
    const u64 completed_post_draws = post_draws;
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
            "\"postprocessed\":{},\"postprocess_draws\":{}",
            eye == 0 ? "left" : "right", frame, settings.separation, draws, skipped,
            settings.canonical_seed, eyes[eye].framebuffer->IsRescaled(), storage.Bytes(),
            storage.Groups(), images.Dispatches(), images.Remaps(), mirrored_clears,
            canonical_camera_draws, transformed_draws[eye], unchanged_draws[eye],
            transform_skips[eye], unsafe_skips, bank_draws[eye][3], bank_draws[eye][4],
            bank_draws[eye][8], eye_frustum[eye].valid,
            eye_frustum[eye].tangent[0], eye_frustum[eye].tangent[1],
            eye_frustum[eye].tangent[2], eye_frustum[eye].tangent[3], postprocessed,
            completed_post_draws);
        dump.CaptureProbeImage(*output_eyes[eye].images[0], output_format, extent,
                              eye == 0 ? "stereo-left" : "stereo-right", tags);
        if (postprocessed) {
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
    }
    ReleasePresented();
    // Hand this same-frame pair to the headset presenter; it outlives the diagnostic buffers.
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Finish();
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
    stereo_present.extent = extent;
    stereo_present.fov = eye_frustum;
    stereo_present.guest_frame = frame;
    stereo_present.serial = ++present_serial;
    stereo_present.ready = true;
    stereo_present.continuous = settings.continuous;
    stereo_present.poses = frame_poses;
    have_presented = true;
    Destroy(true);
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
        if (live_frames_remaining > 0 && --live_frames_remaining == 0) {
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
