// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <span>

#include "common/common_types.h"
#include "video_core/host_shaders/full_screen_triangle_vert_spv.h"
#include "video_core/host_shaders/nvn_depth_resample_frag_spv.h"
#include "video_core/renderer_vulkan/nvn/nvn_depth_resample.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan::Nvn {

namespace {

constexpr u32 VERTEX_PUSH_SIZE = 16;

struct Objects {
    vk::ImageView source;
    vk::ImageView destination;
    vk::Framebuffer framebuffer;
};

}

bool DepthResampleGpu::Supported(const Device& device) {
    return device.IsKhrPushDescriptorSupported();
}

DepthResampleGpu::DepthResampleGpu(const Device& device_) : device{device_} {
    const vk::Device& logical = device.GetLogical();
    const VkDescriptorSetLayoutBinding binding{
        .binding = 0,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        .descriptorCount = 1,
        .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
        .pImmutableSamplers = nullptr,
    };
    set_layout = logical.CreateDescriptorSetLayout({
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext = nullptr,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
        .bindingCount = 1,
        .pBindings = &binding,
    });
    const std::array<VkPushConstantRange, 2> ranges{{
        {
            .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
            .offset = 0,
            .size = VERTEX_PUSH_SIZE,
        },
        {
            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
            .offset = VERTEX_PUSH_SIZE,
            .size = sizeof(std::array<f32, 2>),
        },
    }};
    pipeline_layout = logical.CreatePipelineLayout({
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .setLayoutCount = 1,
        .pSetLayouts = set_layout.address(),
        .pushConstantRangeCount = static_cast<u32>(ranges.size()),
        .pPushConstantRanges = ranges.data(),
    });
    vert = BuildShader(device, FULL_SCREEN_TRIANGLE_VERT_SPV);
    frag = BuildShader(device, NVN_DEPTH_RESAMPLE_FRAG_SPV);
}

DepthResampleGpu::~DepthResampleGpu() = default;

