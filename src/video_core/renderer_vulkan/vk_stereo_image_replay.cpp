// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <fmt/format.h>
#include "common/logging.h"
#include "common/settings.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_frame_dump.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_stereo_image_replay.h"
#include "video_core/vr_camera_override.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {
namespace {
thread_local StereoImageReplay* active_images{};
}
StereoImageReplay::Scope::Scope(StereoImageReplay& owner, Mode mode_)
    : previous{active_images} {
    owner.mode = mode_;
    active_images = &owner;
}
StereoImageReplay::Scope::~Scope() { active_images = previous; }
StereoImageReplay* StereoImageReplay::Active() { return active_images; }
StereoImageReplay::StereoImageReplay(const Device& d, MemoryAllocator& a, Scheduler& s)
    : device{d}, allocator{a}, scheduler{s} {}

void StereoImageReplay::Register(VkImage source, const std::array<VkImage, 2>& eyes,
                                 VkFormat format, VkExtent2D extent,
                                 VideoCore::Surface::PixelFormat guest_format, u32 layers) {
    entries.push_back({source, format, extent, guest_format, eyes, {}, false, layers});
}

void StereoImageReplay::BeginDispatch() {
    inputs.clear();
    outputs.clear();
    valid = true;
}

void StereoImageReplay::NoteDispatch() {
    ++dispatches;
    for (const auto* view : outputs) {
        const auto entry = std::ranges::find(entries, view->ImageHandle(), &Entry::source);
        if (entry != entries.end()) {
            entry->computed = true;
        }
    }
}

VkImageView StereoImageReplay::Bind(ImageView& image, VkImageView canonical,
    Shader::TextureType type, std::optional<Shader::ImageFormat> storage_format, bool written) {
    if (mode == Mode::Collect) {
        // Read/write images are also inputs (atomics and blending can consume old contents).
        inputs.push_back(image.ImageHandle());
        if (written) {
            outputs.push_back(&image);
        }
        return canonical;
    }
    const auto entry = std::ranges::find(entries, image.ImageHandle(), &Entry::source);
    if (VideoCommon::VR::probe_eye && VideoCommon::VR::probe_eye->trace_banks) {
        LOG_INFO(Render_Vulkan,
                 "VR eye texture: addr={:#x} image={} view={} format={} type={} remapped={} "
                 "storage={} written={} size={}x{}",
                 image.GpuAddr(), fmt::ptr(image.ImageHandle()), fmt::ptr(canonical),
                 static_cast<u32>(image.format), static_cast<u32>(type), entry != entries.end(),
                 storage_format.has_value(), written, image.size.width, image.size.height);
    }
    if (entry == entries.end()) {
        if (written) {
            valid = false;
        }
        return canonical;
    }
    if (storage_format && !entry->owned[0]) {
        valid = false; // Borrowed render attachments were not created for storage-image access.
        return canonical;
    }
    const size_t eye = mode == Mode::Left ? 0 : 1;
    const auto cached = std::ranges::find_if(views, [&](const CachedView& view) {
        return view.source == canonical && view.eye == eye;
    });
    if (cached != views.end()) {
        ++remaps;
        return *cached->view;
    }
    auto view = image.PrivateDescriptorView(entry->eyes[eye], entry->format, type, storage_format,
                                            entry->layers);
    if (!view) {
        static bool reported{};
        if (!std::exchange(reported, true)) {
            LOG_INFO(Render_Vulkan,
                "VR stereo images: unsupported descriptor format={} replacement={} type={} storage={}",
                static_cast<u32>(image.format), static_cast<u32>(entry->format),
                static_cast<u32>(type), storage_format.has_value());
        }
        valid = false;
        return canonical;
    }
    const VkImageView handle = *view;
    views.push_back({canonical, eye, std::move(view)});
    ++remaps;
    return handle;
}

bool StereoImageReplay::HasDependency() const {
    return std::ranges::any_of(inputs, [&](VkImage input) {
        return Contains(input);
    });
}

bool StereoImageReplay::Contains(VkImage image) const {
    return std::ranges::find(entries, image, &Entry::source) != entries.end();
}

VkImage StereoImageReplay::EyeImage(VkImage source, size_t eye, VkFormat format,
                                   VkExtent2D extent, u32 layers) const {
    const auto entry = std::ranges::find(entries, source, &Entry::source);
    if (entry == entries.end() || eye >= 2 || entry->format != format ||
        entry->extent.width != extent.width || entry->extent.height != extent.height ||
        entry->layers != layers) {
        return VK_NULL_HANDLE;
    }
    return entry->eyes[eye];
}

