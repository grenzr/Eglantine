// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "common/assert.h"
#include "common/cityhash.h"
#include "common/common_types.h"
#include "common/logging.h"
#include "common/switches.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_stereo_image_replay.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/surface.h"
#include "video_core/texture_cache/types.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {

using Shader::Backend::SPIRV::NUM_TEXTURE_AND_IMAGE_SCALING_WORDS;

inline void ReportPipelineBuild(const char* kind, u64 hash,
                                std::chrono::steady_clock::time_point queued,
                                std::chrono::steady_clock::time_point started) {
    static std::atomic<u32> logged{};
    const auto now = std::chrono::steady_clock::now();
    const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
    if ((now - queued > std::chrono::milliseconds{50}) && logged.fetch_add(1) < 400) {
        LOG_INFO(Render_Vulkan, "{} pipeline {:016x}: {:.1f} ms in the worker queue, {:.1f} ms to build",
                 kind, hash, ms(started - queued), ms(now - started));
    }
}

inline void ReportPipelineBuildWait(const char* kind, u64 hash,
                                    std::chrono::steady_clock::time_point begin,
                                    std::string_view details = {}) {
    static std::atomic<u32> logged{};
    const auto elapsed = std::chrono::steady_clock::now() - begin;
    if (elapsed > std::chrono::milliseconds{2} && logged.fetch_add(1) < 400) {
        LOG_INFO(Render_Vulkan,
                 "Submission thread waited {:.1f} ms for {} pipeline {:016x} to finish building{}",
                 std::chrono::duration<double, std::milli>(elapsed).count(), kind, hash, details);
    }
}

[[nodiscard]] inline std::optional<PixelFormat> PixelFormatFromImageFormat(
    Shader::ImageFormat format) {
    switch (format) {
    case Shader::ImageFormat::Typeless:
        return std::nullopt;
    case Shader::ImageFormat::R8_UINT:
        return PixelFormat::R8_UINT;
    case Shader::ImageFormat::R8_SINT:
        return PixelFormat::R8_SINT;
    case Shader::ImageFormat::R16_UINT:
        return PixelFormat::R16_UINT;
    case Shader::ImageFormat::R16_SINT:
        return PixelFormat::R16_SINT;
    case Shader::ImageFormat::R32_UINT:
        return PixelFormat::R32_UINT;
    case Shader::ImageFormat::R32G32_UINT:
        return PixelFormat::R32G32_UINT;
    case Shader::ImageFormat::R32G32B32A32_UINT:
        return PixelFormat::R32G32B32A32_UINT;
    }
    return std::nullopt;
}

[[nodiscard]] inline VkDeviceSize DescriptorSizeForType(const Device& device,
                                                        VkDescriptorType type) {
    const auto& props = device.DescriptorBufferProperties();
    const bool robust = device.IsRobustBufferAccessEnabled();
    switch (type) {
    case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        return robust ? props.robustUniformBufferDescriptorSize : props.uniformBufferDescriptorSize;
    case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
        return robust ? props.robustStorageBufferDescriptorSize : props.storageBufferDescriptorSize;
    case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
        return robust ? props.robustUniformTexelBufferDescriptorSize
                      : props.uniformTexelBufferDescriptorSize;
    case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
        return robust ? props.robustStorageTexelBufferDescriptorSize
                      : props.storageTexelBufferDescriptorSize;
    case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        return props.combinedImageSamplerDescriptorSize;
    case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
        return props.storageImageDescriptorSize;
    default:
        return 0;
    }
}

struct DescriptorBufferBinding {
    VkDescriptorType type;
    u32 count;
    VkDeviceSize offset;
    VkDeviceSize stride;
};

struct DescriptorBufferLayout {
    VkDeviceSize size{};
    boost::container::small_vector<DescriptorBufferBinding, 32> bindings;

    [[nodiscard]] bool Empty() const noexcept {
        return bindings.empty();
    }
};

inline void WriteDescriptorBuffer(const Device& device, const DescriptorBufferLayout& layout,
                                  const DescriptorUpdateEntry* payload, u8* host) {
    const vk::Device& dev = device.GetLogical();
    for (const DescriptorBufferBinding& binding : layout.bindings) {
        for (u32 index = 0; index < binding.count; ++index) {
            const DescriptorUpdateEntry& entry = *(payload++);
            const VkDescriptorAddressInfoEXT address_info{
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT,
                .pNext = nullptr,
                .address = entry.address.address,
                .range = entry.address.range,
                .format = entry.address.format,
            };
            VkDescriptorGetInfoEXT get_info{
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
                .pNext = nullptr,
                .type = binding.type,
                .data{},
            };
            switch (binding.type) {
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
                get_info.data.pUniformBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
                get_info.data.pStorageBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
                get_info.data.pUniformTexelBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
                get_info.data.pStorageTexelBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
                get_info.data.pCombinedImageSampler = &entry.image;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
                get_info.data.pStorageImage = &entry.image;
                break;
            default:
                continue;
            }
            dev.GetDescriptorEXT(get_info, binding.stride,
                                 host + binding.offset + index * binding.stride);
        }
    }
}