const DepthResampleGpu::Target& DepthResampleGpu::TargetFor(VkFormat format, bool stencil) {
    for (const Target& target : targets) {
        if (target.format == format) {
            return target;
        }
    }
    const vk::Device& logical = device.GetLogical();
    Target target;
    target.format = format;
    const VkAttachmentDescription attachment{
        .flags = 0,
        .format = format,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = stencil ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = stencil ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
    };
    const VkAttachmentReference reference{
        .attachment = 0,
        .layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
    };
    const VkSubpassDescription subpass{
        .flags = 0,
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .inputAttachmentCount = 0,
        .pInputAttachments = nullptr,
        .colorAttachmentCount = 0,
        .pColorAttachments = nullptr,
        .pResolveAttachments = nullptr,
        .pDepthStencilAttachment = &reference,
        .preserveAttachmentCount = 0,
        .pPreserveAttachments = nullptr,
    };
    target.render_pass = logical.CreateRenderPass({
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = 0,
        .pDependencies = nullptr,
    });
    const std::array<VkPipelineShaderStageCreateInfo, 2> stages{{
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = *vert,
            .pName = "main",
            .pSpecializationInfo = nullptr,
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = *frag,
            .pName = "main",
            .pSpecializationInfo = nullptr,
        },
    }};
    const VkPipelineVertexInputStateCreateInfo vertex_input{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
    };
    const VkPipelineInputAssemblyStateCreateInfo input_assembly{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    const VkPipelineViewportStateCreateInfo viewport{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1,
    };
    const VkPipelineRasterizationStateCreateInfo rasterization{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .lineWidth = 1.0f,
    };
    const VkPipelineMultisampleStateCreateInfo multisample{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };
    const VkPipelineDepthStencilStateCreateInfo depth_stencil{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,
        .depthCompareOp = VK_COMPARE_OP_ALWAYS,
        .maxDepthBounds = 1.0f,
    };
    const VkPipelineColorBlendStateCreateInfo blend{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .logicOp = VK_LOGIC_OP_COPY,
    };
    static constexpr std::array dynamic_states{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamic{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = static_cast<u32>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };
    target.pipeline = logical.CreateGraphicsPipeline({
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = static_cast<u32>(stages.size()),
        .pStages = stages.data(),
        .pVertexInputState = &vertex_input,
        .pInputAssemblyState = &input_assembly,
        .pViewportState = &viewport,
        .pRasterizationState = &rasterization,
        .pMultisampleState = &multisample,
        .pDepthStencilState = &depth_stencil,
        .pColorBlendState = &blend,
        .pDynamicState = &dynamic,
        .layout = *pipeline_layout,
        .renderPass = *target.render_pass,
        .basePipelineIndex = -1,
    });
    targets.push_back(std::move(target));
    return targets.back();
}

std::shared_ptr<void> DepthResampleGpu::Record(vk::CommandBuffer cmd,
                                               const DepthResampleImage& source,
                                               const DepthResampleImage& destination) {
    const vk::Device& logical = device.GetLogical();
    const Target& target = TargetFor(destination.format, destination.stencil);
    const auto make_view = [&](const DepthResampleImage& image, VkImageAspectFlags aspect) {
        return logical.CreateImageView({
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .image = image.image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = image.format,
            .components{},
            .subresourceRange = {aspect, 0, 1, 0, 1},
        });
    };
    auto objects = std::make_shared<Objects>();
    objects->source = make_view(source, VK_IMAGE_ASPECT_DEPTH_BIT);
    objects->destination =
        make_view(destination, VK_IMAGE_ASPECT_DEPTH_BIT |
                                   (destination.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u));
    const VkImageView attachment = *objects->destination;
    objects->framebuffer = logical.CreateFramebuffer({
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .renderPass = *target.render_pass,
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .width = destination.extent.width,
        .height = destination.extent.height,
        .layers = 1,
    });
    const VkRect2D area{.offset = {0, 0}, .extent = destination.extent};
    const VkViewport viewport{
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<f32>(destination.extent.width),
        .height = static_cast<f32>(destination.extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkDescriptorImageInfo image{VK_NULL_HANDLE, *objects->source,
                                      VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext = nullptr,
        .dstSet = VK_NULL_HANDLE,
        .dstBinding = 0,
        .dstArrayElement = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        .pImageInfo = &image,
        .pBufferInfo = nullptr,
        .pTexelBufferView = nullptr,
    };
    static constexpr std::array<f32, 4> TRIANGLE{1.0f, 1.0f, 0.0f, 0.0f};
    static_assert(sizeof(TRIANGLE) == VERTEX_PUSH_SIZE);
    const std::array<f32, 2> scale{
        static_cast<f32>(source.extent.width) / static_cast<f32>(destination.extent.width),
        static_cast<f32>(source.extent.height) / static_cast<f32>(destination.extent.height),
    };
    const VkRenderPassBeginInfo begin{
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .pNext = nullptr,
        .renderPass = *target.render_pass,
        .framebuffer = *objects->framebuffer,
        .renderArea = area,
        .clearValueCount = 0,
        .pClearValues = nullptr,
    };
    cmd.BeginRenderPass(begin, VK_SUBPASS_CONTENTS_INLINE);
    cmd.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, *target.pipeline);
    cmd.PushDescriptorSetKHR(VK_PIPELINE_BIND_POINT_GRAPHICS, *pipeline_layout, 0,
                             std::span{&write, 1});
    cmd.SetViewport(0, std::span{&viewport, 1});
    cmd.SetScissor(0, std::span{&area, 1});
    cmd.PushConstants(*pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(TRIANGLE),
                      TRIANGLE.data());
    cmd.PushConstants(*pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT, VERTEX_PUSH_SIZE,
                      sizeof(scale), scale.data());
    cmd.Draw(3, 1, 0, 0);
    cmd.EndRenderPass();
    return objects;
}

}
