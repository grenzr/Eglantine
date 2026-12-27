// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {
class Device;
}

namespace Vulkan::Nvn {

struct DepthResampleImage {
    VkImage image{};
    VkFormat format{};
    VkExtent2D extent{};
    bool stencil{};
};

class DepthResampleGpu {
public:
    [[nodiscard]] static bool Supported(const Device& device);

    explicit DepthResampleGpu(const Device& device);
    ~DepthResampleGpu();

    [[nodiscard]] std::shared_ptr<void> Record(vk::CommandBuffer cmd,
                                               const DepthResampleImage& source,
                                               const DepthResampleImage& destination);

private:
    struct Target {
        VkFormat format{};
        vk::RenderPass render_pass;
        vk::Pipeline pipeline;
    };
    [[nodiscard]] const Target& TargetFor(VkFormat format, bool stencil);

    const Device& device;
    vk::DescriptorSetLayout set_layout;
    vk::PipelineLayout pipeline_layout;
    vk::ShaderModule vert;
    vk::ShaderModule frag;
    std::vector<Target> targets;
};

}
