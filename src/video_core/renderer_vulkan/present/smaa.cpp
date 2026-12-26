// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <list>

#include "common/assert.h"
#include <ranges>

#include "video_core/renderer_vulkan/present/smaa.h"
#include "video_core/renderer_vulkan/present/util.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/smaa_area_tex.h"
#include "video_core/smaa_search_tex.h"
#include "video_core/vulkan_common/vulkan_device.h"

#include "video_core/host_shaders/smaa_blending_weight_calculation_frag_spv.h"
#include "video_core/host_shaders/smaa_blending_weight_calculation_vert_spv.h"
#include "video_core/host_shaders/smaa_edge_detection_frag_spv.h"
#include "video_core/host_shaders/smaa_edge_detection_vert_spv.h"
#include "video_core/host_shaders/smaa_neighborhood_blending_frag_spv.h"
#include "video_core/host_shaders/smaa_neighborhood_blending_vert_spv.h"

namespace Vulkan {

SMAA::SMAA(const Device& device, MemoryAllocator& allocator, size_t image_count, VkExtent2D extent,
           VkImageUsageFlags extra_usage)
    : m_allocator(allocator)
    , m_extent(extent)
    , m_image_count(u32(image_count))
{
    CreateImages(device, extra_usage);
    CreateRenderPasses(device);
    CreateSampler(device);
    CreateShaders(device);
    CreateDescriptorPool(device);
    CreateDescriptorSetLayouts(device);
    CreateDescriptorSets(device);
    CreatePipelineLayouts(device);
    CreatePipelines(device);
}

SMAA::~SMAA() = default;

void SMAA::CreateImages(const Device& device, VkImageUsageFlags extra_usage) {
    static constexpr VkExtent2D area_extent{AREATEX_WIDTH, AREATEX_HEIGHT};
    static constexpr VkExtent2D search_extent{SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT};

    m_static_images[Area] = CreateWrappedImage(m_allocator, area_extent, VK_FORMAT_R8G8_UNORM);
    m_static_images[Search] = CreateWrappedImage(m_allocator, search_extent, VK_FORMAT_R8_UNORM);

    m_static_image_views[Area] =
        CreateWrappedImageView(device, m_static_images[Area], VK_FORMAT_R8G8_UNORM);
    m_static_image_views[Search] =
        CreateWrappedImageView(device, m_static_images[Search], VK_FORMAT_R8_UNORM);

    for (u32 i = 0; i < m_image_count; i++) {
        Images& images = m_dynamic_images.emplace_back();

        images.images[Blend] =
            CreateWrappedImage(m_allocator, m_extent, VK_FORMAT_R16G16B16A16_SFLOAT);
        images.images[Edges] = CreateWrappedImage(m_allocator, m_extent, VK_FORMAT_R16G16_SFLOAT);
        images.images[Output] = CreateWrappedImage(
            m_allocator, m_extent, VK_FORMAT_R16G16B16A16_SFLOAT, extra_usage);

        images.image_views[Blend] =
            CreateWrappedImageView(device, images.images[Blend], VK_FORMAT_R16G16B16A16_SFLOAT);
        images.image_views[Edges] =
            CreateWrappedImageView(device, images.images[Edges], VK_FORMAT_R16G16_SFLOAT);
        images.image_views[Output] =
            CreateWrappedImageView(device, images.images[Output], VK_FORMAT_R16G16B16A16_SFLOAT);
    }
}

void SMAA::CreateRenderPasses(const Device& device) {
    m_renderpasses[EdgeDetection] = CreateWrappedRenderPass(device, VK_FORMAT_R16G16_SFLOAT);
    m_renderpasses[BlendingWeightCalculation] =
        CreateWrappedRenderPass(device, VK_FORMAT_R16G16B16A16_SFLOAT);
    m_renderpasses[NeighborhoodBlending] =
        CreateWrappedRenderPass(device, VK_FORMAT_R16G16B16A16_SFLOAT);

    for (auto& images : m_dynamic_images) {
        images.framebuffers[EdgeDetection] = CreateWrappedFramebuffer(
            device, m_renderpasses[EdgeDetection], images.image_views[Edges], m_extent);

        images.framebuffers[BlendingWeightCalculation] =
            CreateWrappedFramebuffer(device, m_renderpasses[BlendingWeightCalculation],
                                     images.image_views[Blend], m_extent);

        images.framebuffers[NeighborhoodBlending] = CreateWrappedFramebuffer(
            device, m_renderpasses[NeighborhoodBlending], images.image_views[Output], m_extent);
    }
}

void SMAA::CreateSampler(const Device& device) {
    m_sampler = CreateWrappedSampler(device);
}

void SMAA::CreateShaders(const Device& device) {
    static constexpr std::array vert_shader_sources{
        ARRAY_TO_SPAN(SMAA_EDGE_DETECTION_VERT_SPV),
        ARRAY_TO_SPAN(SMAA_BLENDING_WEIGHT_CALCULATION_VERT_SPV),
        ARRAY_TO_SPAN(SMAA_NEIGHBORHOOD_BLENDING_VERT_SPV),
    };
    static constexpr std::array frag_shader_sources{
        ARRAY_TO_SPAN(SMAA_EDGE_DETECTION_FRAG_SPV),
        ARRAY_TO_SPAN(SMAA_BLENDING_WEIGHT_CALCULATION_FRAG_SPV),
        ARRAY_TO_SPAN(SMAA_NEIGHBORHOOD_BLENDING_FRAG_SPV),
    };

    for (size_t i = 0; i < MaxSMAAStage; i++) {
        m_vertex_shaders[i] = CreateWrappedShaderModule(device, vert_shader_sources[i]);
        m_fragment_shaders[i] = CreateWrappedShaderModule(device, frag_shader_sources[i]);
    }
}

void SMAA::CreateDescriptorPool(const Device& device) {

    m_descriptor_pool = CreateWrappedDescriptorPool(device, 6 * m_image_count, 3 * m_image_count);
}

void SMAA::CreateDescriptorSetLayouts(const Device& device) {
    m_descriptor_set_layouts[EdgeDetection] =
        CreateWrappedDescriptorSetLayout(device, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER});
    m_descriptor_set_layouts[BlendingWeightCalculation] =
        CreateWrappedDescriptorSetLayout(device, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER});
    m_descriptor_set_layouts[NeighborhoodBlending] =
        CreateWrappedDescriptorSetLayout(device, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER});
}