inline void WriteDescriptorBuffer(const Device& device, const DescriptorBufferLayout& layout,
                                  const DescriptorUpdateEntry* payload, u8* host,
                                  std::vector<DescriptorUpdateEntry>& cached_payload,
                                  std::vector<u8>& cached_bytes, bool can_diff) {
    const vk::Device& dev = device.GetLogical();
    const size_t total_size = static_cast<size_t>(layout.size);
    if (!can_diff || cached_bytes.size() != total_size) {
        cached_bytes.resize(total_size);
        can_diff = false;
    }
    u8* const cache_dst = cached_bytes.data();
    size_t flat_index = 0;
    for (const DescriptorBufferBinding& binding : layout.bindings) {
        for (u32 index = 0; index < binding.count; ++index, ++flat_index) {
            const DescriptorUpdateEntry& entry = payload[flat_index];
            if (can_diff && cached_payload[flat_index].raw == entry.raw) {
                continue;
            }
            cached_payload[flat_index] = entry;
            const VkDescriptorAddressInfoEXT address_info{
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT,
                .pNext = nullptr,
                .address = entry.address.address,
                .range = entry.address.range,
                .format = entry.address.format,
            };
            VkDescriptorGetInfoEXT get_info{
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
                .pNext = nullptr,
                .type = binding.type,
                .data{},
            };
            switch (binding.type) {
            case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
                get_info.data.pUniformBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
                get_info.data.pStorageBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
                get_info.data.pUniformTexelBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
                get_info.data.pStorageTexelBuffer = &address_info;
                break;
            case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
                get_info.data.pCombinedImageSampler = &entry.image;
                break;
            case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
                get_info.data.pStorageImage = &entry.image;
                break;
            default:
                continue;
            }
            dev.GetDescriptorEXT(get_info, binding.stride,
                                 cache_dst + binding.offset + index * binding.stride);
        }
    }
    if (total_size != 0) {
        std::memcpy(host, cache_dst, total_size);
    }
}

[[nodiscard]] inline u32 NumDescriptorEntries(const Shader::Info& info) {
    return Shader::NumDescriptors(info.constant_buffer_descriptors) +
           Shader::NumDescriptors(info.storage_buffers_descriptors) +
           Shader::NumDescriptors(info.texture_buffer_descriptors) +
           Shader::NumDescriptors(info.image_buffer_descriptors) +
           Shader::NumDescriptors(info.texture_descriptors) +
           Shader::NumDescriptors(info.image_descriptors);
}

[[nodiscard]] inline bool UsesSeparateTextureArrays(const Device& device) {
    static const bool disabled = [] {
        const char* const value = Common::Switch::Get("EDEN_NX2_NO_SEPARATE_ARRAYS");
        return value != nullptr && value[0] != '\0' && value[0] != '0';
    }();
    (void)device;
    return !disabled;
}

[[nodiscard]] inline bool StageSeparatesTextureArrays(VkShaderStageFlags stage) noexcept {
    return (stage & (VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT |
                     VK_SHADER_STAGE_MESH_BIT_EXT)) == 0;
}

struct PipelineLayouts {
    vk::DescriptorSetLayout set_layout;
    vk::DescriptorSetLayout empty_set_layout;
    vk::DescriptorSetLayout separate_set;
    DescriptorBufferLayout buffer_layout;
    vk::PipelineLayout pipeline_layout;
    vk::DescriptorUpdateTemplate update_template;
};

class DescriptorLayoutBuilder {
public:
    DescriptorLayoutBuilder(const Device& device_)
        : device{&device_}, separate_arrays{UsesSeparateTextureArrays(device_)} {}

    bool CanUsePushDescriptor() const noexcept {
        if (!device->IsKhrPushDescriptorSupported() ||
            num_descriptors > device->MaxPushDescriptors()) {
            return false;
        }
        return !device->IsExtDescriptorBufferSupported() ||
               device->DescriptorBufferProperties().bufferlessPushDescriptors;
    }

    bool CanUseDescriptorBuffer() const noexcept {
        const auto& props = device->DescriptorBufferProperties();
        if (!device->IsExtDescriptorBufferSupported() || bindings.empty() ||
            !props.combinedImageSamplerDescriptorSingleArray) {
            return false;
        }
        return !props.bufferlessPushDescriptors || !CanUsePushDescriptor();
    }

    DescriptorBufferLayout MakeDescriptorBufferLayout(VkDescriptorSetLayout layout) const {
        DescriptorBufferLayout result;
        if (!layout) {
            return result;
        }
        const vk::Device& dev = device->GetLogical();
        result.size = dev.GetDescriptorSetLayoutSizeEXT(layout);
        result.bindings.reserve(bindings.size());
        for (const VkDescriptorSetLayoutBinding& entry : bindings) {
            result.bindings.push_back(DescriptorBufferBinding{
                .type = entry.descriptorType,
                .count = entry.descriptorCount,
                .offset = dev.GetDescriptorSetLayoutBindingOffsetEXT(layout, entry.binding),
                .stride = DescriptorSizeForType(*device, entry.descriptorType),
            });
        }
        return result;
    }

