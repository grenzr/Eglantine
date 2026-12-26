// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>

#include "common/common_types.h"

#include "video_core/host_shaders/fxaa_frag_spv.h"
#include "video_core/host_shaders/fxaa_vert_spv.h"
#include "video_core/renderer_vulkan/present/fxaa.h"
#include "video_core/renderer_vulkan/present/util.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {

FXAA::FXAA(const Device& device, MemoryAllocator& allocator, size_t image_count, VkExtent2D extent,
           VkImageUsageFlags extra_usage)
    : m_extent(extent)
    , m_image_count(u32(image_count))
{
    CreateImages(device, allocator, extra_usage);
    CreateRenderPasses(device);
    CreateSampler(device);
    CreateShaders(device);
    CreateDescriptorPool(device);
    CreateDescriptorSetLayouts(device);
    CreateDescriptorSets(device);
    CreatePipelineLayouts(device);
    CreatePipelines(device);
}

FXAA::~FXAA() = default;

void FXAA::CreateImages(const Device& device, MemoryAllocator& allocator,
                        VkImageUsageFlags extra_usage) {
    for (u32 i = 0; i < m_image_count; i++) {
        Image& image = m_dynamic_images.emplace_back();
        image.image = CreateWrappedImage(allocator, m_extent, VK_FORMAT_R16G16B16A16_SFLOAT,
                                         extra_usage);
        image.image_view = CreateWrappedImageView(device, image.image, VK_FORMAT_R16G16B16A16_SFLOAT);
    }
}

void FXAA::CreateRenderPasses(const Device& device) {
    m_renderpass = CreateWrappedRenderPass(device, VK_FORMAT_R16G16B16A16_SFLOAT);

    for (auto& image : m_dynamic_images) {
        image.framebuffer =
            CreateWrappedFramebuffer(device, m_renderpass, image.image_view, m_extent);
    }
}

void FXAA::CreateSampler(const Device& device) {
    m_sampler = CreateWrappedSampler(device);
}

void FXAA::CreateShaders(const Device& device) {
    m_vertex_shader = CreateWrappedShaderModule(device, FXAA_VERT_SPV);
    m_fragment_shader = CreateWrappedShaderModule(device, FXAA_FRAG_SPV);
}

void FXAA::CreateDescriptorPool(const Device& device) {
    m_descriptor_pool = CreateWrappedDescriptorPool(device, 2 * m_image_count, m_image_count);
}

void FXAA::CreateDescriptorSetLayouts(const Device& device) {
    m_descriptor_set_layout =
        CreateWrappedDescriptorSetLayout(device, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER});
}

void FXAA::CreateDescriptorSets(const Device& device) {
    VkDescriptorSetLayout layout = *m_descriptor_set_layout;

    for (auto& images : m_dynamic_images) {
        images.descriptor_sets = CreateWrappedDescriptorSets(m_descriptor_pool, {layout});
    }
}

void FXAA::CreatePipelineLayouts(const Device& device) {
    m_pipeline_layout = CreateWrappedPipelineLayout(device, m_descriptor_set_layout);
}

void FXAA::CreatePipelines(const Device& device) {
    m_pipeline = CreateWrappedPipeline(device, m_renderpass, m_pipeline_layout,
                                       std::tie(m_vertex_shader, m_fragment_shader));
}

void FXAA::UpdateDescriptorSets(const Device& device, VkImageView image_view,
                                VkDescriptorSet descriptor_set) {
    std::vector<VkDescriptorImageInfo> image_infos;
    std::vector<VkWriteDescriptorSet> updates;
    image_infos.reserve(2);

    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, image_view, descriptor_set, 0));
    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, image_view, descriptor_set, 1));

    device.GetLogical().UpdateDescriptorSets(updates, {});
}

void FXAA::UploadImages(const Device& device, Scheduler& scheduler) {
    if (m_images_ready) {
        return;
    }

    scheduler.Record([&](vk::CommandBuffer cmdbuf) {
        for (auto& image : m_dynamic_images) {
            ClearColorImage(cmdbuf, *image.image);
        }
    });
    scheduler.Finish();

    m_images_ready = true;
}

FXAA::PassDraw FXAA::MakeDraw(size_t image_index, VkImage input_image,
                              VkDescriptorSet descriptor_set) const {
    const Image& image{m_dynamic_images[image_index]};
    return {
        .input_image = input_image,
        .output_image = *image.image,
        .descriptor_set = descriptor_set,
        .framebuffer = *image.framebuffer,
        .renderpass = *m_renderpass,
        .pipeline = *m_pipeline,
        .layout = *m_pipeline_layout,
        .extent = m_extent,
        .area = m_area.width != 0 ? m_area : m_extent,
    };
}

void FXAA::RecordDraw(vk::CommandBuffer& cmdbuf, const PassDraw& draw) {
    TransitionImageLayout(cmdbuf, draw.input_image, VK_IMAGE_LAYOUT_GENERAL);
    TransitionImageLayout(cmdbuf, draw.output_image, VK_IMAGE_LAYOUT_GENERAL);
    BeginRenderPass(cmdbuf, draw.renderpass, draw.framebuffer, draw.extent, draw.area);
    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, draw.pipeline);
    cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS, draw.layout, 0, draw.descriptor_set,
                              {});
    cmdbuf.Draw(3, 1, 0, 0);
    cmdbuf.EndRenderPass();
    TransitionImageLayout(cmdbuf, draw.output_image, VK_IMAGE_LAYOUT_GENERAL);
}

void FXAA::Draw(const Device& device, Scheduler& scheduler, size_t image_index, VkImage* inout_image, VkImageView* inout_image_view) {
    const Image& image{m_dynamic_images[image_index]};
    const PassDraw draw{MakeDraw(image_index, *inout_image, image.descriptor_sets[0])};

    UploadImages(device, scheduler);
    UpdateDescriptorSets(device, *inout_image_view, draw.descriptor_set);

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([draw](vk::CommandBuffer cmdbuf) { RecordDraw(cmdbuf, draw); });

    *inout_image = *image.image;
    *inout_image_view = *image.image_view;
}

void FXAA::Record(const Device& device, vk::CommandBuffer cmdbuf, VkImage* inout_image,
                  VkImageView* inout_image_view, std::vector<std::shared_ptr<void>>& keepalive) {
    struct Descriptors {
        vk::DescriptorPool pool;
        vk::DescriptorSets sets;
    };
    auto descriptors = std::make_shared<Descriptors>();
    descriptors->pool = CreateWrappedDescriptorPool(device, 2, 1);
    descriptors->sets = CreateWrappedDescriptorSets(descriptors->pool, *m_descriptor_set_layout);
    UpdateDescriptorSets(device, *inout_image_view, descriptors->sets[0]);

    const Image& image{m_dynamic_images[0]};
    if (!m_images_ready) {
        RecordClearImages(cmdbuf, std::array{*image.image});
        m_images_ready = true;
    }
    RecordDraw(cmdbuf, MakeDraw(0, *inout_image, descriptors->sets[0]));
    keepalive.push_back(std::move(descriptors));

    *inout_image = *image.image;
    *inout_image_view = *image.image_view;
}

}