void SMAA::CreateDescriptorSets(const Device& device) {
    std::vector<VkDescriptorSetLayout> layouts(m_descriptor_set_layouts.size());
    std::ranges::transform(m_descriptor_set_layouts, layouts.begin(),
                           [](auto& layout) { return *layout; });

    for (auto& images : m_dynamic_images) {
        images.descriptor_sets = CreateWrappedDescriptorSets(m_descriptor_pool, layouts);
    }
}

void SMAA::CreatePipelineLayouts(const Device& device) {
    for (size_t i = 0; i < MaxSMAAStage; i++) {
        m_pipeline_layouts[i] = CreateWrappedPipelineLayout(device, m_descriptor_set_layouts[i]);
    }
}

void SMAA::CreatePipelines(const Device& device) {
    for (size_t i = 0; i < MaxSMAAStage; i++) {
        m_pipelines[i] =
            CreateWrappedPipeline(device, m_renderpasses[i], m_pipeline_layouts[i],
                                  std::tie(m_vertex_shaders[i], m_fragment_shaders[i]));
    }
}

void SMAA::UpdateDescriptorSets(const Device& device, VkImageView image_view, size_t image_index,
                                const vk::DescriptorSets& sets) {
    Images& images = m_dynamic_images[image_index];
    std::vector<VkDescriptorImageInfo> image_infos;
    std::vector<VkWriteDescriptorSet> updates;
    image_infos.reserve(6);

    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, image_view,
                                               sets[EdgeDetection], 0));

    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, *images.image_views[Edges],
                                               sets[BlendingWeightCalculation],
                                               0));
    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, *m_static_image_views[Area],
                                               sets[BlendingWeightCalculation],
                                               1));
    updates.push_back(
        CreateWriteDescriptorSet(image_infos, *m_sampler, *m_static_image_views[Search],
                                 sets[BlendingWeightCalculation], 2));

    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, image_view,
                                               sets[NeighborhoodBlending], 0));
    updates.push_back(CreateWriteDescriptorSet(image_infos, *m_sampler, *images.image_views[Blend],
                                               sets[NeighborhoodBlending], 1));

    device.GetLogical().UpdateDescriptorSets(updates, {});
}

void SMAA::UploadImages(const Device& device, Scheduler& scheduler) {
    if (m_images_ready) {
        return;
    }

    static constexpr VkExtent2D area_extent{AREATEX_WIDTH, AREATEX_HEIGHT};
    static constexpr VkExtent2D search_extent{SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT};

    UploadImage(device, m_allocator, scheduler, m_static_images[Area], area_extent,
                VK_FORMAT_R8G8_UNORM, ARRAY_TO_SPAN(areaTexBytes));
    UploadImage(device, m_allocator, scheduler, m_static_images[Search], search_extent,
                VK_FORMAT_R8_UNORM, ARRAY_TO_SPAN(searchTexBytes));

    scheduler.Record([&](vk::CommandBuffer cmdbuf) {
        for (auto& images : m_dynamic_images) {
            for (size_t i = 0; i < MaxDynamicImage; i++) {
                ClearColorImage(cmdbuf, *images.images[i]);
            }
        }
    });
    scheduler.Finish();

    m_images_ready = true;
}