    vk::DescriptorSetLayout CreateDescriptorSetLayout(bool use_push_descriptor,
                                                      bool use_descriptor_buffer = false) const {
        if (bindings.empty()) {
            return nullptr;
        }
        VkDescriptorSetLayoutCreateFlags flags = 0;
        if (use_push_descriptor) {
            flags |= VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        }
        if (use_descriptor_buffer) {
            flags |= VK_DESCRIPTOR_SET_LAYOUT_CREATE_DESCRIPTOR_BUFFER_BIT_EXT;
        }
        boost::container::small_vector<VkDescriptorBindingFlags, 32> binding_flags;
        VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags_ci{};
        const void* pnext = nullptr;
        if (!use_push_descriptor && device->IsDescriptorBindingPartiallyBoundSupported()) {
            binding_flags.assign(bindings.size(), VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT);
            binding_flags_ci = {
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
                .pNext = nullptr,
                .bindingCount = static_cast<u32>(binding_flags.size()),
                .pBindingFlags = binding_flags.data(),
            };
            pnext = &binding_flags_ci;
        }
        return device->GetLogical().CreateDescriptorSetLayout({
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext = pnext,
            .flags = flags,
            .bindingCount = static_cast<u32>(bindings.size()),
            .pBindings = bindings.data(),
        });
    }

    vk::DescriptorSetLayout CreateSeparateSetLayout() const {
        if (separate_bindings.empty()) {
            return nullptr;
        }
        return device->GetLogical().CreateDescriptorSetLayout({
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .bindingCount = static_cast<u32>(separate_bindings.size()),
            .pBindings = separate_bindings.data(),
        });
    }

    const ComputePipelineLayoutCache::Entry& GetLayouts(ComputePipelineLayoutCache& cache,
                                                        bool use_push_descriptor,
                                                        bool use_descriptor_buffer = false) const {
        return cache.Get(
            ComputePipelineLayoutCache::MakeKey(use_push_descriptor, use_descriptor_buffer,
                                                is_compute, uses_mesh, mesh_emulation,
                                                std::span(bindings.data(), bindings.size())),
            [&] {
                ComputePipelineLayoutCache::Entry entry;
                entry.set = CreateDescriptorSetLayout(use_push_descriptor, use_descriptor_buffer);
                entry.pipeline = CreatePipelineLayout(*entry.set);
                return entry;
            });
    }

    vk::DescriptorUpdateTemplate CreateTemplate(VkDescriptorSetLayout descriptor_set_layout,
                                                VkPipelineLayout pipeline_layout,
                                                bool use_push_descriptor) const {
        if (entries.empty()) {
            return nullptr;
        }
        const VkDescriptorUpdateTemplateType type =
            use_push_descriptor ? VK_DESCRIPTOR_UPDATE_TEMPLATE_TYPE_PUSH_DESCRIPTORS_KHR
                                : VK_DESCRIPTOR_UPDATE_TEMPLATE_TYPE_DESCRIPTOR_SET;
        return device->GetLogical().CreateDescriptorUpdateTemplate({
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_UPDATE_TEMPLATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .descriptorUpdateEntryCount = static_cast<u32>(entries.size()),
            .pDescriptorUpdateEntries = entries.data(),
            .templateType = type,
            .descriptorSetLayout = descriptor_set_layout,
            .pipelineBindPoint =
                is_compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS,
            .pipelineLayout = pipeline_layout,
            .set = 0,
        });
    }

    struct FromKeyResult;
    [[nodiscard]] static std::optional<FromKeyResult> FromKey(const Device& device,
                                                              std::span<const u32> key);

    [[nodiscard]] std::vector<u32> LayoutKey(bool use_push_descriptor,
                                             bool use_descriptor_buffer) const {
        std::vector<u32> key;
        key.reserve(2 + (bindings.size() + separate_bindings.size()) * 4);
        key.push_back(u32{use_push_descriptor} | u32{use_descriptor_buffer} << 1 |
                      u32{is_compute} << 2 | u32{uses_mesh} << 3 | u32{mesh_emulation} << 4 |
                      u32{uses_bindless_table} << 5);
        key.push_back(static_cast<u32>(separate_bindings.size()));
        for (const VkDescriptorSetLayoutBinding& entry : bindings) {
            key.push_back(entry.binding);
            key.push_back(static_cast<u32>(entry.descriptorType));
            key.push_back(entry.descriptorCount);
            key.push_back(entry.stageFlags);
        }
        for (const VkDescriptorSetLayoutBinding& entry : separate_bindings) {
            key.push_back(entry.binding);
            key.push_back(static_cast<u32>(entry.descriptorType));
            key.push_back(entry.descriptorCount);
            key.push_back(entry.stageFlags);
        }
        return key;
    }

    [[nodiscard]] std::shared_ptr<PipelineLayouts> CreateLayouts(bool use_push_descriptor,
                                                                 bool use_descriptor_buffer) const;

    void UseBindlessTable(VkDescriptorSetLayout layout) noexcept {
        bindless_set_layout = layout;
    }

    [[nodiscard]] bool UsesBindlessTable() const noexcept {
        return uses_bindless_table;
    }

    struct SeparateArray {
        u32 binding;
        u32 count;
    };

    [[nodiscard]] std::span<const SeparateArray> SeparateArrays() const noexcept {
        return {separate_arrays_list.data(), separate_arrays_list.size()};
    }

