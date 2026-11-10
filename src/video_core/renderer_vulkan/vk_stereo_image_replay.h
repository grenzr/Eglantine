// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <optional>
#include <vector>
#include "shader_recompiler/shader_info.h"
#include "video_core/surface.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"

namespace Vulkan {
class Device;
class Scheduler;
class ImageView;
class FrameDump;

// Current-capture image dependencies only; not persistent eye history or a full-frame renderer.
class StereoImageReplay {
public:
    enum class Mode { Collect, Left, Right };
    class Scope {
    public:
        Scope(StereoImageReplay& owner, Mode mode);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    private:
        StereoImageReplay* previous;
    };
    StereoImageReplay(const Device&, MemoryAllocator&, Scheduler&);
    static StereoImageReplay* Active();
    bool IsEye() const { return mode != Mode::Collect; }
    void BeginDispatch();
    bool HasDependency() const;
    bool Contains(VkImage image) const;
    bool PrepareDispatch();
    bool Valid() const { return valid; }
    void BeginReplay() { valid = true; }
    void NoteDispatch();
    VkImageView Bind(ImageView&, VkImageView canonical, Shader::TextureType,
                     std::optional<Shader::ImageFormat> storage_format, bool written);
    void Register(VkImage source, const std::array<VkImage, 2>& eyes, VkFormat format,
                  VkExtent2D extent, VideoCore::Surface::PixelFormat guest_format);
    void Capture(FrameDump&, u64 frame);
    void ClearAfterWait();
    u64 Dispatches() const { return dispatches; }
    u64 Remaps() const { return remaps; }
private:
    struct Entry {
        VkImage source;
        VkFormat format;
        VkExtent2D extent;
        VideoCore::Surface::PixelFormat guest_format;
        std::array<VkImage, 2> eyes;
        std::array<vk::Image, 2> owned;
        bool computed{};
    };
    struct CachedView {
        VkImageView source;
        size_t eye;
        vk::ImageView view;
    };
    const Device& device;
    MemoryAllocator& allocator;
    Scheduler& scheduler;
    std::vector<Entry> entries;
    std::vector<CachedView> views;
    std::vector<VkImage> inputs;
    std::vector<ImageView*> outputs;
    Mode mode{Mode::Collect};
    bool valid{true};
    u64 bytes{}, dispatches{}, remaps{};
};
} // namespace Vulkan