void SMAA::RecordDraw(vk::CommandBuffer& cmdbuf, VkImage input_image, size_t image_index,
                      const std::array<VkDescriptorSet, MaxSMAAStage>& sets) const {
    const Images& images = m_dynamic_images[image_index];
    const VkImage output_image = *images.images[Output];
    const VkImage edges_image = *images.images[Edges];
    const VkImage blend_image = *images.images[Blend];

    TransitionImageLayout(cmdbuf, input_image, VK_IMAGE_LAYOUT_GENERAL);
    TransitionImageLayout(cmdbuf, edges_image, VK_IMAGE_LAYOUT_GENERAL);
    BeginRenderPass(cmdbuf, *m_renderpasses[EdgeDetection], *images.framebuffers[EdgeDetection],
                    m_extent);
    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, *m_pipelines[EdgeDetection]);
    cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS,
                              *m_pipeline_layouts[EdgeDetection], 0,
                              sets[EdgeDetection], {});
    cmdbuf.Draw(3, 1, 0, 0);
    cmdbuf.EndRenderPass();

    TransitionImageLayout(cmdbuf, edges_image, VK_IMAGE_LAYOUT_GENERAL);
    TransitionImageLayout(cmdbuf, blend_image, VK_IMAGE_LAYOUT_GENERAL);
    BeginRenderPass(cmdbuf, *m_renderpasses[BlendingWeightCalculation],
                    *images.framebuffers[BlendingWeightCalculation], m_extent);
    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS,
                        *m_pipelines[BlendingWeightCalculation]);
    cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS,
                              *m_pipeline_layouts[BlendingWeightCalculation], 0,
                              sets[BlendingWeightCalculation], {});
    cmdbuf.Draw(3, 1, 0, 0);
    cmdbuf.EndRenderPass();

    TransitionImageLayout(cmdbuf, blend_image, VK_IMAGE_LAYOUT_GENERAL);
    TransitionImageLayout(cmdbuf, output_image, VK_IMAGE_LAYOUT_GENERAL);
    BeginRenderPass(cmdbuf, *m_renderpasses[NeighborhoodBlending],
                    *images.framebuffers[NeighborhoodBlending], m_extent);
    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, *m_pipelines[NeighborhoodBlending]);
    cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS,
                              *m_pipeline_layouts[NeighborhoodBlending], 0,
                              sets[NeighborhoodBlending], {});
    cmdbuf.Draw(3, 1, 0, 0);
    cmdbuf.EndRenderPass();
    TransitionImageLayout(cmdbuf, output_image, VK_IMAGE_LAYOUT_GENERAL);
}

void SMAA::Draw(const Device& device, Scheduler& scheduler, size_t image_index, VkImage* inout_image, VkImageView* inout_image_view) {
    Images& images = m_dynamic_images[image_index];
    const VkImage input_image = *inout_image;
    const std::array<VkDescriptorSet, MaxSMAAStage> sets{
        images.descriptor_sets[EdgeDetection],
        images.descriptor_sets[BlendingWeightCalculation],
        images.descriptor_sets[NeighborhoodBlending],
    };

    UploadImages(device, scheduler);
    UpdateDescriptorSets(device, *inout_image_view, image_index, images.descriptor_sets);

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([this, input_image, image_index, sets](vk::CommandBuffer cmdbuf) {
        RecordDraw(cmdbuf, input_image, image_index, sets);
    });

    *inout_image = *images.images[Output];
    *inout_image_view = *images.image_views[Output];
}

void SMAA::Record(const Device& device, vk::CommandBuffer cmdbuf, VkImage* inout_image,
                  VkImageView* inout_image_view, std::vector<std::shared_ptr<void>>& keepalive) {
    struct Descriptors {
        vk::DescriptorPool pool;
        vk::DescriptorSets sets;
    };
    std::array<VkDescriptorSetLayout, MaxSMAAStage> layouts;
    std::ranges::transform(m_descriptor_set_layouts, layouts.begin(),
                           [](const auto& layout) { return *layout; });
    auto descriptors = std::make_shared<Descriptors>();
    descriptors->pool = CreateWrappedDescriptorPool(device, 6, MaxSMAAStage);
    descriptors->sets = CreateWrappedDescriptorSets(descriptors->pool, layouts);
    UpdateDescriptorSets(device, *inout_image_view, 0, descriptors->sets);

    const Images& images = m_dynamic_images[0];
    if (!m_images_ready) {
        keepalive.push_back(std::make_shared<vk::Buffer>(
            RecordUploadImage(cmdbuf, m_allocator, *m_static_images[Area],
                              {AREATEX_WIDTH, AREATEX_HEIGHT}, ARRAY_TO_SPAN(areaTexBytes))));
        keepalive.push_back(std::make_shared<vk::Buffer>(
            RecordUploadImage(cmdbuf, m_allocator, *m_static_images[Search],
                              {SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT}, ARRAY_TO_SPAN(searchTexBytes))));
        RecordClearImages(cmdbuf, std::array{*images.images[Blend], *images.images[Output]});
        m_images_ready = true;
    }
    RecordClearImages(cmdbuf, std::array{*images.images[Edges]});
    RecordDraw(cmdbuf, *inout_image, 0,
               {descriptors->sets[EdgeDetection], descriptors->sets[BlendingWeightCalculation],
                descriptors->sets[NeighborhoodBlending]});
    keepalive.push_back(std::move(descriptors));

    *inout_image = *images.images[Output];
    *inout_image_view = *images.image_views[Output];
}

}