    [[nodiscard]] std::span<const VkDescriptorSetLayoutBinding> SeparateBindings() const noexcept {
        return {separate_bindings.data(), separate_bindings.size()};
    }

    vk::PipelineLayout CreatePipelineLayout(
        std::span<const VkDescriptorSetLayout> set_layouts) const {
        using Shader::Backend::SPIRV::RenderAreaLayout;
        using Shader::Backend::SPIRV::RescalingLayout;
        const u32 size_offset = is_compute ? sizeof(RescalingLayout::down_factor) : 0u;
        const VkPushConstantRange range{
            .stageFlags = static_cast<VkShaderStageFlags>(
                is_compute ? VK_SHADER_STAGE_COMPUTE_BIT
                : mesh_emulation
                    ? VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT
                    : (uses_mesh ? VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_TASK_BIT_EXT |
                                       VK_SHADER_STAGE_MESH_BIT_EXT
                                 : VK_SHADER_STAGE_ALL_GRAPHICS)),
            .offset = 0,
            .size = static_cast<u32>(sizeof(RescalingLayout)) - size_offset +
                    static_cast<u32>(sizeof(RenderAreaLayout)),
        };
        return device->GetLogical().CreatePipelineLayout({
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .setLayoutCount = static_cast<u32>(set_layouts.size()),
            .pSetLayouts = set_layouts.empty() ? nullptr : set_layouts.data(),
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &range,
        });
    }

    vk::PipelineLayout CreatePipelineLayout(VkDescriptorSetLayout descriptor_set_layout) const {
        if (descriptor_set_layout == VK_NULL_HANDLE) {
            return CreatePipelineLayout(std::span<const VkDescriptorSetLayout>{});
        }
        return CreatePipelineLayout(std::span{&descriptor_set_layout, 1});
    }

    void EnableMeshEmulation() noexcept {
        mesh_emulation = true;
    }

    void AddMeshEmulationOutput(u32 output_binding) {
        bindings.push_back({
            .binding = output_binding,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_COMPUTE_BIT,
            .pImmutableSamplers = nullptr,
        });
        entries.push_back({
            .dstBinding = output_binding,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .offset = offset,
            .stride = sizeof(DescriptorUpdateEntry),
        });
        binding = (std::max)(binding, output_binding + 1);
        ++num_descriptors;
        offset += sizeof(DescriptorUpdateEntry);
    }

    void Add(const Shader::Info& info, VkShaderStageFlags stage) {
        is_compute |= (stage & VK_SHADER_STAGE_COMPUTE_BIT) != 0 && !mesh_emulation;
        uses_mesh |= (stage & (VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT)) != 0;

        Add(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stage, info.constant_buffer_descriptors);
        Add(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, stage, info.storage_buffers_descriptors);
        Add(VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, stage, info.texture_buffer_descriptors);
        Add(VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, stage, info.image_buffer_descriptors);
        if (separate_arrays && StageSeparatesTextureArrays(stage)) {
            AddTextures(stage, info.texture_descriptors);
        } else {
            Add(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, stage, info.texture_descriptors);
        }
        Add(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, stage, info.image_descriptors);
        uses_bindless_table |= std::ranges::any_of(
            info.texture_descriptors, [](const auto& desc) { return desc.bindless; });
    }

private:
    void AddTextures(VkShaderStageFlags stage, const Shader::TextureDescriptors& descriptors) {
        for (const auto& desc : descriptors) {
            if (desc.bindless) {
                continue;
            }
            if (!Shader::IsSeparateTextureArray(desc)) {
                Add(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, stage, std::span(&desc, 1));
                continue;
            }
            const u32 separate_binding = static_cast<u32>(separate_bindings.size());
            separate_bindings.push_back({
                .binding = separate_binding,
                .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                .descriptorCount = desc.count,
                .stageFlags = stage,
                .pImmutableSamplers = nullptr,
            });
            separate_arrays_list.push_back({separate_binding, desc.count});
        }
    }

    template <typename Descriptors>
    void Add(VkDescriptorType type, VkShaderStageFlags stage, const Descriptors& descriptors) {
        const size_t num{descriptors.size()};
        for (size_t i = 0; i < num; ++i) {
            if constexpr (requires { descriptors[i].bindless; }) {
                if (descriptors[i].bindless) {
                    continue;
                }
            }
            bindings.push_back({
                .binding = binding,
                .descriptorType = type,
                .descriptorCount = descriptors[i].count,
                .stageFlags = stage,
                .pImmutableSamplers = nullptr,
            });
            entries.push_back({
                .dstBinding = binding,
                .dstArrayElement = 0,
                .descriptorCount = descriptors[i].count,
                .descriptorType = type,
                .offset = offset,
                .stride = sizeof(DescriptorUpdateEntry),
            });
            ++binding;
            num_descriptors += descriptors[i].count;
            offset += sizeof(DescriptorUpdateEntry) * descriptors[i].count;
        }
    }

    const Device* device{};
    bool separate_arrays{};
    bool is_compute{};
    bool uses_mesh{};
    bool mesh_emulation{};
    bool uses_bindless_table{};
    VkDescriptorSetLayout bindless_set_layout{};
    boost::container::small_vector<VkDescriptorSetLayoutBinding, 4> separate_bindings;
    boost::container::small_vector<SeparateArray, 4> separate_arrays_list;
    boost::container::small_vector<VkDescriptorSetLayoutBinding, 32> bindings;
    boost::container::small_vector<VkDescriptorUpdateTemplateEntry, 32> entries;
    u32 binding{};
    u32 num_descriptors{};
    size_t offset{};
};