bool StereoImageReplay::PrepareDispatch(bool camera_dependent) {
    const bool dependent = HasDependency();
    reject = "no dependency or outputs";
    if ((!dependent && !camera_dependent) || outputs.empty()) {
        return false;
    }
    // Validate the whole output set before allocating or scheduling any copies.
    u64 needed{};
    for (const auto* view : outputs) {
        const auto existing = std::ranges::find(entries, view->ImageHandle(), &Entry::source);
        if (existing != entries.end() && !existing->owned[0]) {
            reject = "borrowed output";
            return false;
        }
        const auto* image = view->BackingImage();
        const bool volume = image && image->info.type == VideoCommon::ImageType::e3D;
        if (!image || (image->info.type != VideoCommon::ImageType::e2D && !volume) ||
            image->info.resources.levels != 1 || image->info.resources.layers != 1 ||
            image->info.num_samples != 1 || image->info.is_sparse ||
            view->range.base.level != 0 || view->range.base.layer != 0 ||
            view->range.extent.levels != 1 || view->range.extent.layers != 1 ||
            view->format != image->info.format ||
            (volume ? image->info.size.depth < 2 || image->info.size.depth > 512 ||
                          image->IsRescaled()
                    : image->info.size.depth != 1) ||
            !(image->UsageFlags() & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
            reject = "unsupported output image";
            return false;
        }
        const auto format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true,
                                                       view->format).format;
        const auto features = device.GetPhysical().GetFormatProperties(format).optimalTilingFeatures;
        if (!(features & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) ||
            !(features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
            reject = "output format";
            return false;
        }
        const auto width = image->IsRescaled() ?
            Settings::values.resolution_info.ScaleUp(image->info.size.width) : image->info.size.width;
        const auto height = image->IsRescaled() ?
            Settings::values.resolution_info.ScaleUp(image->info.size.height) : image->info.size.height;
        if (width <= 0 || height <= 0 || width > 4096 || height > 2400) {
            reject = "output size";
            return false;
        }
        // Conservative two-eye bound.
        needed += u64{static_cast<u32>(width)} * height * image->info.size.depth * 32;
    }
    constexpr u64 MaxBytes = 256ULL * 1024 * 1024;
    if (needed > MaxBytes - bytes || entries.size() + outputs.size() > 32) {
        reject = "budget";
        return false;
    }
    reject = nullptr;
    scheduler.RequestOutsideRenderPassOperationContext();
    for (const auto* view : outputs) {
        auto existing = std::ranges::find(entries, view->ImageHandle(), &Entry::source);
        if (existing != entries.end()) {
            continue;
        }
        const auto& image = *view->BackingImage();
        const auto width = image.IsRescaled() ?
            Settings::values.resolution_info.ScaleUp(image.info.size.width) : image.info.size.width;
        const auto height = image.IsRescaled() ?
            Settings::values.resolution_info.ScaleUp(image.info.size.height) : image.info.size.height;
        const auto format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true,
                                                       view->format).format;
        const u32 depth = image.info.size.depth;
        Entry entry{view->ImageHandle(), format,
                    {static_cast<u32>(width), static_cast<u32>(height)}, view->format, {}, {}, false};
        entry.depth = depth;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {entry.extent.width, entry.extent.height, depth};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        for (size_t eye = 0; eye < 2; ++eye) {
            entry.owned[eye] = allocator.CreateImage(ci);
            entry.eyes[eye] = *entry.owned[eye];
        }
        entries.push_back(std::move(entry));
        bytes += u64{static_cast<u32>(width)} * height * depth * 32;
        const auto& owned = entries.back();
        for (const VkImage dst : owned.eyes) {
            scheduler.Record([src = owned.source, dst, extent = ci.extent](vk::CommandBuffer cmd) {
                const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                const std::array before{
                    VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
                        VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, src, range},
                    VkImageMemoryBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                        VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, dst, range}};
                cmd.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    0, nullptr, nullptr, before);
                const VkImageCopy copy{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {},
                                       {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, extent};
                cmd.CopyImage(src, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, copy);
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
    return true;
}

void StereoImageReplay::Capture(FrameDump& dump, u64 frame) {
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (!entry.computed || entry.depth != 1 ||
            entry.guest_format >= VideoCore::Surface::PixelFormat::MaxColorFormat) {
            continue;
        }
        for (size_t eye = 0; eye < 2; ++eye) {
            const auto tags = fmt::format(
                "\"kind\":\"stereo_dependency\",\"eye\":\"{}\",\"guest_frame\":{},"
                "\"replayed_dispatches\":{},\"descriptor_remaps\":{},\"full_frame_stereo\":false",
                eye == 0 ? "left" : "right", frame, dispatches, remaps);
            dump.CaptureProbeImage(entry.eyes[eye], entry.guest_format, entry.extent,
                fmt::format("stereo-dependency-{}-{}", i, eye), tags);
        }
    }
}

void StereoImageReplay::ClearAfterWait() {
    views.clear();
    entries.clear();
    inputs.clear();
    outputs.clear();
    bytes = dispatches = remaps = 0;
    valid = true;
}
} // namespace Vulkan
