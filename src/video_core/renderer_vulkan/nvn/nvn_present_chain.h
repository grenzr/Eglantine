// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "common/common_types.h"
#include "common/settings_enums.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {
class Device;
class FXAA;
class PostProcessChain;
class SMAA;
}

namespace Vulkan::Nvn {

struct PresentPassRequest {
    VkFormat texture_format{VK_FORMAT_UNDEFINED};
    VkFormat raw_format{VK_FORMAT_UNDEFINED};
    bool srgb_frame{};
    u32 width{};
    u32 height{};
    bool flip_y{};
    Settings::AntiAliasing anti_aliasing{Settings::AntiAliasing::None};
    u64 post_generation{};

    [[nodiscard]] constexpr bool WantsPasses() const {
        return anti_aliasing != Settings::AntiAliasing::None || post_generation != 0;
    }
    [[nodiscard]] constexpr bool NeedsSrgbPicture() const {
        return srgb_frame && texture_format != raw_format;
    }
    [[nodiscard]] constexpr bool operator==(const PresentPassRequest&) const = default;
};

struct PresentPicture {
    VkImage image{};
    VkImageView view{};
    VkFormat format{VK_FORMAT_UNDEFINED};
    u32 width{};
    u32 height{};
    bool flip_y{};
};

[[nodiscard]] u64 RequestedPostGeneration();

class PresentChain {
public:
    explicit PresentChain(const Device& device, MemoryAllocator& allocator);
    ~PresentChain();

    PresentChain(const PresentChain&) = delete;
    PresentChain& operator=(const PresentChain&) = delete;

    [[nodiscard]] bool Prepare(const PresentPassRequest& request);

    [[nodiscard]] bool IsBuilding() const;

    [[nodiscard]] PresentPicture Record(vk::CommandBuffer cmdbuf, VkImage source,
                                        u32 crop_x, u32 crop_y,
                                        std::vector<std::shared_ptr<void>>& keepalive);

private:
    struct Picture {
        vk::Image image;
        vk::ImageView view;
    };

    struct PostTarget {
        VkExtent2D extent{};
        u64 generation{};

        [[nodiscard]] bool Matches(const PostTarget& other) const {
            return extent.width == other.extent.width && extent.height == other.extent.height &&
                   generation == other.generation;
        }
    };

    struct Pictures {
        Picture input;
        Picture upright;
        Picture srgb;
    };

    [[nodiscard]] bool FormatsUsable(const PresentPassRequest& request) const;
    [[nodiscard]] Picture CreatePicture(VkFormat format, VkExtent2D extent) const;
    void BuildPasses(const PresentPassRequest& request);
    void UpdatePostProcess(const PresentPassRequest& request);
    [[nodiscard]] bool RecordPostProcess(vk::CommandBuffer& cmdbuf, VkFormat format,
                                         PresentPicture& picture,
                                         std::vector<std::shared_ptr<void>>& keepalive);

    const Device& device;
    MemoryAllocator& allocator;
    PresentPassRequest current{};
    std::optional<PresentPassRequest> failed{};
    std::shared_ptr<Pictures> pictures;
    std::shared_ptr<FXAA> fxaa;
    std::shared_ptr<SMAA> smaa;
    std::shared_ptr<PostProcessChain> post;
    std::future<std::shared_ptr<PostProcessChain>> post_build;
    std::shared_ptr<Picture> post_input;
    PostTarget post_target{};
    PostTarget build_target{};
    PostTarget wanted_target{};
    u32 settled_presents{};
};

}