struct DescriptorLayoutBuilder::FromKeyResult {
    DescriptorLayoutBuilder builder;
    bool use_push_descriptor;
    bool use_descriptor_buffer;
};

inline std::optional<DescriptorLayoutBuilder::FromKeyResult> DescriptorLayoutBuilder::FromKey(
    const Device& device, std::span<const u32> key) {
    if (key.size() < 2 || (key.size() - 2) % 4 != 0) {
        return std::nullopt;
    }
    const u32 flags = key[0];
    const u32 separate_count = key[1];
    const size_t total_entries = (key.size() - 2) / 4;
    if (separate_count > total_entries) {
        return std::nullopt;
    }
    FromKeyResult result{DescriptorLayoutBuilder{device}, (flags & 1) != 0, (flags & 2) != 0};
    DescriptorLayoutBuilder& builder = result.builder;
    builder.is_compute = (flags & 4) != 0;
    builder.uses_mesh = (flags & 8) != 0;
    if ((flags & 16) != 0 || (flags & ~31U) != 0 || builder.is_compute ||
        (builder.uses_mesh && !device.IsExtMeshShaderSupported())) {
        return std::nullopt;
    }
    const size_t normal_entries = total_entries - separate_count;
    for (size_t entry = 0; entry < normal_entries; ++entry) {
        const size_t index = 2 + entry * 4;
        const u32 count = key[index + 2];
        builder.bindings.push_back({
            .binding = key[index],
            .descriptorType = static_cast<VkDescriptorType>(key[index + 1]),
            .descriptorCount = count,
            .stageFlags = key[index + 3],
            .pImmutableSamplers = nullptr,
        });
        builder.entries.push_back({
            .dstBinding = key[index],
            .dstArrayElement = 0,
            .descriptorCount = count,
            .descriptorType = static_cast<VkDescriptorType>(key[index + 1]),
            .offset = builder.offset,
            .stride = sizeof(DescriptorUpdateEntry),
        });
        builder.binding = (std::max)(builder.binding, key[index] + 1);
        builder.num_descriptors += count;
        builder.offset += sizeof(DescriptorUpdateEntry) * count;
    }
    for (size_t entry = 0; entry < separate_count; ++entry) {
        const size_t index = 2 + (normal_entries + entry) * 4;
        const u32 count = key[index + 2];
        if (static_cast<VkDescriptorType>(key[index + 1]) !=
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) {
            return std::nullopt;
        }
        builder.separate_bindings.push_back({
            .binding = key[index],
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .descriptorCount = count,
            .stageFlags = key[index + 3],
            .pImmutableSamplers = nullptr,
        });
        builder.separate_arrays_list.push_back({key[index], count});
    }
    if (separate_count != 0 && result.use_descriptor_buffer) {
        return std::nullopt;
    }
    if ((result.use_push_descriptor && !builder.CanUsePushDescriptor()) ||
        (result.use_descriptor_buffer && !builder.CanUseDescriptorBuffer())) {
        return std::nullopt;
    }
    return result;
}

inline std::shared_ptr<PipelineLayouts> DescriptorLayoutBuilder::CreateLayouts(
    bool use_push_descriptor, bool use_descriptor_buffer) const {
    auto layouts = std::make_shared<PipelineLayouts>();
    layouts->set_layout = CreateDescriptorSetLayout(use_push_descriptor, use_descriptor_buffer);
    if (use_descriptor_buffer) {
        layouts->buffer_layout = MakeDescriptorBufferLayout(*layouts->set_layout);
    }
    layouts->separate_set = CreateSeparateSetLayout();
    const VkDescriptorSetLayout raw_set_layout = *layouts->set_layout;
    const bool has_separate = *layouts->separate_set != VK_NULL_HANDLE;
    const bool need_empty_set_layout = raw_set_layout == VK_NULL_HANDLE &&
                                       (uses_bindless_table || has_separate);
    if (need_empty_set_layout || (has_separate && !uses_bindless_table)) {
        layouts->empty_set_layout = device->GetLogical().CreateDescriptorSetLayout({
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .bindingCount = 0,
            .pBindings = nullptr,
        });
    }
    const VkDescriptorSetLayout set_layout =
        raw_set_layout != VK_NULL_HANDLE ? raw_set_layout : *layouts->empty_set_layout;
    if (has_separate) {
        if (uses_bindless_table) {
            ASSERT(bindless_set_layout != VK_NULL_HANDLE);
            const std::array<VkDescriptorSetLayout, 3> set_layouts{
                set_layout, bindless_set_layout, *layouts->separate_set};
            layouts->pipeline_layout = CreatePipelineLayout(std::span{set_layouts});
        } else {
            ASSERT(*layouts->empty_set_layout != VK_NULL_HANDLE);
            const std::array<VkDescriptorSetLayout, 3> set_layouts{
                set_layout, *layouts->empty_set_layout, *layouts->separate_set};
            layouts->pipeline_layout = CreatePipelineLayout(std::span{set_layouts});
        }
    } else if (uses_bindless_table) {
        ASSERT(set_layout != VK_NULL_HANDLE && bindless_set_layout != VK_NULL_HANDLE);
        const std::array<VkDescriptorSetLayout, 2> set_layouts{set_layout, bindless_set_layout};
        layouts->pipeline_layout = CreatePipelineLayout(std::span{set_layouts});
    } else {
        layouts->pipeline_layout = CreatePipelineLayout(set_layout);
    }
    if (!use_descriptor_buffer) {
        layouts->update_template =
            CreateTemplate(*layouts->set_layout, *layouts->pipeline_layout, use_push_descriptor);
    }
    return layouts;
}

class PipelineLayoutCache {
public:
    [[nodiscard]] std::shared_ptr<const PipelineLayouts> Get(const DescriptorLayoutBuilder& builder,
                                                             bool use_push_descriptor,
                                                             bool use_descriptor_buffer) {
        std::vector<u32> key = builder.LayoutKey(use_push_descriptor, use_descriptor_buffer);
        {
            std::scoped_lock lock{mutex};
            if (const auto it = layouts.find(key); it != layouts.end()) {
                ++shared;
                return it->second;
            }
        }
        std::shared_ptr<const PipelineLayouts> made =
            builder.CreateLayouts(use_push_descriptor, use_descriptor_buffer);
        std::scoped_lock lock{mutex};
        const auto [it, inserted] = layouts.try_emplace(std::move(key), std::move(made));
        ++(inserted ? created : shared);
        return it->second;
    }

    [[nodiscard]] std::pair<u64, u64> Counts() {
        std::scoped_lock lock{mutex};
        return {created, shared};
    }

    void Insert(std::vector<u32> key, std::shared_ptr<const PipelineLayouts> made) {
        std::scoped_lock lock{mutex};
        layouts.try_emplace(std::move(key), std::move(made));
    }

    [[nodiscard]] std::vector<std::vector<u32>> Keys() {
        std::scoped_lock lock{mutex};
        std::vector<std::vector<u32>> keys;
        keys.reserve(layouts.size());
        for (const auto& [key, made] : layouts) {
            keys.push_back(key);
        }
        return keys;
    }

private:
    u64 created{};
    u64 shared{};
    std::mutex mutex;
    std::map<std::vector<u32>, std::shared_ptr<const PipelineLayouts>> layouts;
};

class RescalingPushConstant {
public:
    explicit RescalingPushConstant() noexcept {}

    void PushTexture(bool is_rescaled, bool is_rectangle = false) noexcept {
        if (texture_index < rectangles.size() * 32) {
            rectangles[texture_index / 32] |= u32{is_rectangle} << (texture_index % 32);
        }
        ++texture_index;
        *texture_ptr |= is_rescaled ? texture_bit : 0u;
        texture_bit <<= 1u;
        if (texture_bit == 0u) {
            texture_bit = 1u;
            ++texture_ptr;
        }
    }

    void PushImage(bool is_rescaled) noexcept {
        *image_ptr |= is_rescaled ? image_bit : 0u;
        image_bit <<= 1u;
        if (image_bit == 0u) {
            image_bit = 1u;
            ++image_ptr;
        }
    }

    const std::array<u32, NUM_TEXTURE_AND_IMAGE_SCALING_WORDS>& Data() const noexcept {
        return words;
    }

    const auto& RectangleTextures() const noexcept {
        return rectangles;
    }

private:
    std::array<u32, NUM_TEXTURE_AND_IMAGE_SCALING_WORDS> words{};
    std::array<u32, Shader::Backend::SPIRV::NUM_TEXTURE_SCALING_WORDS> rectangles{};
    size_t texture_index{};
    u32* texture_ptr{words.data()};
    u32* image_ptr{words.data() + Shader::Backend::SPIRV::NUM_TEXTURE_SCALING_WORDS};
    u32 texture_bit{1u};
    u32 image_bit{1u};
};

class RenderAreaPushConstant {
public:
    bool uses_render_area{};
    std::array<f32, 4> words{};
};

struct KeptArrayDescriptors {
    std::vector<u64> pairs;
    std::vector<DescriptorUpdateEntry> entries;
    u64 kind{};
    u64 removal_serial{};
    u64 scale_epoch{};
    u64 sampler_changes{};
    const void* sampler_table{};
    u64 serial{};
    u64 last_draw{};
    u64 feedback_serial{};
    bool rescaled{};
    bool rectangle{};
    bool rescaling_active{};
    bool feedback_replaced{};
    bool valid{};
};

struct SampledDescriptorMemo {
    struct Entry {
        VkImageView view;
        VkSampler sampler;
        bool rescaled;
        bool rectangle;
    };
    static constexpr u32 SIZE = 8192;
    std::array<u32, SIZE> stamps{};
    std::array<u64, SIZE> keys{};
    std::array<Entry, SIZE> entries{};
    u32 stamp{};
};

struct SeparateArrayRefs {
    struct Ref {
        u64 serial;
        const std::vector<DescriptorUpdateEntry>* entries;
    };
    boost::container::small_vector<Ref, 8> arrays;
    u64 draw{};
    boost::container::small_vector<u64, 8> keys;
    size_t next_key{};
};

template <bool HasTextureBuffers = true, bool HasImageBuffers = true, bool HasImages = true>
inline void PushImageDescriptors(TextureCache& texture_cache,
                                 GuestDescriptorQueue& guest_descriptor_queue,
                                 const Shader::Info& info, RescalingPushConstant& rescaling,
                                 const VideoCommon::SamplerId*& samplers,
                                 const VideoCommon::ImageViewInOut*& views,
                                 SeparateArrayRefs* separate = nullptr) {
    if constexpr (HasTextureBuffers) {
        views += Shader::NumDescriptors(info.texture_buffer_descriptors);
    }
    if constexpr (HasImageBuffers) {
        views += Shader::NumDescriptors(info.image_buffer_descriptors);
    }
    using SampledEntry = SampledDescriptorMemo::Entry;
    const bool rescaling_active{Settings::values.resolution_info.active};
    StereoImageReplay* const stereo_replay = StereoImageReplay::Active();
    for (const auto& desc : info.texture_descriptors) {
        bool is_rescaled{};
        bool is_rectangle = desc.count != 0;
        const auto resolve = [&](VideoCommon::ImageViewId image_view_id,
                                 VideoCommon::SamplerId sampler_id) -> SampledEntry {
            ImageView& image_view{texture_cache.GetImageView(image_view_id)};
            VkImageView vk_image_view{image_view.Handle(desc.type)};
            if (vk_image_view == VK_NULL_HANDLE) {
                const VkImageView null_image_view{
                    texture_cache.GetImageView(VideoCommon::NULL_IMAGE_VIEW_ID).Handle(desc.type)};
                if (null_image_view != VK_NULL_HANDLE) vk_image_view = null_image_view;
            }
            Sampler& sampler{texture_cache.GetSampler(sampler_id)};
            if (stereo_replay != nullptr) {
                vk_image_view = stereo_replay->Bind(image_view, vk_image_view, desc.type,
                                                    std::nullopt, false);
            }
            const VkSampler vk_sampler{sampler.HandleFor(image_view, desc.is_depth)};
            return {vk_image_view, vk_sampler,
                    rescaling_active && texture_cache.IsRescaling(image_view),
                    image_view.type == VideoCommon::ImageViewType::Rect};
        };
        if (Shader::IsSeparateTextureArray(desc)) {
            static thread_local std::vector<u64> pairs;
            static thread_local std::unordered_map<u64, KeptArrayDescriptors> kept_arrays;
            static thread_local std::unordered_map<u64, std::pair<u64, u64>> kept_by_fill;
            static std::atomic<u64> next_serial{};
            const u64 kind = (u64{static_cast<u32>(desc.type)} << 2) | (desc.is_depth ? 1 : 0) |
                             (desc.handle_program != ~0U ? 2 : 0);
            const u64 fill_key =
                separate != nullptr && separate->next_key < separate->keys.size()
                    ? separate->keys[separate->next_key++]
                    : 0;
            const u64 fill_lookup = (fill_key * 0x9E3779B97F4A7C15ULL) ^ kind;
            const auto fresh = [&](const KeptArrayDescriptors& kept) {
                return kept.valid && kept.kind == kind &&
                       kept.removal_serial == texture_cache.ImageViewRemovalSerial() &&
                       kept.scale_epoch == texture_cache.ScaleEpoch() &&
                       kept.sampler_table == texture_cache.GraphicsSamplerTableKey() &&
                       kept.sampler_changes == texture_cache.GraphicsSamplerTableChanges() &&
                       kept.feedback_serial == texture_cache.FeedbackSerial() &&
                       kept.feedback_replaced == texture_cache.FeedbackReplaced() &&
                       kept.rescaling_active == rescaling_active;
            };
            u64 array_key{};
            bool linked{};
            // Stereo replay binds other views per eye (and notes every image it is asked for), so an
            // array kept from another draw or eye is neither reused nor left for a later draw.
            if (fill_key != 0 && stereo_replay == nullptr) {
                if (const auto link = kept_by_fill.find(fill_lookup); link != kept_by_fill.end()) {
                    const auto [key, serial] = link->second;
                    if (const auto it = kept_arrays.find(key);
                        it != kept_arrays.end() && it->second.serial == serial &&
                        fresh(it->second)) {
                        array_key = key;
                        linked = true;
                    }
                }
            }
            if (!linked) {
                pairs.resize(desc.count);
                for (u32 index = 0; index < desc.count; ++index) {
                    pairs[index] = (u64{views[index].id.index} << 32) | samplers[index].index;
                }
                array_key = Common::CityHash64(reinterpret_cast<const char*>(pairs.data()),
                                               pairs.size() * sizeof(u64)) ^
                            (kind * 0x9E3779B97F4A7C15ULL);
                for (auto it = kept_arrays.find(array_key);
                     it != kept_arrays.end() &&
                     (it->second.kind != kind || it->second.pairs != pairs);
                     it = kept_arrays.find(array_key)) {
                    ++array_key;
                }
            }
            const u64 draw = separate != nullptr ? separate->draw : 0;
            if (kept_arrays.size() >= 64 && !kept_arrays.contains(array_key)) {
                std::erase_if(kept_arrays, [draw](const auto& item) {
                    return draw == 0 || item.second.last_draw != draw;
                });
            }
            KeptArrayDescriptors& kept = kept_arrays[array_key];
            if (!linked &&
                (stereo_replay != nullptr || !(fresh(kept) && kept.pairs == pairs))) {
                using Memo = SampledDescriptorMemo;
                static thread_local std::unique_ptr<Memo> memo_storage;
                if (!memo_storage) {
                    memo_storage = std::make_unique<Memo>();
                }
                Memo& memo = *memo_storage;
                if (++memo.stamp == 0) {
                    memo.stamps.fill(0);
                    memo.stamp = 1;
                }
                kept.entries.resize(desc.count);
                for (u32 index = 0; index < desc.count; ++index) {
                    const u64 key = pairs[index];
                    u32 slot = static_cast<u32>((key * 0x9E3779B97F4A7C15ULL) >> 51);
                    while (memo.stamps[slot] == memo.stamp && memo.keys[slot] != key) {
                        slot = (slot + 1) & (Memo::SIZE - 1);
                    }
                    if (memo.stamps[slot] != memo.stamp) {
                        memo.stamps[slot] = memo.stamp;
                        memo.keys[slot] = key;
                        memo.entries[slot] = resolve(views[index].id, samplers[index]);
                    }
                    const SampledEntry& entry = memo.entries[slot];
                    kept.entries[index] = DescriptorUpdateEntry(VkDescriptorImageInfo{
                        .sampler = entry.sampler,
                        .imageView = entry.view,
                        .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                    });
                    is_rescaled |= entry.rescaled;
                    is_rectangle &= entry.rectangle;
                }
                kept.pairs = pairs;
                kept.kind = kind;
                kept.rescaled = is_rescaled;
                kept.rectangle = is_rectangle;
                kept.rescaling_active = rescaling_active;
                kept.removal_serial = texture_cache.ImageViewRemovalSerial();
                kept.scale_epoch = texture_cache.ScaleEpoch();
                kept.sampler_table = texture_cache.GraphicsSamplerTableKey();
                kept.sampler_changes = texture_cache.GraphicsSamplerTableChanges();
                kept.feedback_serial = texture_cache.FeedbackSerial();
                kept.feedback_replaced = texture_cache.FeedbackReplaced();
                kept.serial = next_serial.fetch_add(1, std::memory_order_relaxed) + 1;
                kept.valid = stereo_replay == nullptr;
            }
            kept.last_draw = draw;
            if (fill_key != 0 && !linked && stereo_replay == nullptr) {
                if (kept_by_fill.size() >= 1024) {
                    kept_by_fill.clear();
                }
                kept_by_fill[fill_lookup] = {array_key, kept.serial};
            }
            if (separate != nullptr) {
                separate->arrays.push_back({kept.serial, &kept.entries});
            } else {
                guest_descriptor_queue.AddEntries(
                    std::span<const DescriptorUpdateEntry>{kept.entries.data(), kept.entries.size()});
            }
            views += desc.count;
            samplers += desc.count;
            rescaling.PushTexture(kept.rescaled, kept.rectangle);
            continue;
        }
        VideoCommon::ImageViewId previous_view_id{};
        VideoCommon::SamplerId previous_sampler_id{};
        VkImageView previous_vk_view{VK_NULL_HANDLE};
        VkSampler previous_vk_sampler{VK_NULL_HANDLE};
        bool has_previous{};
        for (u32 index = 0; index < desc.count; ++index) {
            const VideoCommon::ImageViewId image_view_id{(views++)->id};
            const VideoCommon::SamplerId sampler_id{*(samplers++)};
            if (has_previous && image_view_id == previous_view_id &&
                sampler_id == previous_sampler_id) {
                guest_descriptor_queue.AddSampledImage(previous_vk_view, previous_vk_sampler);
                continue;
            }
            const SampledEntry entry = resolve(image_view_id, sampler_id);
            guest_descriptor_queue.AddSampledImage(entry.view, entry.sampler);
            is_rescaled |= entry.rescaled;
            is_rectangle &= entry.rectangle;
            previous_view_id = image_view_id;
            previous_sampler_id = sampler_id;
            previous_vk_view = entry.view;
            previous_vk_sampler = entry.sampler;
            has_previous = true;
        }
        rescaling.PushTexture(is_rescaled, is_rectangle);
    }
    if constexpr (HasImages) {
        for (const auto& desc : info.image_descriptors) {
            bool is_rescaled{};
            for (u32 index = 0; index < desc.count; ++index) {
                ImageView& image_view{texture_cache.GetImageView((views++)->id)};
                auto* replay = StereoImageReplay::Active();
                if (desc.is_written && !(replay && replay->IsEye())) {
                    texture_cache.MarkModification(image_view.image_id);
                }
                VkImageView vk_image_view{image_view.StorageView(desc.type, desc.format)};
                if (replay) {
                    vk_image_view = replay->Bind(image_view, vk_image_view, desc.type, desc.format,
                                                 desc.is_written);
                }
                guest_descriptor_queue.AddImage(vk_image_view);
                if (rescaling_active) {
                    is_rescaled |= texture_cache.IsRescaling(image_view);
                }
            }
            rescaling.PushImage(is_rescaled);
        }
    }
}

}
