// SPDX-FileCopyrightText: Copyright (c) 2026 seedds (nxnative)
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT


#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

#include <xmmintrin.h>
#include <mutex>
#include <set>
#include <tuple>
#include <unordered_map>

#include <fmt/format.h>

#include "common/boot_counter.h"
#include "common/frame_stats.h"
#include "common/logging.h"
#include "common/switches.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "video_core/buffer_cache/raw_coverage.h"
#include "video_core/nvn/nvn_types.h"
#include "video_core/nvn/shader/nvn_handle_program.h"
#include "video_core/nvn/uniform_snapshot.h"
#include "video_core/pathdiff.h"
#include "video_core/renderer_vulkan/nvn/nvn_command_stream.h"
#include "video_core/renderer_vulkan/nvn/nvn_draw.h"
#include "video_core/renderer_vulkan/nvn/nvn_draw_plan.h"
#include "video_core/renderer_vulkan/nvn/nvn_pipeline_state.h"
#include "video_core/renderer_vulkan/nvn/nvn_sampler_aniso.h"

namespace Vulkan::Nvn {

bool CanBindAsTypedPlaceholder(const Storage& s, Shader::TextureType type, bool is_image,
                               bool maintenance5) {
    if (is_image || s.type != VK_IMAGE_TYPE_2D || s.layers != 1 ||
        s.samples != VK_SAMPLE_COUNT_1_BIT || s.host.depth || s.host.stencil) {
        return false;
    }
    const bool row = type == Shader::TextureType::Color1D && maintenance5;
    const bool volume = type == Shader::TextureType::Color3D;
    const bool cube = type == Shader::TextureType::ColorCube ||
                      type == Shader::TextureType::ColorArrayCube;
    if (!row && !volume && !cube) {
        return false;
    }
    return row || volume || s.extent.width == s.extent.height;
}

namespace {

constexpr u64 MAX_UNIFORM_RANGE = 65536;
constexpr u64 ZERO_SIZE_RANGE_MAX = u64{8} << 20;
constexpr u64 EMPTY_TEXEL_VIEW_BYTES = 256;

VkFormat EmptyStorageTexelFormat(const Device& device, const VC::DescriptorBinding& binding) {
    const VkFormat format = [&] {
        switch (binding.image_format) {
        case Shader::ImageFormat::Typeless:
            return binding.is_integer ? VK_FORMAT_R32_UINT : VK_FORMAT_R32_SFLOAT;
        case Shader::ImageFormat::R8_UINT:
            return VK_FORMAT_R8_UINT;
        case Shader::ImageFormat::R8_SINT:
            return VK_FORMAT_R8_SINT;
        case Shader::ImageFormat::R16_UINT:
            return VK_FORMAT_R16_UINT;
        case Shader::ImageFormat::R16_SINT:
            return VK_FORMAT_R16_SINT;
        case Shader::ImageFormat::R32_UINT:
            return VK_FORMAT_R32_UINT;
        case Shader::ImageFormat::R32G32_UINT:
            return VK_FORMAT_R32G32_UINT;
        case Shader::ImageFormat::R32G32B32A32_UINT:
            return VK_FORMAT_R32G32B32A32_UINT;
        }
        return VK_FORMAT_R32_UINT;
    }();
    return device.IsFormatSupported(format, VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT,
                                    FormatType::Buffer)
               ? format
               : VK_FORMAT_R32_UINT;
}

enum class TargetKind { Dim1D, Dim2D, Dim3D, Dim1DArray, Dim2DArray, Cube, CubeArray, Buffer, Rect };

Shader::TextureType TypeOfTarget(s32 target) {
    switch (static_cast<TexTarget>(target)) {
    case TexTarget::Dim1D:
        return Shader::TextureType::Color1D;
    case TexTarget::Dim3D:
        return Shader::TextureType::Color3D;
    case TexTarget::Dim1DArray:
        return Shader::TextureType::ColorArray1D;
    case TexTarget::Dim2DArray:
    case TexTarget::Dim2DMultisampleArray:
        return Shader::TextureType::ColorArray2D;
    case TexTarget::Rectangle:
        return Shader::TextureType::Color2DRect;
    case TexTarget::Cubemap:
        return Shader::TextureType::ColorCube;
    case TexTarget::CubemapArray:
        return Shader::TextureType::ColorArrayCube;
    case TexTarget::Buffer:
        return Shader::TextureType::Buffer;
    default:
        return Shader::TextureType::Color2D;
    }
}

Shader::TexturePixelFormat ShaderFormatOf(VideoCore::Surface::PixelFormat format) {
    using PF = VideoCore::Surface::PixelFormat;
    using SF = Shader::TexturePixelFormat;
    switch (format) {
    case PF::A8B8G8R8_SNORM:
        return SF::A8B8G8R8_SNORM;
    case PF::A8B8G8R8_SINT:
        return SF::A8B8G8R8_SINT;
    case PF::A8B8G8R8_UINT:
        return SF::A8B8G8R8_UINT;
    case PF::R5G6B5_UNORM:
        return SF::R5G6B5_UNORM;
    case PF::B5G6R5_UNORM:
        return SF::B5G6R5_UNORM;
    case PF::A2B10G10R10_UNORM:
        return SF::A2B10G10R10_UNORM;
    case PF::A2B10G10R10_UINT:
        return SF::A2B10G10R10_UINT;
    case PF::R8_UNORM:
        return SF::R8_UNORM;
    case PF::R8_SNORM:
        return SF::R8_SNORM;
    case PF::R8_SINT:
        return SF::R8_SINT;
    case PF::R8_UINT:
        return SF::R8_UINT;
    case PF::R16G16B16A16_FLOAT:
        return SF::R16G16B16A16_FLOAT;
    case PF::R16G16B16A16_UNORM:
        return SF::R16G16B16A16_UNORM;
    case PF::R16G16B16A16_SNORM:
        return SF::R16G16B16A16_SNORM;
    case PF::R16G16B16A16_SINT:
        return SF::R16G16B16A16_SINT;
    case PF::R16G16B16A16_UINT:
        return SF::R16G16B16A16_UINT;
    case PF::B10G11R11_FLOAT:
        return SF::B10G11R11_FLOAT;
    case PF::R32G32B32A32_UINT:
        return SF::R32G32B32A32_UINT;
    case PF::R32G32B32A32_FLOAT:
        return SF::R32G32B32A32_FLOAT;
    case PF::R32G32B32A32_SINT:
        return SF::R32G32B32A32_SINT;
    case PF::R32G32_FLOAT:
        return SF::R32G32_FLOAT;
    case PF::R32G32_SINT:
        return SF::R32G32_SINT;
    case PF::B8G8R8A8_UNORM:
        return SF::B8G8R8A8_UNORM;
    default:
        return SF::A8B8G8R8_UNORM;
    }
}

u32 PackSwizzle(const std::array<VkComponentSwizzle, 4>& s) {
    return static_cast<u32>(s[0]) | static_cast<u32>(s[1]) << 4 | static_cast<u32>(s[2]) << 8 |
           static_cast<u32>(s[3]) << 12;
}

VkComponentSwizzle FromNvn(u32 value) {
    switch (value) {
    case 0:
        return VK_COMPONENT_SWIZZLE_ZERO;
    case 1:
        return VK_COMPONENT_SWIZZLE_ONE;
    case 2:
        return VK_COMPONENT_SWIZZLE_R;
    case 3:
        return VK_COMPONENT_SWIZZLE_G;
    case 4:
        return VK_COMPONENT_SWIZZLE_B;
    default:
        return VK_COMPONENT_SWIZZLE_A;
    }
}

VkComponentSwizzle Compose(VkComponentSwizzle outer, const std::array<VkComponentSwizzle, 4>& inner) {
    switch (outer) {
    case VK_COMPONENT_SWIZZLE_R:
        return inner[0];
    case VK_COMPONENT_SWIZZLE_G:
        return inner[1];
    case VK_COMPONENT_SWIZZLE_B:
        return inner[2];
    case VK_COMPONENT_SWIZZLE_A:
        return inner[3];
    default:
        return outer;
    }
}

std::array<VkComponentSwizzle, 4> TextureSwizzle(const Texture& texture) {
    std::array<VkComponentSwizzle, 4> result{VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G,
                                             VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A};
    const VC::TextureDesc& d = texture.desc;
    if (d.set_swizzle) {
        for (u32 c = 0; c < 4; ++c) {
            result[c] = FromNvn((d.swizzle >> (3 * c)) & 7);
        }
    }
    if (d.view.set_swizzle) {
        const auto inner = result;
        for (u32 c = 0; c < 4; ++c) {
            result[c] = Compose(FromNvn(d.view.swizzle[c]), inner);
        }
    }
    return result;
}

VkImageViewType DummyViewType(Shader::TextureType type) {
    switch (type) {
    case Shader::TextureType::Color1D:
        return VK_IMAGE_VIEW_TYPE_1D;
    case Shader::TextureType::ColorArray1D:
        return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case Shader::TextureType::Color3D:
        return VK_IMAGE_VIEW_TYPE_3D;
    case Shader::TextureType::ColorCube:
        return VK_IMAGE_VIEW_TYPE_CUBE;
    case Shader::TextureType::ColorArrayCube:
        return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    case Shader::TextureType::ColorArray2D:
        return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    default:
        return VK_IMAGE_VIEW_TYPE_2D;
    }
}

bool IsTextureBuffer(const Texture& texture) {
    const s32 target = texture.desc.view.set_target ? texture.desc.view.target : texture.desc.target;
    return target == static_cast<s32>(TexTarget::Buffer) &&
           texture.host.format != VK_FORMAT_UNDEFINED;
}

bool SamplesStencil(const Texture& texture) {
    if (!texture.storage || !texture.storage->host.depth || !texture.storage->host.stencil) {
        return false;
    }
    constexpr u8 STENCIL_MODE = static_cast<u8>(VC::NVNtextureDepthStencilMode::STENCIL);
    return texture.desc.stencil ||
           (texture.desc.view.set_dsmode && texture.desc.view.dsmode == STENCIL_MODE);
}

TextureInfo InfoOfTexture(const Texture& texture) {
    const s32 target = texture.desc.view.set_target ? texture.desc.view.target : texture.desc.target;
    TextureInfo info;
    info.type = TypeOfTarget(target);
    info.format = ShaderFormatOf(texture.host.pixel_format);
    info.is_integer = VideoCore::Surface::IsPixelFormatInteger(texture.host.pixel_format) ||
                      SamplesStencil(texture);
    return info;
}

}

const DrawContext::TextureSlot& DrawContext::LookupTextureSlow(u32 id, u64 serial) const {
    static const TextureSlot none;
    if (!submission || id == 0 || id >= submission->texture_pool_snapshot.size() || serial == 0) {
        return none;
    }
    const u32 index = id & (texture_slots.size() - 1);
    TextureSlot& slot = texture_slots[index];
    const auto it = impl.textures.find(serial);
    if (it == impl.textures.end()) {
        if (slot.texture && !slot.texture->live) {
            slot = {};
        }
        return none;
    }
    const Texture& texture = *it->second;
    const bool valid = texture.storage || IsTextureBuffer(texture);
    if (slot.serial == serial && slot.texture == it->second) {
        slot.id = id;
        slot.info = valid ? InfoOfTexture(texture) : TextureInfo{};
        slot.epoch = impl.texture_epoch;
        return slot;
    }
    slot = {id, valid ? InfoOfTexture(texture) : TextureInfo{}, serial, it->second,
            texture.storage.get(), impl.texture_epoch};
    if (texture_slot_listed[index] == 0) {
        texture_slot_listed[index] = 1;
        texture_slot_list.push_back(index);
    }
    return slot;
}

const std::shared_ptr<Texture>& DrawContext::TextureOfId(u32 id) const {
    return LookupTexture(id).texture;
}

u64 DrawContext::SamplerSerialOfId(u32 id) const {
    if (!submission || id >= submission->sampler_pool_snapshot.size()) {
        return 0;
    }
    return submission->sampler_pool_snapshot[id];
}

VkSampler DrawContext::SamplerOf(u32 id, u64 serial, bool boosted) {
    SamplerSlot& slot = sampler_slots[id % sampler_slots.size()];
    if (slot.id != id || slot.serial != serial || slot.epoch != resources.samplers_epoch) {
        slot = {id, serial, resources.samplers_epoch, VK_NULL_HANDLE, VK_NULL_HANDLE};
    }
    VkSampler& cached = boosted ? slot.boosted : slot.plain;
    if (cached != VK_NULL_HANDLE) {
        return cached;
    }
    const VkSampler sampler = resources.GetSampler(serial, boosted);
    if (sampler != *resources.fallback_sampler) {
        cached = sampler;
    }
    return sampler;
}

std::optional<u32> DrawContext::ReadHandleWord(u32 stage, const VC::HandleRef& ref,
                                               VC::HandleWordKind kind) const {
    if (stage >= BIND_STAGES) {
        return std::nullopt;
    }
    const StageBindings& bindings = stages[stage];
    switch (ref.source) {
    case VC::HandleSource::Combined:
        if (ref.slot < bindings.combined.size()) {
            return static_cast<u32>(bindings.combined[ref.slot]);
        }
        return std::nullopt;
    case VC::HandleSource::SeparateTexture:
        if (ref.slot < bindings.separate_texture.size()) {
            return static_cast<u32>(bindings.separate_texture[ref.slot]);
        }
        return std::nullopt;
    case VC::HandleSource::SeparateSampler:
        if (ref.slot < bindings.separate_sampler.size()) {
            return static_cast<u32>(bindings.separate_sampler[ref.slot]);
        }
        return std::nullopt;
    case VC::HandleSource::Image:
        if (ref.slot < bindings.image.size()) {
            return static_cast<u32>(bindings.image[ref.slot]);
        }
        return std::nullopt;
    case VC::HandleSource::UniformBuffer: {
        const std::optional<u32> word = ReadUniformWord(stage, ref.slot, ref.byte_offset);
        if (!word) {
            return std::nullopt;
        }
        return static_cast<u32>(
            VC::RebaseHandleWord(*word, kind, texture_pool_base, sampler_pool_base));
    }
    case VC::HandleSource::None:
        return 0u;
    case VC::HandleSource::ComputeTexture:
        if (ref.slot < stages[STAGE_COMPUTE].combined.size()) {
            return static_cast<u32>(stages[STAGE_COMPUTE].combined[ref.slot]);
        }
        return std::nullopt;
    case VC::HandleSource::ComputeImage:
        if (ref.slot < stages[STAGE_COMPUTE].image.size()) {
            return static_cast<u32>(stages[STAGE_COMPUTE].image[ref.slot]);
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

std::optional<u32> DrawContext::ReadUniformHandlePair(u32 stage, const VC::HandleRef& first,
                                                      const VC::HandleRef& second,
                                                      VC::HandleWordKind kind) const {
    const std::optional<u32> a = ReadUniformWord(stage, first.slot, first.byte_offset);
    const std::optional<u32> b = ReadUniformWord(stage, second.slot, second.byte_offset);
    if (!a && !b) {
        return std::nullopt;
    }
    return static_cast<u32>(VC::RebaseHandleWord(a.value_or(0) | b.value_or(0), kind,
                                                 texture_pool_base, sampler_pool_base));
}

BufferBinding DrawContext::ResolveStorageBinding(const VC::DescriptorBinding& binding,
                                                 u32 element) const {
    const u32 stage = static_cast<u32>(binding.stage);
    const u32 slot = binding.slot + element;
    switch (binding.storage_source) {
    case VC::StorageSource::DriverTable:
        if (stage < BIND_STAGES && slot < stages[stage].storage.size()) {
            return stages[stage].storage[slot];
        }
        break;
    case VC::StorageSource::ComputeStorageEntry:
        if (slot < stages[STAGE_COMPUTE].storage.size()) {
            return stages[STAGE_COMPUTE].storage[slot];
        }
        break;
    case VC::StorageSource::ComputeUniformEntry:
        if (slot < stages[STAGE_COMPUTE].uniform.size()) {
            return stages[STAGE_COMPUTE].uniform[slot];
        }
        break;
    case VC::StorageSource::UniformBufferWord: {
        const u32 offset = binding.storage_offset + element * VC::StorageBufferStride;
        if (stage < BIND_STAGES && binding.slot < stages[stage].uniform.size() &&
            binding.slot < uniform_cache[stage].size()) {
            const auto& range = stages[stage].uniform[binding.slot];
            const u64 address = range.address + offset;
            std::array<u32, 3> words;
            if (range.address && offset + sizeof(words) <= range.size &&
                !InlineUpdatePending(address, sizeof(words))) {
                if (usnap.Active()) {
                    const auto index = uniform_cache[stage][binding.slot].snapshot_index;
                    if (const auto* bytes = usnap.CachedBytes(index, address, sizeof(words))) {
                        std::memcpy(words.data(), bytes, sizeof(words));
                        return {u64{words[0]} | u64{words[1]} << 32, words[2]};
                    }
                    if (ReadSnapshotBytes(address, words.data(), sizeof(words))) {
                        return {u64{words[0]} | u64{words[1]} << 32, words[2]};
                    }
                } else if (const auto& cached = uniform_cache[stage][binding.slot];
                           cached.address == range.address && cached.binding_size == range.size &&
                           cached.ref.pool && offset + sizeof(words) <= cached.ref.range &&
                           cached.pool_gen == impl.pool_generation.load(std::memory_order_acquire)) {
                    const Pool& pool = *cached.ref.pool;
                    const u64 at = cached.ref.pool_offset + offset;
                    if (!pool.pending.load(std::memory_order_acquire) && pool.host &&
                        at + sizeof(words) <= pool.size) {
                        std::memcpy(words.data(), pool.host + at, sizeof(words));
                        if (host && impl.pending_inline) {
                            impl.ApplyPendingInlineWrites(address, reinterpret_cast<u8*>(words.data()),
                                                          sizeof(words), host->HostFlight().seq);
                        }
                        return {u64{words[0]} | u64{words[1]} << 32, words[2]};
                    }
                }
            }
        }
        const auto lo = ReadUniformWord(stage, binding.slot, offset);
        const auto hi = ReadUniformWord(stage, binding.slot, offset + 4);
        const auto size = ReadUniformWord(stage, binding.slot, offset + 8);
        if (lo && hi && size) {
            return {static_cast<u64>(*lo) | static_cast<u64>(*hi) << 32, *size};
        }
        break;
    }
    default:
        break;
    }
    return {};
}

std::optional<u32> DrawContext::ReadBindingHandleWord(const VC::DescriptorLayout& layout,
                                                      const VC::DescriptorBinding& binding,
                                                      const VC::HandleRef& ref,
                                                      VC::HandleWordKind kind,
                                                      u32 element) const {
    const u32 stage = static_cast<u32>(binding.stage);
    if (VC::IsUniformHandlePair(binding)) {
        return ReadUniformHandlePair(stage, ref, VC::HandleElement(binding.sampler, element), kind);
    }
    if (ref.source != VC::HandleSource::Program) {
        return ReadHandleWord(stage, ref, kind);
    }
    VC::GuestMemory* const memory = impl.guest.load(std::memory_order_acquire);
    const auto word = VC::EvaluateHandleProgram(
        binding.handle_program, impl.device.GetStorageBufferAlignment(),
        [&](u32 bank, u32 offset) -> u32 {
            if (bank == VC::DriverBank && stage < VC::ShaderStageCount && stage < BIND_STAGES) {
                return VC::ReadStorageTableWord(binding.stage, stages[stage].storage, offset);
            }
            if (bank >= VC::FirstUniformBank) {
                return ReadUniformWord(stage, bank - VC::FirstUniformBank, offset).value_or(0);
            }
            return 0;
        },
        [&](u32 index) -> VC::HandleProgramBuffer {
            return handle_storage_memo.Get(
                &layout, stage, index, [&]() -> VC::HandleProgramBuffer {
                    for (const VC::DescriptorBinding& storage : layout.bindings) {
                        if (storage.role == VC::DescriptorRole::StorageBuffer &&
                            storage.stage == binding.stage && storage.storage_index == index) {
                            const BufferBinding resolved = ResolveStorageBinding(storage, 0);
                            return {resolved.address, resolved.size};
                        }
                    }
                    return {};
                });
        },
        [&](u64 address) -> std::optional<u32> {
            u32 value = 0;
            if (memory == nullptr) {
                return std::nullopt;
            }
            if ((address & 0xFFFu) <= 0xFFCu) {
                if (const u8* const bytes = memory->Pointer(address)) {
                    std::memcpy(&value, bytes, sizeof(value));
                    return value;
                }
            }
            if (!memory->Read(address, &value, sizeof(value))) {
                return std::nullopt;
            }
            return value;
        },
        element);
    if (!word) {
        return std::nullopt;
    }
    return static_cast<u32>(
        VC::RebaseHandleWord(*word, kind, texture_pool_base, sampler_pool_base));
}

namespace {

constexpr u64 FROZEN_UNIFORM_BYTES = 65536;
constexpr u64 FROZEN_CHUNK = 4096;

class FrozenOracle final : public TextureOracle {
public:
    struct Uniform {
        std::vector<u8> bytes;
        std::vector<u8> readable;
        std::vector<std::pair<u64, u64>> inline_written;

        [[nodiscard]] bool WordReadable(u64 offset) const noexcept {
            for (u64 byte = offset; byte < offset + sizeof(u32); ++byte) {
                if (readable[byte / FROZEN_CHUNK] != 0) {
                    continue;
                }
                bool covered = false;
                for (const auto& [lo, hi] : inline_written) {
                    if (lo <= byte && byte < hi) {
                        covered = true;
                        break;
                    }
                }
                if (!covered) {
                    return false;
                }
            }
            return true;
        }
    };
    struct Stage {
        std::array<u32, 64> combined{};
        std::array<u32, 128> separate_texture{};
        std::array<u32, 32> image{};
        std::vector<Uniform> uniform;
    };

    [[nodiscard]] TextureInfo Query(u32 stage, const VC::NvnHandleRecord& record) const override {
        const auto want = record.storage_image ? VC::HandleWant::Image : VC::HandleWant::Texture;
        VC::HandleClassification classified = VC::ClassifyHandleWord(
            record.bank, record.offset, want, compute ? &*compute : nullptr);
        if (classified.source == VC::HandleSource::Unsupported && compute && !record.storage_image) {
            classified = VC::ClassifyHandleWord(record.bank, record.offset, VC::HandleWant::Image,
                                                &*compute);
        }
        if (classified.source == VC::HandleSource::Unsupported) {
            return {};
        }
        const std::optional<u32> word = ReadWord(stage, classified.source, classified.slot,
                                                 record.offset);
        if (!word) {
            return {};
        }
        const auto it = textures.find(VC::TextureIdOf(*word));
        return it == textures.end() ? TextureInfo{} : it->second;
    }

    std::array<Stage, BIND_STAGES> stages;
    u32 texture_pool_base{};
    u32 sampler_pool_base{};
    std::optional<VC::ComputeHandleTables> compute;
    std::unordered_map<u32, TextureInfo> textures;

private:
    [[nodiscard]] std::optional<u32> ReadWord(u32 stage, VC::HandleSource source, u32 slot,
                                              u32 offset) const {
        if (stage >= BIND_STAGES) {
            return std::nullopt;
        }
        const Stage& bound = stages[stage];
        switch (source) {
        case VC::HandleSource::Combined:
            return slot < bound.combined.size() ? std::optional<u32>{bound.combined[slot]}
                                                : std::nullopt;
        case VC::HandleSource::SeparateTexture:
            return slot < bound.separate_texture.size()
                       ? std::optional<u32>{bound.separate_texture[slot]}
                       : std::nullopt;
        case VC::HandleSource::SeparateSampler:
            return 0u;
        case VC::HandleSource::Image:
            return slot < bound.image.size() ? std::optional<u32>{bound.image[slot]}
                                             : std::nullopt;
        case VC::HandleSource::UniformBuffer: {
            if (bound.uniform.empty()) {
                throw UncapturedTextureQuery{};
            }
            if (slot >= bound.uniform.size()) {
                return std::nullopt;
            }
            const Uniform& uniform = bound.uniform[slot];
            if (u64{offset} + sizeof(u32) > uniform.bytes.size()) {
                return std::nullopt;
            }
            if (!uniform.WordReadable(offset)) {
                return std::nullopt;
            }
            u32 value;
            std::memcpy(&value, uniform.bytes.data() + offset, sizeof(value));
            return static_cast<u32>(VC::RebaseHandleWord(value, VC::HandleWordKind::Texture,
                                                         texture_pool_base, sampler_pool_base));
        }
        case VC::HandleSource::None:
            return 0u;
        case VC::HandleSource::ComputeTexture:
            return slot < stages[STAGE_COMPUTE].combined.size()
                       ? std::optional<u32>{stages[STAGE_COMPUTE].combined[slot]}
                       : std::nullopt;
        case VC::HandleSource::ComputeImage:
            return slot < stages[STAGE_COMPUTE].image.size()
                       ? std::optional<u32>{stages[STAGE_COMPUTE].image[slot]}
                       : std::nullopt;
        default:
            return std::nullopt;
        }
    }
};

}

std::unique_ptr<TextureOracle> DrawContext::FreezeOracle(
    u32 stage_mask, const VC::ComputeHandleTables* compute, TextureSource source) const {
    auto frozen = std::make_unique<FrozenOracle>();
    frozen->texture_pool_base = texture_pool_base;
    frozen->sampler_pool_base = sampler_pool_base;
    if (compute != nullptr) {
        frozen->compute = *compute;
    }
    VC::GuestMemory* memory = impl.guest.load(std::memory_order_acquire);
    const auto note_word = [&](u32 word) {
        const u32 id = VC::TextureIdOf(word);
        if (id == 0 || frozen->textures.contains(id)) {
            return;
        }
        const TextureSlot& slot = LookupTexture(id);
        if (slot.texture && (slot.texture->storage || IsTextureBuffer(*slot.texture))) {
            frozen->textures.emplace(id, slot.info);
        }
    };
    for (u32 stage = 0; stage < BIND_STAGES; ++stage) {
        if ((stage_mask & (1u << stage)) == 0) {
            continue;
        }
        const StageBindings& bound = stages[stage];
        FrozenOracle::Stage& out = frozen->stages[stage];
        for (size_t i = 0; i < out.combined.size(); ++i) {
            out.combined[i] = static_cast<u32>(bound.combined[i]);
            note_word(out.combined[i]);
        }
        for (size_t i = 0; i < out.separate_texture.size(); ++i) {
            out.separate_texture[i] = static_cast<u32>(bound.separate_texture[i]);
            note_word(out.separate_texture[i]);
        }
        for (size_t i = 0; i < out.image.size(); ++i) {
            out.image[i] = static_cast<u32>(bound.image[i]);
            note_word(out.image[i]);
        }
        if (source == TextureSource::BindingsOnly) {
            continue;
        }
        out.uniform.resize(bound.uniform.size());
        for (size_t slot = 0; slot < out.uniform.size(); ++slot) {
            const BufferBinding& binding = bound.uniform[slot];
            FrozenOracle::Uniform& uniform = out.uniform[slot];
            const u64 size = (std::min)(binding.size, FROZEN_UNIFORM_BYTES);
            if (binding.address == 0 || size < sizeof(u32) || memory == nullptr) {
                continue;
            }
            uniform.bytes.resize(size);
            uniform.readable.assign((size + FROZEN_CHUNK - 1) / FROZEN_CHUNK, 0);
            uniform.inline_written.clear();
            bool all_readable = false;
            if (ReadSnapshotBytes(binding.address, uniform.bytes.data(), size)) {
                std::fill(uniform.readable.begin(), uniform.readable.end(), u8{1});
                all_readable = true;
            } else {
                if (memory->Read(binding.address, uniform.bytes.data(), size)) {
                    std::fill(uniform.readable.begin(), uniform.readable.end(), u8{1});
                    all_readable = true;
                } else {
                    for (u64 chunk = 0; chunk < uniform.readable.size(); ++chunk) {
                        const u64 begin = chunk * FROZEN_CHUNK;
                        const u64 length = (std::min)(FROZEN_CHUNK, size - begin);
                        uniform.readable[chunk] =
                            memory->Read(binding.address + begin, uniform.bytes.data() + begin,
                                         length)
                                ? 1
                                : 0;
                        if (uniform.readable[chunk] != 0) {
                            continue;
                        }
                        constexpr u64 GUEST_PAGE = 4096;
                        const u64 split =
                            (((binding.address + begin) | (GUEST_PAGE - 1)) + 1) - binding.address;
                        if (split >= begin + length) {
                            continue;
                        }
                        for (const auto& [lo, hi] :
                             {std::pair{begin, split}, std::pair{split, begin + length}}) {
                            if (memory->Read(binding.address + lo, uniform.bytes.data() + lo,
                                             hi - lo)) {
                                uniform.inline_written.emplace_back(lo, hi);
                            }
                        }
                    }
                }
                if (host != nullptr) {
                    impl.ApplyPendingInlineWrites(
                        binding.address, uniform.bytes.data(), size, (*flight_ptr).seq,
                        all_readable ? nullptr : &uniform.inline_written);
                }
            }
            for (const InlineUpdate& update : inline_updates) {
                const u64 lo = (std::max)(update.address, binding.address);
                const u64 hi = (std::min)(update.address + update.size, binding.address + size);
                if (lo < hi) {
                    std::memcpy(uniform.bytes.data() + (lo - binding.address),
                                update.data + (lo - update.address), hi - lo);
                    if (!all_readable) {
                        uniform.inline_written.emplace_back(lo - binding.address,
                                                            hi - binding.address);
                    }
                }
            }
            for (u64 at = 0; at + sizeof(u32) <= size; at += sizeof(u32)) {
                u32 word;
                std::memcpy(&word, uniform.bytes.data() + at, sizeof(word));
                note_word(static_cast<u32>(VC::RebaseHandleWord(
                    word, VC::HandleWordKind::Texture, texture_pool_base, sampler_pool_base)));
            }
        }
    }
    return frozen;
}

bool DrawContext::MatchesTextures(const GraphicsPipeline& candidate, const TextureOracle& oracle,
                                  u32 stage_mask) const {
    if (!candidate.queries_combined_only) {
        return candidate.QueriesMatch(oracle);
    }
    static_assert(STAGE_COUNT <= BIND_STAGES);
    static_assert(VC::CombinedHandleSlots <= std::tuple_size_v<decltype(StageBindings::combined)>);
    // Shared unchanged texture snapshots keep the same id-to-serial mapping across submissions,
    // so their identity plus the texture change epoch stands for the looked-up TextureInfo.
    const void* const snapshot =
        submission != nullptr ? submission->texture_pool_snapshot.Identity() : nullptr;
    const u64 epoch = impl.texture_change_epoch;
    for (const auto& query : candidate.queries) {
        if (((stage_mask >> (query.stage & 31)) & 1u) == 0) {
            continue;
        }
        const u32 slot = (query.record.offset - VC::CombinedHandleBase) / VC::HandleStride;
        const u32 word = static_cast<u32>(stages[query.stage].combined[slot]);
        const u32 id = VC::TextureIdOf(word);
        auto& ways = combined_info_cache[((u64{id} * 0x9e3779b97f4a7c15ULL) >> 55) &
                                        (CombinedInfoSets - 1)];
        if (!(ways[0].snapshot == snapshot && ways[0].id == id && ways[0].epoch == epoch)) {
            if (ways[1].snapshot == snapshot && ways[1].id == id && ways[1].epoch == epoch) {
                std::swap(ways[0], ways[1]);
            } else {
                ways[1] = ways[0];
                ways[0] = {snapshot, epoch, id, 0, LookupTexture(id).info};
            }
        }
        if (!query.Matches(ways[0].info)) {
            return false;
        }
    }
    return true;
}

TextureInfo DrawContext::QueryTexture(u32 stage, const VC::NvnHandleRecord& record,
                                      const VC::ComputeHandleTables* compute) const {
    const auto want = record.storage_image ? VC::HandleWant::Image : VC::HandleWant::Texture;
    VC::HandleClassification classified =
        VC::ClassifyHandleWord(record.bank, record.offset, want, compute);
    if (classified.source == VC::HandleSource::Unsupported && compute && !record.storage_image) {
        classified = VC::ClassifyHandleWord(record.bank, record.offset, VC::HandleWant::Image,
                                            compute);
    }
    if (classified.source == VC::HandleSource::Unsupported) {
        return {};
    }
    const VC::HandleRef ref{classified.source, classified.slot, record.bank, record.offset};
    const std::optional<u32> word = ReadHandleWord(stage, ref);
    if (!word) {
        return {};
    }
    return LookupTexture(VC::TextureIdOf(*word)).info;
}


namespace {

BufferBinding AlignStorageBinding(BufferBinding binding, u64 alignment) {
    const u64 skew = binding.address & ((std::max<u64>)(alignment, 1) - 1);
    binding.address -= skew;
    if (binding.size != 0) {
        binding.size += skew;
    }
    return binding;
}

void WriteStorageTable(u32 stage, const StageBindings& bindings, u8* out) {
    if (stage < VC::ShaderStageCount) {
        const u32 base = VC::StorageBufferBase(static_cast<VC::ShaderStage>(stage));
        for (u32 slot = 0; slot < VC::StorageBufferSlots; ++slot) {
            const BufferBinding& binding = bindings.storage[slot];
            u8* entry = out + base + slot * VC::StorageBufferStride;
            if (base + (slot + 1) * VC::StorageBufferStride > DRIVER_BANK_SIZE) {
                break;
            }
            const auto words = VC::StorageTableEntry(binding.address, binding.size);
            static_assert(sizeof(words) == VC::StorageBufferStride);
            std::memcpy(entry, words.data(), sizeof(words));
        }
    }
}

void FillDriverBank(u32 stage, const StageBindings& bindings, std::span<const u8> push_constants,
                    const std::array<u32, 3>& mesh_dims, u32 mesh_first, u32 texture_pool_base,
                    u32 sampler_pool_base, u32 alpha_reference, u8* out) {
    std::memset(out, 0, DRIVER_BANK_SIZE);
    WriteStorageTable(stage, bindings, out);
    std::memcpy(out + 0x10, push_constants.data(),
                (std::min<size_t>)(push_constants.size(), 0x100));
    const float largest_point_size = 2047.0f;
    std::memcpy(out + 0x610, &largest_point_size, sizeof(largest_point_size));
    std::memcpy(out + VC::DriverAlphaReferenceOffset, &alpha_reference, sizeof(alpha_reference));
    std::memcpy(out + VC::DriverMeshDimsOffset, mesh_dims.data(), sizeof(mesh_dims));
    std::memcpy(out + VC::DriverMeshFirstOffset, &mesh_first, sizeof(mesh_first));
    std::memcpy(out + Shader::BINDLESS_DRIVER_TEXTURE_BASE, &texture_pool_base,
                sizeof(texture_pool_base));
    std::memcpy(out + Shader::BINDLESS_DRIVER_SAMPLER_BASE, &sampler_pool_base,
                sizeof(sampler_pool_base));
}

void FillHandleBank(const StageBindings& bindings, u8* out) {
    static_assert(VC::HandleStride == sizeof(u64));
    static_assert(VC::CombinedHandleEnd == VC::SeparateTextureBase);
    static_assert(VC::ImageHandleBase >= VC::CombinedHandleBase &&
                  VC::ImageHandleEnd <= VC::CombinedHandleEnd);
    std::memset(out, 0, VC::CombinedHandleBase);
    const auto put = [&](u32 offset, u64 value) {
        const u64 word = static_cast<u32>(value);
        std::memcpy(out + offset, &word, sizeof(word));
    };
    for (u32 slot = 0; slot < VC::CombinedHandleSlots; ++slot) {
        const u32 offset = VC::CombinedHandleBase + slot * VC::HandleStride;
        u64 value = bindings.combined[slot];
        if (offset >= VC::ImageHandleBase && offset < VC::ImageHandleEnd) {
            const u64 image = bindings.image[(offset - VC::ImageHandleBase) / VC::HandleStride];
            if (image != 0) {
                value = image;
            }
        }
        put(offset, value);
    }
    for (u32 slot = 0; slot < VC::SeparateTextureSlots; ++slot) {
        put(VC::SeparateTextureBase + slot * VC::HandleStride, bindings.separate_texture[slot]);
    }
    for (u32 slot = 0; slot < VC::SeparateSamplerSlots; ++slot) {
        put(VC::SeparateSamplerBase + slot * VC::HandleStride, bindings.separate_sampler[slot]);
    }
}

}

void DrawContext::NoteFallback(bool graphics, DescReason reason, const std::string& detail) {
    if (Debug::Tracing()) {
        dbg_notes += fmt::format("{}[{}] ", static_cast<u32>(reason), detail);
    }
    const u32 bind = graphics ? 0 : 1;
    const u32 index = static_cast<u32>(reason);
    ++counters.fallbacks[bind][index];
    const u32 bit = 1u << index;
    if ((fallback_logged[bind] & bit) == 0) {
        fallback_logged[bind] |= bit;
        if (DescReasonIsFallback(reason)) {
            LOG_WARNING(Render_Vulkan, "[nvn] descriptor fallback ({}): {}; a dummy is bound",
                        graphics ? "graphics" : "compute", DescReasonName(reason));
        } else {
            LOG_INFO(Render_Vulkan, "[nvn] descriptor ({}): {}", graphics ? "graphics" : "compute",
                     DescReasonName(reason));
        }
    }
}

void DrawContext::LogUnboundStorage(bool graphics, const PipelineBase& pipe,
                                    const VC::DescriptorBinding& binding, u32 slot,
                                    const BufferBinding& resolved) {
    const u32 stage = static_cast<u32>(binding.stage);
    u64 hash = 0;
    if (stage < VC::ShaderStageCount) {
        if (const auto it = resources.program_hashes.find(stages[stage].program_serial);
            it != resources.program_hashes.end()) {
            hash = it->second[stage];
        }
    }
    const u32 source = static_cast<u32>(binding.storage_source);
    if (!unbound_logged.emplace(hash, stage, source, slot).second) {
        return;
    }
    const StageBindings& bound = stages[stage < BIND_STAGES ? stage : 0];
    std::string storage_slots;
    std::string uniform_slots;
    for (u32 i = 0; i < bound.storage.size(); ++i) {
        if (bound.storage[i].address != 0) {
            storage_slots += fmt::format("{}:{:#x} ", i, bound.storage[i].size);
        }
    }
    for (u32 i = 0; i < bound.uniform.size(); ++i) {
        if (bound.uniform[i].address != 0) {
            uniform_slots += fmt::format("{}:{:#x} ", i, bound.uniform[i].size);
        }
    }
    const VC::ComputeDriverLayout& compute = pipe.compute_layout;
    LOG_INFO(Render_Vulkan,
             "[nvn] storage buffer without a range ({}): program {:016x} stage {} source {} slot {} "
             "(binding {}, {}, entry {:#x}/{:#x}); bound storage slots [{}] uniform slots [{}]; "
             "compute layout uniform {}@{:#x} storage {}@{:#x}",
             graphics ? "graphics" : "compute", hash, stage, source, slot, binding.binding,
             binding.is_written ? "written" : "read", resolved.address, resolved.size,
             storage_slots, uniform_slots, compute.uniform_count, compute.uniform_offset,
             compute.storage_count, compute.storage_offset);
}

const DescriptorView& DrawContext::ViewOf(Texture& texture, const Storage& s,
                                           Shader::TextureType type, bool is_image) {
    const u32 kind = static_cast<u32>(type) << 1 | (is_image ? 1u : 0u);
    DescriptorView& slot = texture.descriptor;
    if (slot.storage == &s && slot.kind == kind && slot.storage_format == s.host.format) {
        return slot;
    }
    const u32 level_base = texture.desc.view.set_levels ? texture.desc.view.base_level : 0;
    ViewKey key{};
    key.format = s.host.bc_standin ? StandinViewFormat(texture.host, s.host) : texture.host.format;
    key.aspect = s.aspect;
    if (s.host.depth && s.host.stencil) {
        key.aspect = SamplesStencil(texture) ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
    }
    key.base_level = (std::min)(level_base, s.levels - 1);
    key.levels = texture.desc.view.set_levels && texture.desc.view.nlevels != 0
                     ? (std::max<u32>)(1u, (std::min<u32>)(texture.desc.view.nlevels,
                                                           s.levels - key.base_level))
                     : s.levels - key.base_level;
    const u32 layer_base = texture.desc.view.set_layers ? texture.desc.view.min_layer : 0;
    const bool slices = s.type == VK_IMAGE_TYPE_3D && !is_image &&
                        (s.create_flags & VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT) != 0;
    const u32 total_layers =
        s.type == VK_IMAGE_TYPE_3D ? (std::max)(s.extent.depth >> key.base_level, 1u) : s.layers;
    const auto view_target = static_cast<TexTarget>(
        texture.desc.view.set_target ? s32{texture.desc.view.target} : texture.desc.target);
    key.base_layer = (std::min)(layer_base, total_layers - 1);
    const u32 layer_count =
        ViewLayerCount(view_target, texture.desc.view.set_layers != 0, texture.desc.view.nlayers,
                       key.base_layer, total_layers);
    key.swizzle = is_image ? 0
                           : PackSwizzle(ComposeStandinSwizzle(TextureSwizzle(texture),
                                                               BcStandinOf(s.host)));
    bool compatible = true;
    switch (type) {
    case Shader::TextureType::Color1D:
        key.type = VK_IMAGE_VIEW_TYPE_1D;
        key.layers = 1;
        compatible = s.type == VK_IMAGE_TYPE_1D;
        break;
    case Shader::TextureType::ColorArray1D:
        key.type = VK_IMAGE_VIEW_TYPE_1D_ARRAY;
        key.layers = layer_count;
        compatible = s.type == VK_IMAGE_TYPE_1D;
        break;
    case Shader::TextureType::Color3D:
        key.type = VK_IMAGE_VIEW_TYPE_3D;
        key.layers = 1;
        key.base_layer = 0;
        compatible = s.type == VK_IMAGE_TYPE_3D;
        break;
    case Shader::TextureType::ColorCube:
        key.type = VK_IMAGE_VIEW_TYPE_CUBE;
        key.layers = 6;
        compatible = s.type == VK_IMAGE_TYPE_2D && layer_count >= 6 &&
                     (s.create_flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) != 0;
        break;
    case Shader::TextureType::ColorArrayCube:
        key.type = VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
        key.layers = layer_count / 6 * 6;
        compatible = s.type == VK_IMAGE_TYPE_2D && layer_count >= 6 &&
                     (s.create_flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT) != 0;
        break;
    case Shader::TextureType::ColorArray2D:
        key.type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        key.layers = layer_count;
        compatible = s.type == VK_IMAGE_TYPE_2D || slices;
        break;
    case Shader::TextureType::Buffer:
        compatible = false;
        break;
    default:
        key.type = VK_IMAGE_VIEW_TYPE_2D;
        key.layers = 1;
        compatible = s.type == VK_IMAGE_TYPE_2D || slices;
        break;
    }
    if (slices && key.type != VK_IMAGE_VIEW_TYPE_3D) {
        key.levels = 1;
    }
    if (is_image) {
        const bool own_format = texture.host.storage;
        if (!own_format && texture.host.storage_view != VK_FORMAT_UNDEFINED) {
            key.format = texture.host.storage_view;
        }
        if (((s.usage & VK_IMAGE_USAGE_STORAGE_BIT) == 0 && !s.can_upgrade_storage) ||
            s.astc_gpu || (!own_format && texture.host.storage_view == VK_FORMAT_UNDEFINED)) {
            compatible = false;
        }
    }
    if (s.host.bc_standin && !ViewsBcStandin(key.format, s.host.format)) {
        compatible = compatible && !is_image && key.format == VK_FORMAT_UNDEFINED &&
                     s.standin_srgb_view;
    }
    slot.view = VK_NULL_HANDLE;
    slot.storage = &s;
    slot.storage_format = s.host.format;
    slot.kind = kind;
    slot.compatible = compatible;
    slot.anisotropy = compatible && ViewSupportsAnisotropy(key.format, key.type, key.levels);
    slot.key = key;
    return slot;
}

std::shared_ptr<Texture> DrawContext::ScaledTextureFor(Texture& texture, bool graphics,
                                                       bool is_image, bool written) {
    Storage& s = *texture.storage;
    if (written || !s.scaled || s.scale_owner != nullptr || s.samples != VK_SAMPLE_COUNT_1_BIT ||
        (graphics && !targets_scaled)) {
        return nullptr;
    }
    if (!graphics && s.host.depth && impl.ResamplesDepth(s)) {
        return nullptr;
    }
    Storage& twin_storage = *s.scaled;
    if (twin_storage.image_failed) {
        return nullptr;
    }
    bool use_twin = false;
    if (graphics && IsBoundTarget(&twin_storage)) {
        use_twin = true;
    } else if (Rescale::TwinIsCurrent(s.scale_state) && !host->HostNeedsNativeUpdate(s)) {
        use_twin = impl.EnsureImage(twin_storage);
    }
    static_cast<void>(is_image);
    return use_twin ? impl.ScaledTextureOf(texture) : nullptr;
}

ImageSetStamp DrawContext::CurrentImageSetStamp() const {
    return {submission != nullptr ? submission->seq : ~u64{0}, impl.texture_change_epoch,
            resources.samplers_epoch};
}

std::optional<std::span<const u32>> DrawContext::FilledTableEntries(
    const VC::DescriptorBinding& binding) {
    const u32 stage = static_cast<u32>(binding.stage);
    const VC::HandleRef& ref = binding.texture;
    if (ref.source != VC::HandleSource::UniformBuffer || !ref.per_element ||
        ref.element_stride < sizeof(u32) || VC::IsUniformHandlePair(binding)) {
        return std::nullopt;
    }
    const u8* const block = UniformBlockBytes(stage, ref.slot);
    if (block == nullptr) {
        return std::nullopt;
    }
    const BufferBinding& buffer = stages[stage].uniform[ref.slot];
    const u64 begin = u64{ref.byte_offset} + sizeof(u32);
    const u32 count =
        begin > buffer.size
            ? 0
            : static_cast<u32>((std::min)(u64{binding.count},
                                          (buffer.size - begin) / ref.element_stride + 1));
    const HandleTableMemo::Key key{buffer.address + ref.byte_offset, count, ref.element_stride,
                                   texture_pool_base};
    const size_t bytes = count != 0 ? size_t{count - 1} * ref.element_stride + sizeof(u32) : 0;
    return handle_tables.Filled(
        key, CurrentImageSetStamp(), {block + ref.byte_offset, bytes}, [&](u32 word) {
            const auto handle = static_cast<u32>(VC::RebaseHandleWord(
                word, VC::HandleWordKind::Texture, texture_pool_base, sampler_pool_base));
            return !TextureOfId(VC::TextureIdOf(handle));
        });
}

bool DrawContext::ReadImageSet(const VC::DescriptorLayout& layout) {
    image_words.clear();
    UniformBlock block;
    const auto handle_word = [&](u32 stage, const VC::HandleRef& ref,
                                 VC::HandleWordKind kind) -> std::optional<u32> {
        if (ref.source != VC::HandleSource::UniformBuffer) {
            return ReadHandleWord(stage, ref, kind);
        }
        const std::optional<u32> value = ReadBlockWord(block, stage, ref);
        if (!value) {
            return std::nullopt;
        }
        return static_cast<u32>(
            VC::RebaseHandleWord(*value, kind, texture_pool_base, sampler_pool_base));
    };
    for (const VC::DescriptorBinding& binding : layout.bindings) {
        if (binding.kind == VC::DescriptorKind::StorageImage) {
            return false;
        }
        if (binding.kind != VC::DescriptorKind::CombinedImageSampler) {
            continue;
        }
        if (image_words.size() + binding.count > ImageSetMemo::MAX_IMAGES) {
            return false;
        }
        const u32 stage = static_cast<u32>(binding.stage);
        const bool word_pair = IsUniformHandlePair(binding.texture, binding.sampler);
        const u32 shape = ImageSetWord::ShapeOf(static_cast<u32>(binding.type), binding.count,
                                                binding.is_integer, word_pair);
        for (u32 i = 0; i < binding.count; ++i) {
            const VC::HandleRef texture_ref = VC::HandleElement(binding.texture, i);
            const VC::HandleRef sampler_ref = VC::HandleElement(binding.sampler, i);
            ImageSetWord& word = image_words.emplace_back();
            word.shape = shape;
            if (word_pair) {
                const std::optional<u32> a = ReadBlockWord(block, stage, texture_ref);
                const std::optional<u32> b = ReadBlockWord(block, stage, sampler_ref);
                word.texture = a || b ? static_cast<u32>(VC::RebaseHandleWord(
                                            a.value_or(0) | b.value_or(0),
                                            VC::HandleWordKind::Texture, texture_pool_base,
                                            sampler_pool_base))
                                      : 0;
                continue;
            }
            word.texture =
                texture_ref.source == VC::HandleSource::Combined && stage < BIND_STAGES &&
                        texture_ref.slot < stages[stage].combined.size()
                    ? static_cast<u32>(stages[stage].combined[texture_ref.slot])
                : texture_ref.source == VC::HandleSource::UniformBuffer
                    ? handle_word(stage, texture_ref, VC::HandleWordKind::Texture).value_or(0)
                    : ReadBindingHandleWord(layout, binding, texture_ref,
                                            VC::HandleWordKind::Texture, i)
                          .value_or(0);
            if (sampler_ref.source != VC::HandleSource::None) {
                word.sampler =
                    handle_word(stage, sampler_ref, VC::HandleWordKind::SeparateSampler)
                        .value_or(0);
            }
        }
    }
    return !image_words.empty();
}

bool DrawContext::BuildDescriptors(PipelineBase& pipe, DrawPlan& plan, bool graphics) {
    const Common::FrameStats::Scope timing{Common::FrameStats::Cause::BuildDescriptors};
    plan.graphics = graphics;
    plan.flight = &(*flight_ptr);
    plan.images_resolved = pass_open;
    if (graphics) {
        const bool same_pipe = pass_open && dbg_last_pipe == &pipe;
        bool same_tex = same_pipe;
        bool same_uni = same_pipe;
        bool same_storage = same_pipe;
        if (same_pipe) {
            for (u32 s = 0; s < BIND_STAGES; ++s) {
                same_tex &= combined_gen[s] == dbg_last_combined[s] &&
                            handle_gen[s] == dbg_last_handle[s];
                same_uni &= uniform_gen[s] == dbg_last_uniform[s];
                same_storage &= storage_gen[s] == dbg_last_storage[s];
            }
        }
        ++dbg_draws;
        dbg_same_pipe += same_pipe ? 1 : 0;
        dbg_same_tex += same_tex ? 1 : 0;
        dbg_same_uni += same_uni ? 1 : 0;
        dbg_same_all += (same_tex && same_uni && same_storage) ? 1 : 0;
        dbg_last_pipe = &pipe;
        dbg_last_combined = combined_gen;
        dbg_last_handle = handle_gen;
        dbg_last_uniform = uniform_gen;
        dbg_last_storage = storage_gen;
    }
    if (graphics) {
        compute_groups = {};
        compute_thread_group = {};
    }
    const VC::DescriptorLayout& layout = pipe.descriptors;
    if (!layout.bindings.empty()) {
        const auto* const base = reinterpret_cast<const char*>(layout.bindings.data());
        const size_t bytes =
            (std::min)(layout.bindings.size() * sizeof(VC::DescriptorBinding), size_t{2048});
        for (size_t offset = 0; offset < bytes; offset += 64) {
            _mm_prefetch(base + offset, _MM_HINT_T0);
        }
    }
    const Storage* depth_attachment =
        graphics && depth_target.texture ? depth_target.texture->storage.get() : nullptr;
    const auto can_read_depth = [&] {
        if (!depth_attachment || impl.device.ApiVersion() < VK_API_VERSION_1_3 ||
            depth_target.alias || !depth_attachment->host.depth ||
            depth_attachment->samples != VK_SAMPLE_COUNT_1_BIT || depth_attachment->levels != 1 ||
            depth_attachment->layers != 1 || layout.stores_raw_global_memory) {
            return false;
        }
        const auto state = MakeDynamicFixedState(fixed);
        return !state.depth_write_enable &&
               !state.WritesStencil(stencil[0].write_mask, stencil[1].write_mask) &&
               std::ranges::none_of(layout.bindings, [](const VC::DescriptorBinding& binding) {
                   return binding.is_written;
               });
    };
    if (pass_open && pass_read_only_depth && can_read_depth()) {
        plan.read_only_depth = true;
    }
    const bool rescaling = impl.RescaleFactor().Active();
    static const bool image_cache_enabled = Common::Switch::Get("EDEN_NX2_TRY_IMAGE_CACHE") != nullptr;
    const bool image_cache_allowed = image_cache_enabled && graphics && pass_open &&
                                     !diag_bindings && !layout.uses_bindless_table &&
                                     !rescaling && impl.vr.trace == 0 && plan.flight != nullptr;
    image_cache_hit = false;
    if (image_cache_allowed && image_cache.valid && image_cache.pass_serial == pass_serial &&
        image_cache.flight == plan.flight && image_cache.flight_seq == plan.flight->seq &&
        image_cache.pipe == &pipe && image_cache.combined == combined_gen &&
        image_cache.handle == handle_gen && image_cache.tex_epoch == impl.texture_change_epoch &&
        image_cache.vr_active == impl.vr.active &&
        image_cache.snapshot ==
            (submission != nullptr ? submission->texture_pool_snapshot.Identity() : nullptr)) {
        bool ok = true;
        for (const ImageSectionCache::StorageCheck& check : image_cache.storages) {
            const Storage& s = *check.storage;
            if (s.view_epoch != check.view_epoch || s.image_gen != check.image_gen ||
                s.current_layout != check.layout || s.usage != check.usage ||
                s.host.format != check.format || s.host.storage_view != check.storage_view ||
                s.host.storage_alias != check.storage_alias ||
                s.host.bc_standin != check.bc_standin || s.host.depth != check.depth ||
                s.host.stencil != check.stencil ||
                s.pending_unrestricted_formats != check.pending_unrestricted || s.image_failed ||
                (static_cast<bool>(s.eye) && impl.vr.active) != check.eye_active) {
                ok = false;
                break;
            }
        }
        if (ok && image_cache.depth_relevant) {
            ok = can_read_depth() == image_cache.depth_readable;
        }
        image_cache_hit = ok;
    }
    image_cacheable = image_cache_allowed && !image_cache_hit;
    image_depth_relevant = false;
    image_depth_readable = false;
    scratch_writes.clear();
    scratch_buffers.clear();
    scratch_images.clear();
    eye_buffer_overrides.clear();
    eye_image_overrides.clear();
    eye_dispatch_targets.clear();
    eye_dispatch = false;
    plan_eye_dependent = false;
    trace_banks.clear();
    scratch_views.clear();
    scratch_template_ok = pipe.update_template != VK_NULL_HANDLE;
    prof_zero_size = false;
    std::array<VkDescriptorBufferInfo, BIND_STAGES> driver_bank{};
    alignas(64) std::array<u8, DRIVER_BANK_SIZE> bank;
    bool mesh_indirect_bank_filled = false;
    std::array<VkDescriptorBufferInfo, BIND_STAGES> handle_bank{};
    const Context::Impl::RawGlobalTable* raw_table = nullptr;
    u64 coverage_ring = 0;
    const Context::Impl::RawWriteThroughTable* alias_table = nullptr;
    RawAliasHeader alias_header{};
    u64 alias_generation = 0;
    if (layout.uses_raw_global_memory && impl.try_storage_vram) {
        for (const VC::DescriptorBinding& binding : layout.bindings) {
            if (binding.kind != VC::DescriptorKind::StorageBuffer || !binding.is_written) {
                continue;
            }
            for (u32 i = 0; i < binding.count; ++i) {
                const BufferBinding resolved = ResolveStorageBinding(binding, i);
                Pool* pool = nullptr;
                u64 pool_offset = 0;
                if (resolved.address != 0 && resolved.size != 0 &&
                    impl.ResolveBuffer(resolved.address, resolved.size, pool, pool_offset) &&
                    pool->backing == Pool::Backing::Imported &&
                    pool->size <= impl.try_storage_vram_max_bytes) {
                    impl.VramMirror(*pool, true);
                }
            }
        }
    }
    if (layout.uses_raw_global_memory) {
        InFlight& raw_flight = (*flight_ptr);
        coverage_ring = impl.RawCoverageRingFor(raw_flight.seq);
        if (coverage_ring != 0) {
            host->HostNeedHostReadBarrier();
        }
        for (const VC::RawPointerSource& source : layout.raw_pointers) {
            impl.PrepareRawPointer(ReadRawPointer(pipe, source));
        }
        raw_table = &impl.RawGlobalMemoryTable();
        impl.stats.raw_global_draws.fetch_add(1, std::memory_order_relaxed);
        if (raw_noted_seq != raw_flight.seq || raw_noted_generation != raw_table->generation) {
            raw_noted_seq = raw_flight.seq;
            raw_noted_generation = raw_table->generation;
            for (Pool* const pool : raw_table->pools) {
                impl.NoteUse(*pool, raw_flight.seq);
            }
        }
        if (raw_table->device && raw_flight.raw_table_kept != raw_table->device.get()) {
            raw_flight.raw_table_kept = raw_table->device.get();
            raw_flight.keepalive.push_back(raw_table->device);
        }
        plan.raw_global_writes = layout.stores_raw_global_memory;
        plan.raw_global = true;
        if (layout.raw_stores_written_through) {
            alias_table = &impl.RawStoreAliasTable();
            plan.raw_stores_written_through = true;
            alias_header = {alias_table->device.get(), alias_table->low, alias_table->high};
            alias_generation = alias_table->generation + 1;
            if (alias_noted_seq != raw_flight.seq ||
                alias_noted_generation != alias_table->generation) {
                alias_noted_seq = raw_flight.seq;
                alias_noted_generation = alias_table->generation;
                for (Pool* const pool : alias_table->pools) {
                    impl.NoteUse(*pool, raw_flight.seq);
                }
                if (alias_table->device) {
                    raw_flight.keepalive.push_back(alias_table->device);
                }
            }
        }
    }
    VkImageView dummy_2d = VK_NULL_HANDLE;
    const VkSampler fallback_sampler = *resources.fallback_sampler;

    const auto note = [&](DescReason reason) { NoteFallback(graphics, reason); };
    struct SinkSite {
        u32 stage;
        u32 slot;
    };
    const bool can_reuse_buffers = (pass_open || !host->HostHasLinearWritebacks()) &&
                                   impl.state_cache;
    const auto backing_matches = [&](const CachedBuffer& cached) {
        return cached.ref.pool != nullptr && cached.ref.buffer != VK_NULL_HANDLE &&
               cached.pool_gen == impl.pool_generation.load(std::memory_order_acquire);
    };
    const auto buffer_info = [&](const BufferBinding& binding, bool write, bool uniform,
                                 const SinkSite* sink = nullptr,
                                 CachedBuffer* slot_cache = nullptr, bool imported_only = false) {
        const auto fallback = [&]() {
            if (write && !uniform && sink != nullptr) {
                return VkDescriptorBufferInfo{
                    resources.SinkBuffer(),
                    resources.SinkSlice(ProfStageHash(sink->stage), sink->stage, sink->slot),
                    DrawResources::SINK_SLICE_SIZE};
            }
            return VkDescriptorBufferInfo{resources.DummyBuffer(), 0, 4096};
        };
        u64 bound_size = binding.size;
        bool unsized = false;
        if (binding.address == 0 || (bound_size == 0 && uniform)) {
            const bool zero_size = binding.address != 0;
            if (uniform && sink != nullptr) {
                const u64 hash = ProfStageHash(sink->stage);
                if (unbound_logged.emplace(hash, sink->stage, zero_size ? 101u : 100u, sink->slot)
                        .second) {
                    LOG_INFO(Render_Vulkan,
                             "[nvn] uniform buffer slot {} of program {:016x} stage {} is bound with "
                             "{}: it reads zero",
                             sink->slot, hash, sink->stage,
                             zero_size ? "an address and size 0" : "no address");
                }
            }
            note(uniform ? (zero_size ? DescReason::UniformZeroSize : DescReason::UniformUnbound)
                         : DescReason::StorageUnbound);
            return fallback();
        }
        const u64 current_seq = plan.flight->seq;
        u64 size = uniform ? (std::min)(bound_size, MAX_UNIFORM_RANGE) : bound_size;
        if (uniform) {
            const u64 end = binding.address + size;
            const u64 boundary = end & ~u64{0xFFF};
            Pool* pool = nullptr;
            u64 pool_offset = 0;
            if (boundary > binding.address && end != boundary && end - boundary < 0x100 &&
                !impl.ResolveBuffer(binding.address, size, pool, pool_offset) &&
                impl.ResolveBuffer(binding.address, boundary - binding.address, pool,
                                   pool_offset)) {
                size = boundary - binding.address;
            }
        }
        size_t snapshot_range =
            (uniform || impl.storage_snapshot) && !write && usnap.Active()
                ? usnap.Find(binding.address, size)
                : UniformSnapshotView::npos;
        bool overlaps = InlineUpdatePending(binding.address, size);
        // A uniform covered by the submission's snapshot is read from the snapshot upload:
        // resolve the guest range only when the snapshot cannot serve it. (Snapshot upload
        // offsets are 256-byte aligned only for aligned guest addresses.)
        if (uniform && !write && snapshot_range != UniformSnapshotView::npos && !overlaps &&
            (binding.address & 0xFF) == 0) {
            UniformSnapshotView::Upload& upload = usnap.UploadAt(snapshot_range);
            if (upload.buffer) {
                const u64 snapshot_offset =
                    upload.offset + (binding.address - usnap.RangeAt(snapshot_range).begin);
                if (snapshot_offset % 256 == 0) {
                    if (slot_cache) {
                        slot_cache->snapshot_index = snapshot_range;
                    }
                    ++counters.uniform_snapshot_binds;
                    return VkDescriptorBufferInfo{upload.buffer, snapshot_offset, size};
                }
            } else if (const auto info = SnapshotUniform(snapshot_range, binding.address, size)) {
                if (slot_cache) {
                    slot_cache->snapshot_index = snapshot_range;
                }
                return *info;
            }
        }
        BufferRef ref;
        bool resolved = false;
        if (can_reuse_buffers && slot_cache && bound_size && slot_cache->address == binding.address &&
            slot_cache->binding_size == bound_size && backing_matches(*slot_cache)) {
            ref = slot_cache->ref;
            size = ref.range;
            resolved = true;
            impl.NoteUse(*ref.pool, current_seq);
        }
        if (!resolved) {
            if (bound_size == 0) {
                if (Debug::Get().no_zero_size) {
                    note(DescReason::StorageZeroSize);
                    return fallback();
                }
                Pool* pool = nullptr;
                u64 pool_offset = 0;
                if (!host->HostResolvePoolRange(binding.address, 1, pool, pool_offset, "buffer")) {
                    note(DescReason::StorageUnresolved);
                    return fallback();
                }
                const u64 rest =
                    (std::min<u64>)(pool->size - pool_offset, ZERO_SIZE_RANGE_MAX) & ~u64{3};
                note(DescReason::StorageZeroSize);
                if (rest == 0) {
                    return fallback();
                }
                bound_size = rest;
                prof_zero_size = true;
                unsized = true;
                size = bound_size;
            }
            if (!unsized) {
                overlaps = InlineUpdatePending(binding.address, size);
            }
            resolved = can_reuse_buffers && slot_cache != nullptr &&
                       backing_matches(*slot_cache) &&
                       RebaseInPool(slot_cache->ref, binding.address, size, ref) &&
                       binding.address < impl.NextPoolAddress(*ref.pool, slot_cache->pool_gen);
            if (resolved) {
                impl.NoteUse(*ref.pool, current_seq);
            } else {
                resolved = ResolveBufferCached(binding.address, size, ref);
            }
            if (resolved && slot_cache != nullptr && !unsized && ref.pool != nullptr &&
                (!imported_only || ref.pool->backing == Pool::Backing::Imported) &&
                !ref.pool->pending.load(std::memory_order_acquire) && !ref.pool->upload_pending) {
                *slot_cache = {
                    .ref = ref,
                    .pool_gen = impl.pool_generation.load(std::memory_order_acquire),
                    .address = binding.address,
                    .binding_size = bound_size,
                };
            }
        }
        if (unsized) {
            overlaps = false;
            snapshot_range = (uniform || impl.storage_snapshot) && !write && usnap.Active()
                                 ? usnap.Find(binding.address, size)
                                 : UniformSnapshotView::npos;
        }
        const bool misaligned = resolved && uniform && (ref.offset % 256) != 0;
        const auto check_needs_gpu_source = [&] {
            return resolved && !write && snapshot_range == UniformSnapshotView::npos &&
                   (ref.pool->backing == Pool::Backing::DeviceLocal ||
                    HasOverlappingShadow(*ref.pool, ref.pool_offset, ref.pool_offset + size) ||
                    impl.NeedsGpuFlushForUniform(binding.address, binding.address + size,
                                                 current_seq));
        };
        if (misaligned && check_needs_gpu_source()) {
            const BufferRef copy = AllocArena(size, 256, nullptr);
            if (copy.buffer) {
                if (overlaps) {
                    plan.flush_inline = true;
                }
                plan.UseRange(ref.pool, ref.pool_offset, size, false, DrawPlan::RangeUse::NO_INFO,
                              false, false, ref.direct_imported);
                plan.uniform_copies.push_back(
                    {ref.buffer, ref.offset, copy.buffer, copy.offset, size});
                if (cs_mode != CostSplit::Mode::Count) [[unlikely]] {
                    CostSplitNote(CostSplit::Data::Uniform, ref, size, true);
                }
                return VkDescriptorBufferInfo{copy.buffer, copy.offset, size};
            }
        }
        bool flush_inline_to_pool = false;
        if (overlaps && !misaligned && resolved && !write &&
            snapshot_range == UniformSnapshotView::npos) {
            if (!pass_open || check_needs_gpu_source()) {
                flush_inline_to_pool = true;
                plan.flush_inline = true;
            }
        }
        const bool use_private_copy = (overlaps && !flush_inline_to_pool) || misaligned;
        if (cs_mode != CostSplit::Mode::Count) [[unlikely]] {
            CostSplitNote(uniform ? CostSplit::Data::Uniform : CostSplit::Data::Storage, ref, size,
                          use_private_copy);
        }
        if (use_private_copy) {
            if (uniform && !write && !unsized && overlaps && !flush_inline_to_pool &&
                snapshot_range == UniformSnapshotView::npos && !misaligned && !usnap.Active()) {
                if (const auto cached = CachedUniformCopy(binding.address, size, current_seq)) {
                    return *cached;
                }
            }
            if (write) {
                host->HostUnsupported("Draw", "storage buffer under an inline uniform update");
            }
            u8* pointer = nullptr;
            const BufferRef copy = AllocArena(size, 256, &pointer);
            if (copy.buffer) {
                if (snapshot_range != UniformSnapshotView::npos) {
                    std::memcpy(pointer, usnap.Bytes(snapshot_range, binding.address), size);
                } else {
                    if (const u8* source = impl.GuestPointer(binding.address, size)) {
                        std::memcpy(pointer, source, size);
                    } else if (VC::GuestMemory* memory = impl.guest.load(std::memory_order_acquire);
                               !memory || !memory->Read(binding.address, pointer, size)) {
                        std::memset(pointer, 0, size);
                    }
                    impl.ApplyPendingInlineWrites(binding.address, pointer, size, current_seq);
                }
                for (const InlineUpdate& update : inline_updates) {
                    const u64 begin = (std::max)(update.address, binding.address);
                    const u64 end = (std::min)(update.address + update.size, binding.address + size);
                    if (begin < end) {
                        std::memcpy(pointer + (begin - binding.address),
                                    update.data + (begin - update.address), end - begin);
                    }
                }
                return VkDescriptorBufferInfo{copy.buffer, copy.offset, size};
            }
        }
        if (snapshot_range != UniformSnapshotView::npos) {
            UniformSnapshotView::Upload& upload = usnap.UploadAt(snapshot_range);
            if (upload.buffer) {
                const u64 snapshot_offset =
                    upload.offset + (binding.address - usnap.RangeAt(snapshot_range).begin);
                if (snapshot_offset % 256 == 0) {
                    if (slot_cache) {
                        slot_cache->snapshot_index = snapshot_range;
                    }
                    ++counters.uniform_snapshot_binds;
                    return VkDescriptorBufferInfo{upload.buffer, snapshot_offset, size};
                }
            } else if (const auto info = SnapshotUniform(snapshot_range, binding.address, size)) {
                if (slot_cache) {
                    slot_cache->snapshot_index = snapshot_range;
                }
                return *info;
            }
        }
        if (!resolved) {
            note(uniform ? DescReason::UniformUnresolved : DescReason::StorageUnresolved);
            return fallback();
        }
        if (graphics && !write && !unsized && !ref.direct_imported &&
            ref.pool->backing == Pool::Backing::Mirror) {
            if (const BufferRef copy = TryCopyMirrorRangeToArena(
                    *ref.pool, ref.pool_offset, binding.address, size, uniform ? 256 : 64);
                copy.buffer) {
                if (cs_mode != CostSplit::Mode::Count) [[unlikely]] {
                    CostSplitNote(uniform ? CostSplit::Data::Uniform : CostSplit::Data::Storage,
                                  ref, size, true);
                }
                return VkDescriptorBufferInfo{copy.buffer, copy.offset, size};
            }
        }
        const Debug::Config& debug = Debug::Get();
        const bool storage_candidate =
            !uniform && !unsized && (!layout.uses_raw_global_memory || impl.try_storage_vram) &&
            ref.pool->backing == Pool::Backing::Imported && (write || impl.storage_mirror);
        const bool ubo_candidate = uniform && !write && impl.ubo_mirror && ref.pool != nullptr &&
                                   ref.pool->backing == Pool::Backing::Imported;
        const bool split_shared = !unsized && !layout.uses_raw_global_memory &&
                                  ref.direct_imported && impl.refused_shadow &&
                                  debug.shadow_storage;
        const bool split_candidate =
            split_shared && write && !uniform &&
            size <= (impl.pool_mirror_mode != 0 ? debug.refused_shadow_max_bytes
                                                : debug.shadow_max_bytes);
        const bool shadowable =
            ubo_candidate || split_candidate ||
            (storage_candidate && (impl.pool_mirror_mode != 0
                                       ? true
                                       : write && debug.shadow_storage && size <= debug.shadow_max_bytes));
        plan.shadow_candidates |= shadowable;
        const bool split_reader = split_shared && !write && impl.pool_mirror_mode != 0;
        plan.UseRange(ref.pool, ref.pool_offset, size, write,
                      static_cast<u32>(scratch_buffers.size()), shadowable || split_reader,
                      ubo_candidate,
                      ref.direct_imported);
        if (cs_mode != CostSplit::Mode::Count && !write) [[unlikely]] {
            CostSplitToRing(uniform ? CostSplit::Data::Uniform : CostSplit::Data::Storage, ref,
                            binding.address, size);
        }
        return VkDescriptorBufferInfo{ref.buffer, ref.offset, size};
    };

    const bool reuse_bindings = can_reuse_buffers && cs_mode == CostSplit::Mode::Count;
    const auto reuse_uniform = [&](const BufferBinding& range, CachedBuffer& cached) {
        const u64 size = (std::min)(range.size, MAX_UNIFORM_RANGE);
        const BufferRef& ref = cached.ref;
        const bool exact = cached.address == range.address && cached.binding_size == range.size &&
                           ref.range == size;
        const auto info = usnap.Active() ? usnap.Uploaded(cached.snapshot_index, range.address, size)
                                         : VkDescriptorBufferInfo{};
        if (!backing_matches(cached)) {
            return false;
        }
        if (!info.buffer) {
            BufferRef moved;
            if (!exact && !RebaseSlot(cached, range.address, size, moved)) {
                return false;
            }
            const bool known_miss = exact && cached.snapshot_miss == usnap.Epoch();
            if (ref.pool->backing != Pool::Backing::Imported ||
                (exact ? ref.offset : moved.offset) % 256 != 0 ||
                (!known_miss && usnap.Find(range.address, size) != UniformSnapshotView::npos)) {
                return false;
            }
            if (!exact) {
                cached.ref = moved;
                cached.address = range.address;
                cached.binding_size = range.size;
                cached.snapshot_index = UniformSnapshotView::npos;
            }
            cached.snapshot_miss = usnap.Epoch();
            impl.NoteUse(*ref.pool, plan.flight->seq);
            plan.shadow_candidates |= impl.ubo_mirror;
            plan.UseRange(ref.pool, ref.pool_offset, size, false,
                          static_cast<u32>(scratch_buffers.size()), impl.ubo_mirror, impl.ubo_mirror);
            AppendBufferInfo(scratch_buffers, ref.buffer, ref.offset, size);
            return true;
        }
        u64 offset = ref.pool_offset;
        if (!exact) {
            Pool* pool = nullptr;
            if (BufferRef moved; RebaseSlot(cached, range.address, info.range, moved)) {
                offset = moved.pool_offset;
            } else if (!impl.ResolveBuffer(range.address, info.range, pool, offset) ||
                       pool != cached.ref.pool) {
                return false;
            }
        }
        if (offset % 256 != 0) {
            return false;
        }
        impl.NoteUse(*cached.ref.pool, plan.flight->seq);
        ++counters.uniform_snapshot_binds;
        AppendBufferInfo(scratch_buffers, info.buffer, info.offset, info.range);
        return true;
    };
    const auto append_buffer = [&](const VkDescriptorBufferInfo& info) {
        AppendBufferInfo(scratch_buffers, info.buffer, info.offset, info.range);
    };
    const HandleStorageMemo<VC::HandleProgramBuffer>::Scope handle_storage{handle_storage_memo,
                                                                         &layout};
    u32 texture_index = 0;
    u32 image_index = 0;
    const bool images_read =
        graphics && pass_open && !rescaling && !diag_bindings && !impl.vr.active &&
        plan.images.empty() && plan.bindings.empty() && !Debug::Tracing() && ReadImageSet(layout);
    const auto texture_at = [&](u32 id) -> const std::shared_ptr<Texture>& {
        return TextureOfId(id);
    };
    const auto sampler_at = [&](u32 id) { return SamplerSerialOfId(id); };
    u64 image_set_hash = 0;
    const ImageSetMemo::Set* image_set = nullptr;
    if (images_read) {
        image_set_hash = ImageSetMemo::HashOf(image_words);
        image_set = image_sets.Find(image_words, image_set_hash, CurrentImageSetStamp(), texture_at,
                                    sampler_at,
                                    [&](const Storage* storage) { return IsBoundTarget(storage); });
        if (image_set != nullptr) {
            ImageSetMemo::Serve(*image_set, plan, scratch_images);
            for (const DrawPlan::ImageBinding& binding : plan.bindings) {
                impl.NoteUse(*binding.texture, plan.flight->seq);
            }
            if (image_set->tracked_images) {
                counters.sampled_in_general += ImageSetMemo::SampledInGeneral(*image_set);
            }
            ++counters.image_set_hits;
        } else {
            ++counters.image_set_misses;
        }
    }
    size_t image_word = 0;
    for (const VC::DescriptorBinding& binding : layout.bindings) {
        const u32 stage = static_cast<u32>(binding.stage);
        const u32 count = binding.count;
        scratch_template_ok &= count >= 1;
        switch (binding.kind) {
        case VC::DescriptorKind::UniformBuffer: {
            for (u32 i = 0; i < count; ++i) {
                switch (binding.role) {
                case VC::DescriptorRole::DriverTable: {
                    if (mesh_indirect_bank.buffer && (stage == STAGE_TASK || stage == STAGE_MESH)) {
                        if (!mesh_indirect_bank_filled) {
                            u8* const pointer = bank.data();
                            FillDriverBank(STAGE_TASK, stages[STAGE_TASK], PushConstants(false),
                                           mesh_dims, 0, texture_pool_base, sampler_pool_base,
                                           0, pointer);
                            WriteStorageTable(STAGE_MESH, stages[STAGE_MESH], pointer);
                            std::memcpy(pointer + VC::DriverMeshIndirectOffset,
                                        &mesh_indirect_dimensions, sizeof(mesh_indirect_dimensions));
                            if (raw_table != nullptr) {
                                WriteRawGlobalTable(raw_table->device.get(), coverage_ring,
                                                    std::span<u8>{pointer, DRIVER_BANK_SIZE},
                                                    alias_header);
                            }
                            std::memcpy(mesh_indirect_bank_cpu, pointer, bank.size());
                            ++counters.driver_bank_uploads;
                            mesh_indirect_bank_filled = true;
                        }
                        scratch_buffers.push_back({mesh_indirect_bank.buffer,
                                                   mesh_indirect_bank.offset,
                                                   mesh_indirect_bank.range});
                        break;
                    }
                    VkDescriptorBufferInfo& ref = driver_bank[stage];
                    if (!ref.buffer) {
                        const u64 seq = plan.flight->seq;
                        const u64 raw_generation = raw_table ? raw_table->generation + 1 : 0;
                        const void* raw_device = raw_table ? raw_table->device.get() : nullptr;
                        if (binding.stage == VC::ShaderStage::Compute) {
                            ComputeBankCache& cache = compute_driver_bank;
                            if (cache.seq != seq || cache.uniform_gen != compute_uniform_gen ||
                                cache.storage_gen != storage_gen[STAGE_COMPUTE] ||
                                cache.handle_gen != handle_gen[STAGE_COMPUTE] ||
                                cache.push_gen != push_gen[1] || cache.raw_gen != raw_generation ||
                                cache.raw_device != raw_device ||
                                cache.coverage_ring != coverage_ring ||
                                cache.alias_gen != alias_generation ||
                                cache.groups != compute_groups ||
                                cache.layout != pipe.compute_layout) {
                                u8* destination = nullptr;
                                cache.ref = AllocArena(DRIVER_BANK_SIZE, 256, &destination);
                                u8* const pointer = bank.data();
                                ++counters.driver_bank_uploads;
                                FillComputeBank(pipe.compute_layout, pointer);
                                if (raw_table != nullptr) {
                                    WriteRawGlobalTable(raw_table->device.get(), coverage_ring,
                                                        std::span<u8>{pointer, DRIVER_BANK_SIZE},
                                                        alias_header);
                                }
                                std::memcpy(destination, pointer, bank.size());
                                cache.seq = seq;
                                cache.uniform_gen = compute_uniform_gen;
                                cache.storage_gen = storage_gen[STAGE_COMPUTE];
                                cache.handle_gen = handle_gen[STAGE_COMPUTE];
                                cache.push_gen = push_gen[1];
                                cache.raw_gen = raw_generation;
                                cache.raw_device = raw_device;
                                cache.coverage_ring = coverage_ring;
                                cache.alias_gen = alias_generation;
                                cache.groups = compute_groups;
                                cache.layout = pipe.compute_layout;
                            }
                            ref = {cache.ref.buffer, cache.ref.offset, DRIVER_BANK_SIZE};
                        } else {
                            BankCache& cache = driver_banks[stage];
                            const u64 pool_bases = u64{texture_pool_base} << 32 | sampler_pool_base;
                            const u32 alpha_reference =
                                stage == STAGE_FRAGMENT ? fixed.alpha_ref_bits : 0;
                            if (cache.seq != seq || cache.a != storage_gen[stage] ||
                                cache.b != push_gen[0] || cache.c != raw_generation ||
                                cache.d != raw_device || cache.e != mesh_draw_gen ||
                                cache.f != coverage_ring || cache.g != alias_generation ||
                                cache.h != pool_bases || cache.i != alpha_reference) {
                                u8* destination = nullptr;
                                cache.ref = AllocArena(DRIVER_BANK_SIZE, 256, &destination);
                                u8* const pointer = bank.data();
                                ++counters.driver_bank_uploads;
                                FillDriverBank(stage, stages[stage], PushConstants(false), mesh_dims,
                                               mesh_first, texture_pool_base, sampler_pool_base,
                                               alpha_reference, pointer);
                                if (raw_table != nullptr) {
                                    WriteRawGlobalTable(raw_table->device.get(), coverage_ring,
                                                        std::span<u8>{pointer, DRIVER_BANK_SIZE},
                                                        alias_header);
                                }
                                std::memcpy(destination, pointer, bank.size());
                                cache.seq = seq;
                                cache.a = storage_gen[stage];
                                cache.b = push_gen[0];
                                cache.c = raw_generation;
                                cache.d = raw_device;
                                cache.e = mesh_draw_gen;
                                cache.f = coverage_ring;
                                cache.g = alias_generation;
                                cache.h = pool_bases;
                                cache.i = alpha_reference;
                            }
                            ref = {cache.ref.buffer, cache.ref.offset, DRIVER_BANK_SIZE};
                        }
                    }
                    append_buffer(ref);
                    break;
                }
                case VC::DescriptorRole::HandleTable: {
                    VkDescriptorBufferInfo& ref = handle_bank[stage];
                    if (!ref.buffer) {
                        BankCache& cache = handle_banks[stage];
                        const u64 seq = plan.flight->seq;
                        if (cache.seq != seq || cache.a != handle_gen[stage]) {
                            u8* pointer = nullptr;
                            cache.ref = AllocArena(VC::HandleBankEnd, 256, &pointer);
                            ++counters.handle_bank_uploads;
                            FillHandleBank(stages[stage], pointer);
                            cache.seq = seq;
                            cache.a = handle_gen[stage];
                        }
                        ref = {cache.ref.buffer, cache.ref.offset, VC::HandleBankEnd};
                    }
                    append_buffer(ref);
                    break;
                }
                case VC::DescriptorRole::ProgramConstants:
                    scratch_buffers.push_back(
                        {resources.ProgramConstants(pipe, stage), 0, VK_WHOLE_SIZE});
                    break;
                default: {
                    const u32 slot = binding.slot + i;
                    const size_t block = binding.stage == VC::ShaderStage::Compute ? 1 : 0;
                    if (UsesPushConstantBank(stage, slot)) {
                        BankCache& cache = push_banks[block];
                        const u64 seq = plan.flight->seq;
                        if (cache.seq != seq || cache.a != push_gen[block]) {
                            u8* pointer = nullptr;
                            cache.ref = AllocArena(VC::PushConstantBankSize, 256, &pointer);
                            std::memcpy(pointer, push_constants[block].data(),
                                        VC::PushConstantBankSize);
                            cache.seq = seq;
                            cache.a = push_gen[block];
                        }
                        scratch_buffers.push_back(
                            {cache.ref.buffer, cache.ref.offset, VC::PushConstantBankSize});
                        break;
                    }
                    if (impl.vr.active) {
                        const bool candidate =
                            graphics ? (slot <= 6 && (slot == 0 || slot == 1 || slot == 5 ||
                                                      slot == 6))
                                     : slot == 0;
                        const bool camera = candidate && EyeCameraBank(stage, slot, graphics);
                        if (impl.vr.trace) {
                            trace_banks.push_back({stage, slot, camera ? 1u : 0u});
                        }
                        if (camera) {
                            break; // a camera: each eye reads its own private copy
                        }
                    } else if (impl.vr.watch && graphics) [[unlikely]] {
                        WatchChaseCamera(stage, slot);
                    }
                    const SinkSite site{stage, slot};
                    CachedBuffer* const slot_cache =
                        slot < uniform_cache[stage].size() ? &uniform_cache[stage][slot] : nullptr;
                    static constexpr BufferBinding empty_binding{};
                    const BufferBinding& range =
                        slot < stages[stage].uniform.size() ? stages[stage].uniform[slot]
                                                            : empty_binding;
                    if (!reuse_bindings || !slot_cache || !range.address || !range.size ||
                        InlineUpdatePending(range.address, range.size) ||
                        !reuse_uniform(range, *slot_cache)) {
                        append_buffer(buffer_info(range, false, true, &site, slot_cache));
                    }
                    break;
                }
                }
            }
            break;
        }
        case VC::DescriptorKind::StorageBuffer: {
            for (u32 i = 0; i < count; ++i) {
                const u32 slot = binding.slot + i;
                const BufferBinding resolved =
                    AlignStorageBinding(ResolveStorageBinding(binding, i),
                                        impl.device.GetStorageBufferAlignment());
                if (resolved.address == 0 || resolved.size == 0) {
                    LogUnboundStorage(graphics, pipe, binding, slot, resolved);
                }
                CachedBuffer* slot_cache = nullptr;
                if (stage < BIND_STAGES && slot < storage_cache[stage].size()) {
                    slot_cache = &storage_cache[stage][slot];
                } else if (slot < storage_cache[STAGE_COMPUTE].size() &&
                           (binding.storage_source == VC::StorageSource::ComputeStorageEntry ||
                            binding.storage_source == VC::StorageSource::ComputeUniformEntry)) {
                    slot_cache = &storage_cache[STAGE_COMPUTE][slot];
                } else if (binding.storage_source == VC::StorageSource::UniformBufferWord ||
                           binding.storage_source == VC::StorageSource::ComputeUniformEntry) {
                    const u64 key = (resolved.address >> 4) ^ (resolved.address >> 12) ^
                                    (resolved.address >> 20);
                    slot_cache = &indirect_storage_cache[key % indirect_storage_cache.size()];
                }
                if (impl.vr.active && graphics && !binding.is_written &&
                    EyeInstanceTable(resolved, stage)) [[unlikely]] {
                    continue; // a table of per-camera matrices: each eye reads its own copy
                }
                if (reuse_bindings && slot_cache && resolved.address &&
                    resolved.size && slot_cache->address == resolved.address &&
                    slot_cache->binding_size == resolved.size && backing_matches(*slot_cache) &&
                    slot_cache->ref.pool->backing == Pool::Backing::Imported &&
                    !InlineUpdatePending(resolved.address, resolved.size)) {
                    const auto& ref = slot_cache->ref;
                    impl.NoteUse(*ref.pool, plan.flight->seq);
                    const bool shadowable = (!layout.uses_raw_global_memory || impl.try_storage_vram) &&
                                            (impl.pool_mirror_mode != 0 ||
                                             (binding.is_written && Debug::Get().shadow_storage &&
                                              ref.range <= Debug::Get().shadow_max_bytes));
                    plan.shadow_candidates |= shadowable;
                    plan.UseRange(ref.pool, ref.pool_offset, ref.range, binding.is_written,
                                  static_cast<u32>(scratch_buffers.size()), shadowable);
                    AppendBufferInfo(scratch_buffers, ref.buffer, ref.offset, ref.range);
                    continue;
                }
                const SinkSite site{stage, slot};
                const bool indirect = binding.storage_source == VC::StorageSource::UniformBufferWord ||
                                      binding.storage_source == VC::StorageSource::ComputeUniformEntry;
                append_buffer(
                    buffer_info(resolved, binding.is_written, false, &site, slot_cache, indirect));
            }
            break;
        }
        case VC::DescriptorKind::CombinedImageSampler:
        case VC::DescriptorKind::StorageImage: {
            if (image_set != nullptr) {
                break;
            }
            const bool is_image = binding.kind == VC::DescriptorKind::StorageImage;
            const bool is_table = !is_image && count > 1 && !Debug::Tracing();
            if (image_cache_hit) {
                ++(is_image ? image_index : texture_index);
                break;
            }
            if (is_image && binding.is_written) {
                image_cacheable = false;
            }
            bool binding_scaled = false;
            u32 empty_entries = 0;
            const std::optional<std::span<const u32>> filled =
                is_table && !images_read ? FilledTableEntries(binding) : std::nullopt;
            size_t next_filled = 0;
            for (u32 i = 0; i < count; ++i) {
                if (filled) {
                    const u32 next =
                        next_filled < filled->size() ? (*filled)[next_filled++] : count;
                    if (next != i) {
                        empty_entries += next - i;
                        scratch_images.insert(
                            scratch_images.end(), next - i,
                            {fallback_sampler, resources.DummyView(DummyViewType(binding.type)),
                             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
                        i = next;
                        if (i == count) {
                            break;
                        }
                    }
                }
                const VC::HandleRef texture_ref = VC::HandleElement(binding.texture, i);
                const VC::HandleRef sampler_ref = VC::HandleElement(binding.sampler, i);
                const bool word_pair = IsUniformHandlePair(texture_ref, sampler_ref);
                const ImageSetWord* const known =
                    images_read ? &image_words[image_word++] : nullptr;
                const u32 texture_word =
                    known ? known->texture
                    : word_pair
                        ? ReadUniformHandlePair(stage, texture_ref, sampler_ref,
                                                is_image ? VC::HandleWordKind::Image
                                                         : VC::HandleWordKind::Texture)
                              .value_or(0)
                    : texture_ref.source == VC::HandleSource::Combined && stage < BIND_STAGES &&
                            texture_ref.slot < stages[stage].combined.size()
                        ? static_cast<u32>(stages[stage].combined[texture_ref.slot])
                        : ReadBindingHandleWord(layout, binding, texture_ref,
                                                is_image ? VC::HandleWordKind::Image
                                                         : VC::HandleWordKind::Texture,
                                                i)
                              .value_or(0);
                const u32 sampler_word =
                    known ? known->sampler
                    : sampler_ref.source != VC::HandleSource::None && !word_pair
                        ? ReadHandleWord(stage, sampler_ref, VC::HandleWordKind::SeparateSampler)
                              .value_or(0)
                        : 0;
                const TextureSlot& texture_slot = LookupTexture(VC::TextureIdOf(texture_word));
                const std::shared_ptr<Texture>& game_texture = texture_slot.texture;
                if (is_table && !game_texture) {
                    ++empty_entries;
                    scratch_images.push_back({fallback_sampler,
                                              resources.DummyView(DummyViewType(binding.type)),
                                              VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
                    continue;
                }
                std::shared_ptr<Texture> twin;
                if (rescaling && game_texture && game_texture->storage &&
                    !game_texture->storage->image_failed) {
                    twin = ScaledTextureFor(*game_texture, graphics, is_image,
                                            is_image && binding.is_written);
                }
                const std::shared_ptr<Texture>& texture = twin ? twin : game_texture;
                Storage* const texture_storage =
                    twin ? texture->storage.get() : texture_slot.storage;
                VkDescriptorImageInfo info{fallback_sampler, VK_NULL_HANDLE,
                                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                bool bound = false;
                bool view_anisotropy = false;
                const bool pair_type_mismatch =
                    word_pair && !is_image && texture &&
                    binding.is_integer !=
                        VideoCore::Surface::IsPixelFormatInteger(texture->host.pixel_format);
                if (texture && texture_storage && !texture_storage->image_failed &&
                    !pair_type_mismatch) {
                    Storage& s = *texture_storage;
                    const DescriptorView& desc = ViewOf(*texture, s, binding.type, is_image);
                    const ViewKey& key = desc.key;
                    view_anisotropy = desc.anisotropy;
                    if (desc.compatible) {
                        const bool depth = s.host.depth || s.host.stencil;
                        VkImageLayout wanted =
                            is_image ? VK_IMAGE_LAYOUT_GENERAL
                            : depth && (s.usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0
                                ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                                     : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                        if (!is_image && !depth && s.current_layout == VK_IMAGE_LAYOUT_GENERAL) {
                            wanted = VK_IMAGE_LAYOUT_GENERAL;
                            ++counters.sampled_in_general;
                        }
                        Texture* view_texture = texture.get();
                        bool scratch = false;
                        u32 use_index{};
                        bound = true;
                        if (&s == depth_attachment && !is_image && key.format == s.host.format &&
                            key.aspect == VK_IMAGE_ASPECT_DEPTH_BIT &&
                            wanted == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL &&
                            (plan.read_only_depth || can_read_depth())) {
                            image_depth_relevant = true;
                            image_depth_readable = can_read_depth();
                            plan.read_only_depth = true;
                            use_index = plan.UseImage(texture->storage, wanted, true, false, false,
                                                      false, key.format);
                        } else if (graphics && IsBoundTarget(&s)) {
                            bound = false;
                            image_cacheable = false;
                            {
                                const bool real = TargetOverlapsView(s, key);
                                ++(real ? counters.feedback_overlapping : counters.feedback_disjoint);
                                if (Debug::Get().feedback_log && feedback_logged++ < 40) {
                                    LOG_INFO(Render_Vulkan,
                                             "[nvn] feedback: {}x{}x{} levels {} layers {} format {} samples {}; "
                                             "sampled level {}+{} layer {}+{} type {}; overlap {}",
                                             s.extent.width, s.extent.height, s.extent.depth, s.levels,
                                             s.layers, static_cast<int>(s.host.format),
                                             static_cast<int>(s.samples), key.base_level, key.levels,
                                             key.base_layer, key.layers, static_cast<int>(key.type), real);
                                    for (u32 t = 0; t < color_target_count; ++t) {
                                        if (color_targets[t].texture &&
                                            color_targets[t].texture->storage.get() == &s) {
                                            LOG_INFO(Render_Vulkan,
                                                     "[nvn]   target {}: level {} layer {} set_layers {} nlayers {}",
                                                     t, color_targets[t].ref.texture.level,
                                                     color_targets[t].ref.texture.layer,
                                                     color_targets[t].ref.view.set_layers,
                                                     color_targets[t].ref.view.nlayers);
                                        }
                                    }
                                }
                            }
                            if (is_image || s.samples != VK_SAMPLE_COUNT_1_BIT) {
                                ++counters.feedback_unsupported;
                                host->HostUnsupported(
                                    "Draw", fmt::format("render target {:#x} is also bound as a {} in "
                                                        "the same draw",
                                                        texture->serial,
                                                        is_image ? "storage image"
                                                                 : "multisampled texture"));
                            } else {
                                DrawPlan::FeedbackCopy* entry = nullptr;
                                for (DrawPlan::FeedbackCopy& existing : plan.feedback) {
                                    if (existing.source == texture->storage &&
                                        existing.retype_layers == 0 && !existing.retype_row) {
                                        entry = &existing;
                                        break;
                                    }
                                }
                                if (!entry) {
                                    DrawResources::Scratch* made = resources.GetScratch(
                                        s, static_cast<u32>(plan.feedback.size()));
                                    if (made) {
                                        plan.feedback.push_back({texture->storage, made->storage,
                                                                 made->texture, key.base_level,
                                                                 key.levels, key.base_layer,
                                                                 key.layers});
                                        entry = &plan.feedback.back();
                                    }
                                } else {
                                    const u32 level_end = (std::max)(entry->level + entry->levels,
                                                                     key.base_level + key.levels);
                                    const u32 layer_end = (std::max)(entry->layer + entry->layers,
                                                                     key.base_layer + key.layers);
                                    entry->level = (std::min)(entry->level, key.base_level);
                                    entry->layer = (std::min)(entry->layer, key.base_layer);
                                    entry->levels = level_end - entry->level;
                                    entry->layers = layer_end - entry->layer;
                                }
                                if (entry) {
                                    view_texture = entry->scratch_texture.get();
                                    scratch = true;
                                    bound = true;
                                    wanted = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                                    use_index = plan.UseImage(entry->scratch, wanted);
                                } else {
                                    ++counters.feedback_unsupported;
                                    host->HostUnsupported(
                                        "Draw", "no scratch image for a render target that is also "
                                                "sampled");
                                }
                            }
                        } else {
                            const bool write_only_img =
                                is_image && binding.is_written && !binding.is_read;
                            use_index = plan.UseImage(texture->storage, wanted, !is_image,
                                                      is_image && binding.is_written, write_only_img,
                                                      is_image, key.format);
                        }
                        if (bound) {
                            if (twin) {
                                binding_scaled = true;
                                impl.NoteUse(*game_texture, (*flight_ptr).seq);
                                ++impl.stats.rescale_twin_samples;
                            }
                            info.imageLayout = plan.images[use_index].layout;
                            // (A picture with an eye twin goes through FinishImages, which
                            // gives the right eye its own view.)
                            const bool view_resolved =
                                pass_open && !scratch && !s.host.bc_standin && desc.view &&
                                desc.epoch == s.view_epoch && !(s.eye && impl.vr.active);
                            if (view_resolved) {
                                info.imageView = desc.view;
                                if (!s.scale_owner) {
                                    impl.NoteUse(*texture, plan.flight->seq);
                                }
                            } else {
                                plan.images_resolved = false;
                                image_cacheable = false;
                            }
                            plan.bindings.push_back({static_cast<u32>(scratch_images.size()),
                                                     use_index, view_texture, key,
                                                     DummyViewType(binding.type), is_image,
                                                     scratch, view_resolved});
                        }
                    } else {
                        image_cacheable = false;
                        const bool row = binding.type == Shader::TextureType::Color1D &&
                                         impl.device.IsKhrMaintenance5Supported();
                        if (CanBindAsTypedPlaceholder(s, binding.type, is_image,
                                                      impl.device.IsKhrMaintenance5Supported())) {
                            const bool cube = !row && binding.type != Shader::TextureType::Color3D;
                            const auto target = row    ? DrawResources::RetypeTarget::Row
                                                : cube ? DrawResources::RetypeTarget::Cube
                                                       : DrawResources::RetypeTarget::Volume;
                            u32 prior_sources = 0;
                            for (size_t e = 0; e < plan.feedback.size(); ++e) {
                                const auto& entry_source = plan.feedback[e].source;
                                if (entry_source == texture->storage) {
                                    break;
                                }
                                bool seen = false;
                                for (size_t f = 0; f < e; ++f) {
                                    seen |= plan.feedback[f].source == entry_source;
                                }
                                prior_sources += seen ? 0u : 1u;
                            }
                            DrawResources::Scratch* made = resources.GetRetypedScratch(
                                s, 200u + static_cast<u32>(binding.type) + 64u * prior_sources,
                                target);
                            if (made) {
                                if (placeholder_logged
                                        .insert(texture->serial << 8 ^ static_cast<u64>(binding.type))
                                        .second) {
                                    LOG_INFO(Render_Vulkan,
                                             "[nvn] texture {:#x} ({}x{} 2D, format {:#x}) is "
                                             "sampled as {} by program {:016x} stage {}: bound as "
                                             "{}",
                                             texture->serial, s.extent.width, s.extent.height,
                                             s.desc.format,
                                             row ? "1D" : cube ? "a cube" : "a 3D texture",
                                             ProfStageHash(stage), stage,
                                             row    ? "a 1D texture holding its first row"
                                             : cube ? "a cube with six copies of the source"
                                                    : "a single-slice 3D texture");
                                }
                                const u32 faces = cube ? 6u : 1u;
                                bool have_copy = false;
                                for (const DrawPlan::FeedbackCopy& existing : plan.feedback) {
                                    have_copy |= existing.source == texture->storage &&
                                                 existing.scratch == made->storage;
                                }
                                if (!have_copy) {
                                    plan.feedback.push_back({texture->storage, made->storage,
                                                             made->texture, 0, 1, 0, 1,
                                                             row ? 0u : faces, row});
                                }
                                ViewKey typed_key = key;
                                typed_key.type = row     ? VK_IMAGE_VIEW_TYPE_1D
                                           : !cube ? VK_IMAGE_VIEW_TYPE_3D
                                           : binding.type == Shader::TextureType::ColorCube
                                               ? VK_IMAGE_VIEW_TYPE_CUBE
                                               : VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
                                typed_key.base_level = 0;
                                typed_key.levels = 1;
                                typed_key.base_layer = 0;
                                typed_key.layers = faces;
                                const VkImageLayout typed_layout =
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                                const u32 use_index = plan.UseImage(made->storage, typed_layout);
                                info.imageLayout = typed_layout;
                                plan.images_resolved = false;
                                plan.bindings.push_back({static_cast<u32>(scratch_images.size()),
                                                         use_index, made->texture.get(), typed_key,
                                                         DummyViewType(binding.type), is_image,
                                                         true, false});
                                bound = true;
                            }
                        }
                        if (!bound &&
                            incompatible_logged
                                .insert(u64{static_cast<u32>(texture->desc.format)} << 16 ^
                                        static_cast<u64>(s.type) << 8 ^
                                        static_cast<u64>(binding.type))
                                .second) {
                            LOG_WARNING(Render_Vulkan,
                                        "[nvn] texture {:#x} is {}x{}x{} format {} levels {} layers {} (target "
                                        "{}, format {:#x}, view layers {}+{}, create flags {:#x}); the shader "
                                        "{:016x} samples it as type {}: stage {} handle word {:#x} <- source {} "
                                        "slot {} bank {} offset {:#x}, texture id {} (pool base {})",
                                        texture->serial, s.extent.width, s.extent.height, s.extent.depth,
                                        static_cast<int>(s.host.format), s.levels, s.layers,
                                        texture->desc.target, texture->desc.format,
                                        texture->desc.view.min_layer, texture->desc.view.nlayers,
                                        s.create_flags, ProfStageHash(stage),
                                        static_cast<int>(binding.type), stage, texture_word,
                                        static_cast<int>(texture_ref.source), texture_ref.slot,
                                        texture_ref.bank, texture_ref.byte_offset,
                                        VC::TextureIdOf(texture_word), texture_pool_base);
                        }
                        if (!bound) {
                            host->HostUnsupported(
                                "Draw", fmt::format("a texture of image type {} cannot be bound as {} of "
                                                    "shader type {}",
                                                    static_cast<int>(s.type),
                                                    is_image ? "a storage image" : "a texture",
                                                    static_cast<int>(binding.type)));
                        }
                    }
                }
                if (!bound) {
                    image_cacheable = false;
                    ++counters.descriptors_unsupported;
                    const std::string detail =
                        Debug::Tracing()
                            ? fmt::format("stage{} word={:#x} tex={:x} target={} shader_type={}", stage,
                                          texture_word, texture ? texture->serial : 0,
                                          texture ? texture->desc.target : -1,
                                          static_cast<int>(binding.type))
                            : std::string{};
                    if (!texture) {
                        static Common::BootCounter missing[2];
                        const u32 id = VC::TextureIdOf(texture_word);
                        if (missing[id != 0].Count() < 12 && missing[id != 0].Next() < 12) {
                            LOG_INFO(Render_Vulkan,
                                     "[nvn] missing texture id {} word {:#x} pool base {} entries {} "
                                     "program {:016x} stage {} source {} slot {} offset {}",
                                     id, texture_word, texture_pool_base,
                                     submission ? submission->texture_pool_snapshot.size() : 0,
                                     ProfStageHash(stage), stage, static_cast<int>(texture_ref.source),
                                     texture_ref.slot, texture_ref.byte_offset);
                        }
                        NoteFallback(graphics, DescReason::TextureNoHandle, detail);
                    } else if (!texture->storage || texture->storage->image_failed) {
                        NoteFallback(graphics, DescReason::TextureNoStorage, detail);
                    } else {
                        NoteFallback(graphics, DescReason::TextureIncompatible, detail);
                    }
                    info.imageView = resources.DummyView(DummyViewType(binding.type));
                    info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    if (is_image) {
                        info.imageView = VK_NULL_HANDLE;
                    }
                }
                u64 noted_sampler = 0;
                if (!is_image) {
                    const u32 sampler_id = ((sampler_ref.source != VC::HandleSource::None
                                                 ? (texture_word | sampler_word)
                                                 : texture_word)) >> 20;
                    const u64 serial = SamplerSerialOfId(sampler_id);
                    noted_sampler = serial;
                    info.sampler = serial != 0 ? SamplerOf(sampler_id, serial, view_anisotropy)
                                               : fallback_sampler;
                } else {
                    info.sampler = VK_NULL_HANDLE;
                }
                if (diag_bindings && !plan.bindings.empty() &&
                    plan.bindings.back().index == scratch_images.size()) {
                    plan.diagnostics.push_back({plan.bindings.size() - 1, game_texture, stage,
                                                texture_ref.slot, noted_sampler,
                                                VC::TextureIdOf(texture_word)});
                }
                VkDescriptorImageInfo& appended = scratch_images.emplace_back();
                appended.sampler = info.sampler;
                appended.imageView = info.imageView;
                appended.imageLayout = info.imageLayout;
            }
            counters.table_entries_empty += empty_entries;
            (void)dummy_2d;
            if (binding_scaled) {
                if (is_image) {
                    plan.rescale_words.SetImage(image_index);
                } else {
                    plan.rescale_words.SetTexture(texture_index);
                }
            }
            ++(is_image ? image_index : texture_index);
            break;
        }
        case VC::DescriptorKind::UniformTexelBuffer: {
            image_cacheable = false;
            bool usable = true;
            uniform_texel_reads.clear();
            for (u32 i = 0; i < count; ++i) {
                VC::HandleRef texture_ref = binding.texture;
                texture_ref.slot += i;
                texture_ref.byte_offset += i * VC::HandleStride;
                const VC::HandleRef sampler_ref = VC::HandleElement(binding.sampler, i);
                const u32 texture_word =
                    IsUniformHandlePair(binding.texture, binding.sampler)
                        ? ReadUniformHandlePair(stage, VC::HandleElement(binding.texture, i),
                                                sampler_ref, VC::HandleWordKind::Texture)
                              .value_or(0)
                        : ReadBindingHandleWord(layout, binding, texture_ref,
                                                VC::HandleWordKind::Texture, i)
                              .value_or(0);
                const std::shared_ptr<Texture>& texture =
                    TextureOfId(VC::TextureIdOf(texture_word));
                const bool is_buffer =
                    texture && IsTextureBuffer(*texture) &&
                    !(IsUniformHandlePair(binding.texture, binding.sampler) &&
                      VideoCore::Surface::IsPixelFormatInteger(texture->host.pixel_format));
                if (!is_buffer) {
                    note(DescReason::TexelBuffer);
                }
                VkBufferView view = VK_NULL_HANDLE;
                if (is_buffer && !gpu_write_ranges.empty() && TexelBufferGpuWritten(*texture)) {
                    BufferRef ref;
                    u64 bytes = 0;
                    u64 guest = 0;
                    view = PoolTexelBufferView(texture.get(), ref, bytes, guest,
                                               VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT, &plan);
                    if (view == VK_NULL_HANDLE) {
                        ++counters.descriptors_unsupported;
                        host->HostUnsupported(
                            "Draw", "a texture buffer the GPU wrote could not be viewed in its pool");
                        return false;
                    }
                    if (InlineUpdateOverlaps(ref, guest, bytes)) {
                        plan.flush_inline = true;
                    }
                    uniform_texel_reads.push_back({ref, bytes});
                }
                if (view == VK_NULL_HANDLE) {
                    view = TexelBufferView(is_buffer ? texture.get() : nullptr);
                }
                usable &= view != VK_NULL_HANDLE;
                scratch_views.push_back(view);
            }
            if (!usable) {
                ++counters.descriptors_unsupported;
                host->HostFailed("Draw", "no arena space for a texture buffer");
                scratch_template_ok = false;
                continue;
            }
            for (const auto& [ref, bytes] : uniform_texel_reads) {
                if (!shadows.empty()) {
                    FlushShadowsOverlapping(*ref.pool, ref.pool_offset, bytes);
                }
                plan.UseRange(ref.pool, ref.pool_offset, bytes, false, DrawPlan::RangeUse::NO_INFO,
                              false, false, ref.direct_imported);
            }
            break;
        }
        case VC::DescriptorKind::StorageTexelBuffer: {
            image_cacheable = false;
            bool usable = true;
            storage_texel_writes.clear();
            storage_texel_written.clear();
            for (u32 i = 0; i < count; ++i) {
                const VC::HandleRef texture_ref = VC::HandleElement(binding.texture, i);
                const u32 texture_word =
                    ReadBindingHandleWord(layout, binding, texture_ref, VC::HandleWordKind::Image,
                                          i)
                        .value_or(0);
                const std::shared_ptr<Texture>& texture =
                    TextureOfId(VC::TextureIdOf(texture_word));
                const bool is_buffer = texture && IsTextureBuffer(*texture);
                BufferRef ref;
                u64 bytes = 0;
                u64 guest = 0;
                const VkBufferView view =
                    is_buffer
                        ? PoolTexelBufferView(
                              texture.get(), ref, bytes, guest,
                              binding.is_atomic_target
                                  ? VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT |
                                        VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_ATOMIC_BIT
                                  : VK_FORMAT_FEATURE_STORAGE_TEXEL_BUFFER_BIT)
                        : EmptyStorageTexelView(EmptyStorageTexelFormat(impl.device, binding));
                if (!is_buffer || view == VK_NULL_HANDLE) {
                    note(DescReason::TexelBuffer);
                } else {
                    if (InlineUpdateOverlaps(ref, guest, bytes)) {
                        plan.flush_inline = true;
                    }
                    storage_texel_writes.push_back({ref, bytes});
                    storage_texel_written.emplace_back(ref.pool->address + ref.pool_offset, bytes);
                    storage_texel_written.emplace_back(guest, bytes);
                }
                usable &= view != VK_NULL_HANDLE;
                scratch_views.push_back(view);
            }
            if (!usable) {
                ++counters.descriptors_unsupported;
                host->HostUnsupported("Draw", "a storage texel buffer could not be viewed in its pool");
                return false;
            }
            for (const auto& [ref, bytes] : storage_texel_writes) {
                if (!shadows.empty()) {
                    FlushShadowsOverlapping(*ref.pool, ref.pool_offset, bytes);
                }
                plan.UseRange(ref.pool, ref.pool_offset, bytes, true, DrawPlan::RangeUse::NO_INFO,
                              false, false, ref.direct_imported);
            }
            plan.gpu_written.insert(plan.gpu_written.end(), storage_texel_written.begin(),
                                    storage_texel_written.end());
            break;
        }
        default:
            image_cacheable = false;
            ++counters.descriptors_unsupported;
            note(DescReason::TexelBuffer);
            host->HostUnsupported("Draw", "unknown descriptor kind");
            scratch_template_ok = false;
            continue;
        }
    }
    if (images_read && image_set == nullptr && plan.images_resolved && plan.feedback.empty()) {
        image_sets.Keep(image_words, image_set_hash, CurrentImageSetStamp(), plan, scratch_images,
                        texture_at, sampler_at,
                        [&](const Storage* storage) { return IsBoundTarget(storage); });
    }
    if (image_cache_hit) {
        ++dbg_img_hit;
        const ImageSectionCache& c = image_cache;
        plan.images = c.uses;
        plan.image_heads = c.image_heads;
        plan.bindings = c.bindings;
        scratch_images = c.images;
        plan.image_writes = c.image_writes;
        if (c.read_only_depth) {
            plan.read_only_depth = true;
        }
        // The flight is the one that built the entry, so it already retains every storage and
        // every texture already carries this sequence number.
    } else if (image_cacheable && plan.images_resolved && plan.feedback.empty() &&
               !plan.image_writes && eye_image_overrides.empty()) {
        ImageSectionCache& c = image_cache;
        c.valid = true;
        c.pipe = &pipe;
        c.combined = combined_gen;
        c.handle = handle_gen;
        c.tex_epoch = impl.texture_change_epoch;
        c.snapshot =
            submission != nullptr ? submission->texture_pool_snapshot.Identity() : nullptr;
        c.vr_active = impl.vr.active;
        c.pass_serial = pass_serial;
        c.flight = plan.flight;
        c.flight_seq = plan.flight->seq;
        c.image_writes = plan.image_writes;
        c.read_only_depth = plan.read_only_depth;
        c.depth_relevant = image_depth_relevant;
        c.depth_readable = image_depth_readable;
        c.uses = plan.images;
        c.image_heads = plan.image_heads;
        c.bindings = plan.bindings;
        c.images = scratch_images;
        c.storages.clear();
        for (const DrawPlan::ImageUse& use : plan.images) {
            bool seen = false;
            for (const ImageSectionCache::StorageCheck& check : c.storages) {
                if (check.storage == use.storage) {
                    seen = true;
                    break;
                }
            }
            if (seen) {
                continue;
            }
            Storage* const s = use.storage;
            c.storages.push_back({.storage = s,
                                  .view_epoch = s->view_epoch,
                                  .image_gen = s->image_gen,
                                  .layout = s->current_layout,
                                  .format = s->host.format,
                                  .storage_view = s->host.storage_view,
                                  .usage = s->usage,
                                  .storage_alias = s->host.storage_alias,
                                  .bc_standin = s->host.bc_standin,
                                  .pending_unrestricted = s->pending_unrestricted_formats,
                                  .eye_active = static_cast<bool>(s->eye) && impl.vr.active,
                                  .depth = s->host.depth,
                                  .stencil = s->host.stencil});
        }
        ++dbg_img_build;
    } else if (image_cache_allowed) {
        image_cache.Invalidate();
    }
    scratch_template_ok &= !layout.bindings.empty();
    if (scratch_template_ok) {
        scratch_template_ok = pipe.shared_layout->descriptor_scratch.counts ==
                              std::array{scratch_buffers.size(), scratch_images.size(),
                                         scratch_views.size()};
    }
    if (scratch_template_ok && scratch_views.empty() && !VideoCommon::PathDiff::Enabled()) {
        return true;
    }

    scratch_writes.reserve(layout.bindings.size());
    size_t buffer = 0;
    size_t image = 0;
    size_t view = 0;
    for (const auto& binding : layout.bindings) {
        const size_t count = binding.count;
        if (count == 0) {
            continue;
        }
        VkWriteDescriptorSet write{
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstBinding = binding.binding,
            .descriptorCount = binding.count,
            .descriptorType = static_cast<VkDescriptorType>(binding.kind),
        };
        switch (binding.kind) {
        case VC::DescriptorKind::UniformBuffer:
        case VC::DescriptorKind::StorageBuffer:
            write.pBufferInfo = &scratch_buffers[buffer];
            buffer += count;
            break;
        case VC::DescriptorKind::CombinedImageSampler:
        case VC::DescriptorKind::StorageImage:
            write.pImageInfo = &scratch_images[image];
            image += count;
            break;
        case VC::DescriptorKind::UniformTexelBuffer:
        case VC::DescriptorKind::StorageTexelBuffer:
            write.pTexelBufferView = &scratch_views[view];
            view += count;
            if (std::ranges::any_of(std::span{write.pTexelBufferView, count},
                                    [](VkBufferView v) { return v == VK_NULL_HANDLE; })) {
                continue;
            }
            break;
        default:
            continue;
        }
        scratch_writes.push_back(write);
    }
    return true;
}

VkBufferView DrawContext::PoolTexelBufferView(const Texture* texture, BufferRef& ref, u64& bytes,
                                              u64& guest, VkFormatFeatureFlags feature,
                                              DrawPlan* copy_plan) {
    InFlight& flight = host->HostFlight();
    if (storage_texel_views_seq != flight.seq) {
        storage_texel_views.clear();
        storage_texel_views_seq = flight.seq;
    }
    const VC::TextureDesc& desc = texture->desc;
    bytes = u64{desc.width} * VideoCore::Surface::BytesPerBlock(texture->host.pixel_format);
    const auto it = impl.pools.find(desc.pool_serial);
    if (it == impl.pools.end() || bytes == 0 || desc.pool_offset >= it->second->size ||
        bytes > it->second->size - desc.pool_offset) {
        return VK_NULL_HANDLE;
    }
    guest = it->second->address + desc.pool_offset;
    if (!ResolveBuffer(guest, bytes, true, ref, ShadowPolicy::Defer) || !ref.buffer ||
        ref.pool == nullptr) {
        return VK_NULL_HANDLE;
    }
    const VkFormat format = texture->host.format;
    if (!impl.device.IsFormatSupported(format, feature, FormatType::Buffer)) {
        return VK_NULL_HANDLE;
    }
    const VkDeviceSize alignment =
        (std::max<VkDeviceSize>)(impl.device.GetMinTexelBufferOffsetAlignment(), 1);
    if (ref.offset % alignment != 0) {
        if (copy_plan == nullptr || alignment > 256) {
            return VK_NULL_HANDLE;
        }
        const BufferRef copy = AllocArena(bytes, 256, nullptr);
        if (!copy.buffer) {
            return VK_NULL_HANDLE;
        }
        copy_plan->uniform_copies.push_back(
            {ref.buffer, ref.offset, copy.buffer, copy.offset, bytes});
        auto view = std::make_shared<vk::BufferView>(impl.device.GetLogical().CreateBufferView({
            .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .buffer = copy.buffer,
            .format = format,
            .offset = copy.offset,
            .range = bytes,
        }));
        const VkBufferView handle = **view;
        flight.keepalive.push_back(std::move(view));
        return handle;
    }
    for (const StorageTexelView& entry : storage_texel_views) {
        if (entry.address == guest && entry.size == bytes && entry.format == format &&
            entry.buffer == ref.buffer && entry.offset == ref.offset) {
            return entry.view;
        }
    }
    auto view = std::make_shared<vk::BufferView>(impl.device.GetLogical().CreateBufferView({
        .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .buffer = ref.buffer,
        .format = format,
        .offset = ref.offset,
        .range = bytes,
    }));
    const VkBufferView handle = **view;
    flight.keepalive.push_back(std::move(view));
    storage_texel_views.push_back({guest, bytes, format, ref.buffer, ref.offset, handle});
    return handle;
}

bool DrawContext::TexelBufferGpuWritten(const Texture& texture) const {
    const VC::TextureDesc& desc = texture.desc;
    const u64 bytes = u64{desc.width} * VideoCore::Surface::BytesPerBlock(texture.host.pixel_format);
    const auto it = impl.pools.find(desc.pool_serial);
    if (it == impl.pools.end() || bytes == 0 || desc.pool_offset >= it->second->size ||
        bytes > it->second->size - desc.pool_offset) {
        return false;
    }
    const u64 guest = it->second->address + desc.pool_offset;
    Pool* pool = nullptr;
    u64 offset = 0;
    if (impl.ResolveBuffer(guest, bytes, pool, offset) && pool != nullptr) {
        return GpuWritten(pool->address + offset, bytes);
    }
    return GpuWritten(guest, bytes) || GpuWrittenRuns(texture, guest, bytes);
}

bool DrawContext::GpuWrittenRuns(const Texture& texture, u64 guest, u64 bytes) const {
    const auto pool = impl.pools.find(texture.desc.pool_serial);
    if (pool == impl.pools.end() || !pool->second->IsVirtual()) {
        return false;
    }
    constexpr u64 PAGE = 4096;
    for (u64 offset = 0; offset < bytes;) {
        const u64 address = guest + offset;
        const u64 length = (std::min)(PAGE - address % PAGE, bytes - offset);
        Pool* run = nullptr;
        u64 run_offset = 0;
        if (impl.ResolveBuffer(address, length, run, run_offset) && run != nullptr &&
            GpuWritten(run->address + run_offset, length)) {
            return true;
        }
        offset += length;
    }
    return false;
}

bool DrawContext::InlineUpdateOverlaps(const BufferRef& ref, u64 guest, u64 bytes) const {
    for (const InlineUpdate& update : inline_updates) {
        if (update.address < guest + bytes && guest < update.address + update.size) {
            return true;
        }
        Pool* pool = nullptr;
        u64 offset = 0;
        if (impl.ResolveBuffer(update.address, update.size, pool, offset) && pool == ref.pool &&
            offset < ref.pool_offset + bytes && ref.pool_offset < offset + update.size) {
            return true;
        }
    }
    return false;
}

bool DrawContext::GpuWritten(u64 begin, u64 bytes) const {
    auto it = gpu_write_ranges.lower_bound(begin + bytes);
    if (it == gpu_write_ranges.begin()) {
        return false;
    }
    --it;
    return it->second > begin;
}

void DrawContext::NoteGpuWrite(u64 guest, u64 bytes) {
    u64 begin = guest;
    u64 end = guest + bytes;
    if (WordBlock::Fits(begin, end) && written_words.TestAndSet(begin, end)) {
        return;
    }
    auto& recent = recent_gpu_writes[((guest >> 4) ^ (guest >> 14)) % RECENT_GPU_WRITES];
    if (recent.first <= begin && end <= recent.second) {
        return;
    }
    recent = {begin, end};
    auto it = gpu_write_ranges.upper_bound(begin);
    if (it != gpu_write_ranges.begin()) {
        const auto previous = std::prev(it);
        if (previous->second >= end) {
            return;
        }
        if (previous->second >= begin) {
            it = previous;
        }
    }
    while (it != gpu_write_ranges.end() && it->first <= end) {
        begin = (std::min)(begin, it->first);
        end = (std::max)(end, it->second);
        it = gpu_write_ranges.erase(it);
    }
    gpu_write_ranges.emplace(begin, end);
}

void DrawContext::ForgetGpuWrites(u64 guest, u64 bytes) {
    if (gpu_write_ranges.empty() || bytes == 0) {
        return;
    }
    recent_gpu_writes.fill({});
    written_words.Clear();
    const u64 end = guest + bytes;
    auto it = gpu_write_ranges.upper_bound(guest);
    if (it != gpu_write_ranges.begin()) {
        const auto previous = std::prev(it);
        if (previous->second > guest) {
            it = previous;
        }
    }
    while (it != gpu_write_ranges.end() && it->first < end) {
        const u64 begin = it->first;
        const u64 finish = it->second;
        it = gpu_write_ranges.erase(it);
        if (begin < guest) {
            gpu_write_ranges.emplace(begin, guest);
        }
        if (finish > end) {
            it = gpu_write_ranges.emplace(end, finish).first;
            ++it;
        }
    }
}

VkBufferView DrawContext::TexelBufferView(const Texture* texture) {
    InFlight& flight = (*flight_ptr);
    if (texel_views_seq != flight.seq) {
        texel_views.clear();
        texel_views_seq = flight.seq;
    }
    u64 address = 0;
    u64 size = 256;
    VkFormat format = VK_FORMAT_R32G32B32A32_SFLOAT;
    const u8* source = nullptr;
    Common::ScratchBuffer<u8> split_bytes;
    const auto find_view = [&](u64 at, u64 length) -> VkBufferView {
        for (const TexelView& entry : texel_views) {
            if (entry.address == at && entry.size == length && entry.format == format) {
                return entry.view;
            }
        }
        return VK_NULL_HANDLE;
    };
    if (texture != nullptr) {
        const VC::TextureDesc& desc = texture->desc;
        const u64 bytes =
            u64{desc.width} * VideoCore::Surface::BytesPerBlock(texture->host.pixel_format);
        format = texture->host.format;
        if (const auto it = impl.pools.find(desc.pool_serial); it != impl.pools.end() && bytes != 0) {
            const u64 guest = it->second->address + desc.pool_offset;
            source = impl.GuestPointer(guest, bytes);
            if (source == nullptr) {
                if (const VkBufferView view = find_view(guest, bytes); view != VK_NULL_HANDLE) {
                    return view;
                }
                source = impl.GuestBytes(*it->second, desc.pool_offset, bytes, split_bytes);
            }
            if (source != nullptr) {
                address = guest;
                size = bytes;
            }
        }
        if (source == nullptr) {
            NoteFallback(true, DescReason::TexelBuffer);
        }
    }
    if (const VkBufferView view = find_view(address, size); view != VK_NULL_HANDLE) {
        return view;
    }
    u8* pointer = nullptr;
    const BufferRef copy = AllocArena(size, 256, &pointer);
    if (!copy.buffer) {
        return VK_NULL_HANDLE;
    }
    if (source != nullptr) {
        std::memcpy(pointer, source, size);
    } else {
        std::memset(pointer, 0, size);
    }
    auto view = std::make_shared<vk::BufferView>(impl.device.GetLogical().CreateBufferView({
        .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .buffer = copy.buffer,
        .format = format,
        .offset = copy.offset,
        .range = size,
    }));
    const VkBufferView handle = **view;
    flight.keepalive.push_back(std::move(view));
    texel_views.push_back({address, size, format, handle});
    return handle;
}

VkBufferView DrawContext::EmptyStorageTexelView(VkFormat format) {
    u8* pointer = nullptr;
    const BufferRef empty = AllocArena(EMPTY_TEXEL_VIEW_BYTES, 256, &pointer);
    if (!empty.buffer) {
        return VK_NULL_HANDLE;
    }
    std::memset(pointer, 0, EMPTY_TEXEL_VIEW_BYTES);
    auto view = std::make_shared<vk::BufferView>(impl.device.GetLogical().CreateBufferView({
        .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .buffer = empty.buffer,
        .format = format,
        .offset = empty.offset,
        .range = EMPTY_TEXEL_VIEW_BYTES,
    }));
    const VkBufferView handle = **view;
    host->HostFlight().keepalive.push_back(std::move(view));
    return handle;
}

bool DrawContext::IsBoundTarget(const Storage* storage) const {
    for (u32 i = 0; i < color_target_count; ++i) {
        if (color_targets[i].texture && color_targets[i].texture->storage.get() == storage) {
            return true;
        }
    }
    return depth_target.texture && depth_target.texture->storage.get() == storage;
}

bool DrawContext::TargetOverlapsView(const Storage& storage, const ViewKey& key) const {
    const auto overlaps = [&](const TargetBinding& target) {
        if (!target.texture || target.texture->storage.get() != &storage) {
            return false;
        }
        const u32 level = target.ref.texture.level;
        const u32 layer = target.ref.texture.layer;
        const u32 total = storage.type == VK_IMAGE_TYPE_3D
                              ? (std::max)(storage.extent.depth >> level, 1u)
                              : storage.layers;
        const u32 count = RenderTargetLayerCount(target.ref.view.set_layers != 0,
                                                 target.ref.view.nlayers, layer, total);
        const bool levels_overlap = level >= key.base_level && level < key.base_level + key.levels;
        const bool layers_overlap = layer < key.base_layer + key.layers && key.base_layer < layer + count;
        return levels_overlap && layers_overlap;
    };
    for (u32 i = 0; i < color_target_count; ++i) {
        if (overlaps(color_targets[i])) {
            return true;
        }
    }
    return overlaps(depth_target);
}

void DrawContext::RecordFeedbackCopies(DrawPlan& plan) {
    GpuProf::Flight* const prof = plan.feedback.empty() ? nullptr : ProfFlight();
    const GpuProf::Scope prof_scope{
        prof, prof ? host->HostCmd() : vk::CommandBuffer{},
        prof ? GpuProf::Tag{.kind = GpuProf::Kind::Copy,
                            .count = static_cast<u32>(plan.feedback.size()),
                            .hash_a = GpuProf::SUB_FEEDBACK,
                            .format = static_cast<s32>(plan.feedback.front().source->host.format),
                            .width = plan.feedback.front().source->extent.width,
                            .height = plan.feedback.front().source->extent.height}
             : GpuProf::Tag{}};
    for (const DrawPlan::FeedbackCopy& copy : plan.feedback) {
        Storage& source = *copy.source;
        Storage& scratch = *copy.scratch;
        host->HostNoteTouched(copy.source);
        host->HostNoteTouched(copy.scratch);
        if (host->HostNeedsCommands(source, false)) {
            host->HostEnsureContents(source, false);
        }
        if (!source.image || !scratch.image) {
            continue;
        }
        // Stereo rendering: the right eye samples a copy of its own version of the target (the
        // twins follow the layouts of their owners below).
        const bool eye_copy = impl.vr.active && copy.retype_layers == 0 && !copy.retype_row &&
                              source.eye_valid && source.eye && source.eye->image &&
                              host->HostEyePrepareTarget(scratch);
        if (impl.vr.trace) [[unlikely]] {
            LOG_INFO(Render_Vulkan,
                     "[nvn] vr trace:   feedback copy {}x{} f{:#x} src={:#x} scratch={:#x} "
                     "src_eye_valid={} twin={} eye_copy={} pass_open={} eye_pass_open={} levels "
                     "{}+{} layers {}+{} retype {}/{}",
                     source.extent.width, source.extent.height, source.desc.format,
                     std::bit_cast<u64>(*source.image), std::bit_cast<u64>(*scratch.image),
                     source.eye_valid, source.eye && source.eye->image, eye_copy, pass_open,
                     eye_pass_open, copy.level, copy.levels, copy.layer, copy.layers,
                     copy.retype_layers, copy.retype_row);
        }
        {
            const std::array<std::pair<Storage*, VkImageLayout>, 2> layouts{{
                {&source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
                {&scratch, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL},
            }};
            host->HostTransitionMany(layouts);
        }
        host->HostFlushBarrier();
        if (copy.retype_layers != 0 || copy.retype_row) {
            const u32 layers = copy.retype_row ? 1u : copy.retype_layers;
            std::array<VkImageCopy, 6> regions;
            for (u32 face = 0; face < layers; ++face) {
                regions[face] = {
                    .srcSubresource = {.aspectMask = source.aspect, .layerCount = 1},
                    .dstSubresource = {.aspectMask = scratch.aspect,
                                       .baseArrayLayer = face, .layerCount = 1},
                    .extent = {source.extent.width, copy.retype_row ? 1u : source.extent.height, 1},
                };
            }
            host->HostCmd().CopyImage(*source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      *scratch.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                      {regions.data(), layers});
            host->HostMarkTransferWritten();
            if (DrawResources::Scratch* record = resources.FindScratch(scratch)) {
                record->copied.Record(copy.source, this, render_target_epoch.value, {0, 1, 0, 1},
                                      source.sparse ? 0 : source.content_gen);
            }
            ++counters.placeholder_copies;
            continue;
        }
        const bool is_3d = source.type == VK_IMAGE_TYPE_3D;
        for (u32 level = copy.level; level < copy.level + copy.levels; ++level) {
            const VkImageSubresourceLayers subresource{
                .aspectMask = source.aspect,
                .mipLevel = level,
                .baseArrayLayer = is_3d ? 0u : copy.layer,
                .layerCount = is_3d ? 1u : copy.layers,
            };
            const VkImageCopy region{
                .srcSubresource = subresource,
                .srcOffset = {0, 0, 0},
                .dstSubresource = subresource,
                .dstOffset = {0, 0, 0},
                .extent = {(std::max)(source.extent.width >> level, 1u),
                           (std::max)(source.extent.height >> level, 1u),
                           is_3d ? (std::max)(source.extent.depth >> level, 1u) : 1u},
            };
            host->HostCmd().CopyImage(*source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                      *scratch.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, region);
            if (eye_copy) {
                const bool from_left = (VideoCommon::VR::nvn_stereo.debug.load(
                                            std::memory_order_relaxed) & 256) != 0;
                host->HostCmd().CopyImage(from_left ? *source.image : *source.eye->image,
                                          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                          *scratch.eye->image,
                                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, region);
            }
        }
        // (After the layout change above, which notes a write of the scratch alone.)
        scratch.eye_valid = eye_copy;
        if (eye_copy) {
            VideoCommon::VR::nvn_stereo.eye_copies.fetch_add(1, std::memory_order_relaxed);
        }
        host->HostMarkTransferWritten();
        if (DrawResources::Scratch* record = resources.FindScratch(scratch)) {
            record->copied.Record(copy.source, this, render_target_epoch.value,
                                  {copy.level, copy.levels, copy.layer, copy.layers},
                                  source.sparse ? 0 : source.content_gen);
        }
        ++counters.feedback_copies;
        ++((source.host.depth || source.host.stencil) ? counters.feedback_depth
                                                      : counters.feedback_color);
        if (source.feedback_epoch == render_target_epoch.value) {
            ++counters.feedback_repeat;
        }
        source.feedback_epoch = render_target_epoch.value;
    }
}

void DrawContext::PruneUnchangedFeedback(DrawPlan& plan) {
    std::erase_if(plan.feedback, [&](const DrawPlan::FeedbackCopy& copy) {
        const DrawResources::Scratch* record = resources.FindScratch(*copy.scratch);
        const SubresourceSpan wanted =
            copy.retype_layers != 0 || copy.retype_row
                ? SubresourceSpan{0, 1, 0, 1}
                : SubresourceSpan{copy.level, copy.levels, copy.layer, copy.layers};
        const bool eye_missing = impl.vr.active && copy.retype_layers == 0 && !copy.retype_row &&
                                 copy.source->eye_valid && !copy.scratch->eye_valid;
        if (!record || eye_missing ||
            copy.scratch->current_layout == VK_IMAGE_LAYOUT_UNDEFINED ||
            IsBoundTarget(copy.source.get()) ||
            !record->copied.HoldsContents(copy.source, this, copy.source->content_gen, wanted) ||
            host->HostNeedsCommands(*copy.source, false)) {
            return false;
        }
        host->HostNoteTouched(copy.source);
        host->HostNoteTouched(copy.scratch);
        ++counters.feedback_skipped;
        return true;
    });
}

void DrawContext::PruneFreshFeedback(DrawPlan& plan) {
    std::erase_if(plan.feedback, [&](const DrawPlan::FeedbackCopy& copy) {
        const DrawResources::Scratch* record = resources.FindScratch(*copy.scratch);
        if (!record ||
            !record->copied.Serves(copy.source, this, render_target_epoch.value,
                                   {copy.level, copy.levels, copy.layer, copy.layers})) {
            return false;
        }
        if (host->HostNeedsCommands(*copy.source, false)) {
            return false;
        }
        if (impl.vr.trace) [[unlikely]] {
            LOG_INFO(Render_Vulkan,
                     "[nvn] vr trace:   feedback copy pruned {}x{} f{:#x} src={:#x} "
                     "src_eye_valid={} scratch_eye_valid={} pass_open={} eye_pass_open={}",
                     copy.source->extent.width, copy.source->extent.height,
                     copy.source->desc.format, std::bit_cast<u64>(*copy.source->image),
                     copy.source->eye_valid, copy.scratch->eye_valid, pass_open, eye_pass_open);
        }
        ++counters.feedback_skipped;
        return true;
    });
}

bool DrawContext::WritesOrderedPassReads(const DrawPlan& plan) {
    if (!pass_reads.AnyOrdered()) {
        return false;
    }
    if (plan.raw_global_writes) {
        return true;
    }
    if (plan.buffer_writes &&
        std::ranges::any_of(plan.WriteSpan(), [&](const DrawPlan::RangeUse& use) {
            return use.write &&
                   pass_reads.WriteConflicts(use.pool, use.offset, use.offset + use.size);
        })) {
        return true;
    }
    return plan.image_writes &&
           std::ranges::any_of(plan.images, [&](const DrawPlan::ImageUse& use) {
               return use.write &&
                      pass_reads.WriteConflicts(use.storage, 0, PassReadTracker::WHOLE);
           });
}

void DrawContext::NotePassReads(const DrawPlan& plan, size_t first_range) {
    if (plan.raw_global) {
        pass_reads.NoteUnknownRead();
        return;
    }
    if (pass_reads.CoversAllReads()) {
        return;
    }
    for (const DrawPlan::RangeUse& use : std::span{plan.ranges}.subspan(first_range)) {
        pass_reads.NoteRead(use.pool, use.offset, use.offset + use.size);
    }
    if (plan.tracked_images) {
        for (const DrawPlan::ImageUse& use : plan.images) {
            if (use.ReadNeedsTracking()) {
                pass_reads.NoteRead(use.storage, 0, PassReadTracker::WHOLE);
            }
        }
    }
}

DrawContext::DescriptorStamp DrawContext::CurrentDescriptorStamp(
    const GraphicsPipeline& active) const {
    return {
        .pipeline = &active,
        .submission_seq = submission->seq,
        .flight_seq = host->HostFlight().seq,
        .uniform_gen = graphics_uniform_gen,
        .storage_gen = storage_gen,
        .handle_gen = handle_gen,
        .push_gen = push_gen[0],
        .texture_pool_base = texture_pool_base,
        .sampler_pool_base = sampler_pool_base,
        .alpha_ref_bits = fixed.alpha_ref_bits,
        .textures = impl.texture_change_epoch,
        .samplers = resources.samplers_epoch,
        .pool_gen = impl.pool_generation.load(std::memory_order_acquire),
        .mapping_gen = impl.mkw_mapping_generation,
        .alias_gen = impl.ro_alias_generation,
        .snapshot_epoch = usnap.Epoch(),
        .snapshot_ranges = usnap.LiveRanges(),
        .shadow_revision = shadow_revision,
        .inline_updates = inline_updates.size(),
    };
}

u64 DrawContext::ViewEpochsOf(const DrawPlan& plan) {
    u64 epochs = plan.bindings.size();
    for (const DrawPlan::ImageBinding& binding : plan.bindings) {
        epochs = (epochs ^ binding.texture->storage->view_epoch) * 0x9E3779B97F4A7C15ull;
    }
    return epochs;
}

bool DrawContext::MayRepeatDescriptors(const GraphicsPipeline& active) const {
    const VC::DescriptorLayout& layout = active.descriptors;
    const Debug::Config& debug = Debug::Get();
    return pass_open && submission != nullptr && !pass_read_only_depth && !active.mesh &&
           !layout.uses_raw_global_memory && !layout.uses_bindless_table && impl.state_cache &&
           !costsplit && cs_mode == CostSplit::Mode::Count && !diag_bindings &&
           !impl.debug_capture && !debug.no_state_elide && !Debug::Tracing() &&
           !VideoCommon::PathDiff::Enabled() && !impl.RescaleFactor().Active();
}

void DrawContext::KeepDescriptors(const GraphicsPipeline& active, const DrawPlan& plan,
                                  size_t descriptor_ranges) {
    descriptors_kept = MayRepeatDescriptors(active) && scratch_template_ok &&
                       scratch_views.empty() && !plan.read_only_depth && !plan.buffer_writes &&
                       !plan.image_writes && !plan.flush_inline && plan.feedback.empty() &&
                       plan.uniform_copies.empty() && plan.gpu_written.empty() &&
                       bound_state.HoldsTemplateDescriptors(active.layout,
                                                            active.descriptors.UsesPushConstants());
    if (descriptors_kept) {
        kept_descriptors = CurrentDescriptorStamp(active);
        kept_view_epochs = ViewEpochsOf(plan);
        kept_ranges = descriptor_ranges;
    }
}

bool DrawContext::RepeatsDescriptors(const GraphicsPipeline& active, const DrawPlan& plan) {
    if (!descriptors_kept || !extra_uses.empty() || !MayRepeatDescriptors(active) ||
        !bound_state.HoldsTemplateDescriptors(active.layout, active.descriptors.UsesPushConstants()) ||
        kept_descriptors != CurrentDescriptorStamp(active) ||
        kept_view_epochs != ViewEpochsOf(plan) ||
        (host->HostReportsPending() && host->HostOrderedReportsPending())) {
        return false;
    }
    return std::ranges::all_of(
        std::span{plan.ranges}.first(kept_ranges), [&](const DrawPlan::RangeUse& use) {
            Pool& pool = *use.pool;
            if (pool.pending.load(std::memory_order_acquire) || pool.upload_pending ||
                (pool.backing == Pool::Backing::Mirror && !use.direct_imported)) {
                return false;
            }
            const PoolMirror* const mirror = pool.vram_mirror.get();
            return !use.redirected || mirror == nullptr ||
                   scratch_buffers[use.info_index].buffer != *mirror->buffer ||
                   impl.MirrorCurrent(pool, use.offset, use.size);
        });
}

u64 DrawContext::ImageCheckState(const Storage& s) const {
    const bool indexed = s.pool_index != nullptr && s.pool_index_epoch == impl.storage_index_epoch;
    u64 state = ImageCheckRepeats::Mix(
        s.view_epoch, u64{s.contents_valid} | u64{s.force_upload} << 1 |
                          u64{s.pending_unrestricted_formats} << 2 | u64{s.sparse != nullptr} << 3 |
                          u64{s.scale_owner != nullptr} << 4 | u64{bool(s.image)} << 5 |
                          u64{indexed} << 6 | static_cast<u64>(s.scale_state) << 8 |
                          static_cast<u64>(s.current_layout) << 32);
    for (const u64 value :
         {s.last_used_seq, s.checked_seq, s.linear_writeback_seq, s.gpu_write_gen, s.pool_gen_seen,
          indexed ? static_cast<const Context::Impl::PoolIndex*>(s.pool_index)->write_gen : 0}) {
        state = ImageCheckRepeats::Mix(state, value);
    }
    return state;
}

void DrawContext::CompareImageChecks(const DrawPlan& plan) {
    using Common::FrameStats::Counter;
    using Result = ImageCheckRepeats::Result;
    const Result result = image_check_repeats.Compare(
        plan, host->HostFlight().seq, [&](const Storage& s) { return ImageCheckState(s); });
    if (result == Result::NotSampled) {
        return;
    }
    const Counter counter = result == Result::SamePass    ? Counter::ImagesSamePass
                            : result == Result::OtherPass ? Counter::ImagesOtherPass
                            : result == Result::Changed   ? Counter::ImagesChanged
                            : result == Result::NewSet    ? Counter::ImagesNewSet
                                                          : Counter::ImagesWritten;
    Common::FrameStats::Count(Counter::ImagesChecked, plan.images.size());
    Common::FrameStats::Count(counter, plan.images.size());
}

void DrawContext::KeepImageChecks(const DrawPlan& plan) {
    image_check_repeats.Keep(plan, [&](const Storage& s) { return ImageCheckState(s); });
}

bool DrawContext::RepeatedDrawStaysInPass(DrawPlan& plan) {
    if (!pass_open || pass_read_only_depth) {
        return false;
    }
    const u64 seq = host->HostFlight().seq;
    const u64 present = impl.stats.presents.load(std::memory_order_relaxed);
    for (const DrawPlan::ImageUse& use : plan.images) {
        Storage& s = *use.storage;
        if (!use.sample_only || use.is_storage_image || s.current_layout != use.layout ||
            s.pending_unrestricted_formats || use.view_format_needs_unrestricted ||
            (use.view_format != VK_FORMAT_UNDEFINED && !s.FormatListAllows(use.view_format)) ||
            s.last_used_seq != seq || !impl.StorageCurrent(s, seq)) {
            return false;
        }
        s.last_used_present = present;
    }
    for (const DrawPlan::RangeUse& use : std::span{plan.ranges}.subspan(kept_ranges)) {
        if ((use.pool->backing == Pool::Backing::Mirror && !use.direct_imported) ||
            (!shadows.empty() && use.pool->SharesGuestMemory() && MayHaveShadow(*use.pool))) {
            return false;
        }
    }
    NotePassReads(plan, kept_ranges);
    if (Common::FrameStats::Enabled()) {
        CompareImageChecks(plan);
        KeepImageChecks(plan);
    }
    return true;
}

bool DrawContext::PrepareOutsidePass(DrawPlan& plan) {
    const Common::FrameStats::Scope timing{Common::FrameStats::Cause::PreparePass};
    Common::FrameStats::Count(Common::FrameStats::Counter::DrawImages, plan.images.size());
    Common::FrameStats::Count(Common::FrameStats::Counter::DrawRanges, plan.ranges.size());
    const bool count_repeats = plan.graphics && Common::FrameStats::Enabled();
    if (count_repeats) {
        CompareImageChecks(plan);
        binding_repeats.NextDraw();
        const BindingRepeats::Result repeats = binding_repeats.Compare(plan);
        if (repeats.checked != 0) {
            Common::FrameStats::Count(Common::FrameStats::Counter::RepeatChecked, repeats.checked);
            Common::FrameStats::Count(Common::FrameStats::Counter::RepeatSame, repeats.repeated);
        }
    }
    PruneUnchangedFeedback(plan);
    bool need = false;
    BreakCause cause = BreakCause::FeedbackCopy;
    if (!pass_open && pending_clears.Any()) {
        const auto storage_range = [](const Storage& st, u64& serial, u64& lo, u64& hi) {
            const Storage& base = st.scale_owner ? *st.scale_owner : st;
            serial = base.pool_serial;
            lo = base.pool_offset;
            hi = base.pool_offset + base.layout.size;
        };
        const auto target_overlaps_plan = [&](const TargetBinding& target) {
            if (!target.texture || !target.texture->storage) {
                return false;
            }
            u64 t_serial = 0, t_lo = 0, t_hi = 0;
            storage_range(*target.texture->storage, t_serial, t_lo, t_hi);
            for (const DrawPlan::ImageUse& use : plan.images) {
                if (!use.storage) {
                    continue;
                }
                u64 u_serial = 0, u_lo = 0, u_hi = 0;
                storage_range(*use.storage, u_serial, u_lo, u_hi);
                if (u_serial == t_serial && u_lo < t_hi && t_lo < u_hi) {
                    return true;
                }
            }
            return false;
        };
        bool flush_clears = !plan.feedback.empty() || target_overlaps_plan(depth_target);
        for (u32 i = 0; !flush_clears && i < color_target_count; ++i) {
            flush_clears = target_overlaps_plan(color_targets[i]);
        }
        if (flush_clears) {
            FlushPendingClears(BreakCause::FeedbackCopy);
        }
    }
    bool resolve_reports = false;
    if (host->HostReportsPending()) {
        const bool ordered = !pass_open || host->HostOrderedReportsPending();
        const bool ordered_only = pass_open;
        resolve_reports = plan.raw_global_writes || (ordered && plan.raw_global);
        const auto report_ranges = ordered ? std::span{plan.ranges} : plan.WriteSpan();
        for (const DrawPlan::RangeUse& use : report_ranges) {
            if (resolve_reports) {
                break;
            }
            if (use.write) {
                resolve_reports = host->HostReportPending(*use.pool, use.offset, use.size);
            } else if (ordered) {
                resolve_reports =
                    host->HostReportPending(*use.pool, use.offset, use.size, ordered_only);
            }
        }
        if (resolve_reports && pass_open) {
            cause = BreakCause::ReportRead;
            need = true;
        }
    }
    const u64 seq = (*flight_ptr).seq;
    for (DrawPlan::ImageUse& use : plan.images) {
        Storage& s = *use.storage;
        if (s.last_used_seq == seq && use.sample_only && !use.is_storage_image &&
            s.current_layout == use.layout && !s.pending_unrestricted_formats &&
            !use.view_format_needs_unrestricted &&
            (use.view_format == VK_FORMAT_UNDEFINED || s.FormatListAllows(use.view_format)) &&
            impl.StorageCurrent(s, seq)) {
            s.last_used_present = impl.stats.presents.load(std::memory_order_relaxed);
            continue;
        }
        bool overwrite = false;
        if (!plan.graphics && use.write_only && s.levels == 1 && s.layers == 1 &&
            s.type == VK_IMAGE_TYPE_2D && !s.sparse && !host->HostIsCpuReadablePool(s)) {
            const u64 gx = static_cast<u64>(compute_groups[0]) * compute_thread_group[0];
            const u64 gy = static_cast<u64>(compute_groups[1]) * compute_thread_group[1];
            const u64 gz = (std::max<u64>)(
                static_cast<u64>(compute_groups[2]) * compute_thread_group[2], 1);
            if (gx * gy * gz >= static_cast<u64>(s.extent.width) * s.extent.height) {
                overwrite = true;
            }
        }
        use.will_overwrite = overwrite;
        use.needs_upgrade_storage =
            use.is_storage_image && (s.usage & VK_IMAGE_USAGE_STORAGE_BIT) == 0 &&
            s.can_upgrade_storage;
        use.needs_upgrade_formats =
            s.pending_unrestricted_formats || use.view_format_needs_unrestricted ||
            (use.view_format != VK_FORMAT_UNDEFINED && !s.FormatListAllows(use.view_format));
        if ((use.needs_upgrade_storage || use.needs_upgrade_formats) && !s.image) {
            host->HostUpgradeImageCaps(s, use.needs_upgrade_storage, use.needs_upgrade_formats);
            use.needs_upgrade_storage = false;
            use.needs_upgrade_formats = false;
        }
        const bool layout_only_ready =
            use.layout_only && s.image && s.contents_valid && !s.force_upload;
        if (layout_only_ready) {
            use.needs_contents = false;
        } else if (!use.will_overwrite && impl.StorageCurrent(s, seq)) {
            // What HostNeedsCommands does for a storage with nothing to do, without the call.
            s.last_used_seq = seq;
            s.last_used_present = impl.stats.presents.load(std::memory_order_relaxed);
            use.needs_contents = false;
        } else {
            use.needs_contents = host->HostNeedsCommands(s, use.will_overwrite);
        }
        use.skip = !s.image;
        if (!use.skip && s.current_layout != use.layout &&
            IsFlipTargetLayout(s.current_layout) &&
            (use.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ||
             use.layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)) {
            NoteFlipTarget(s.shared_from_this(), use.layout);
        }
        if (!use.skip && (use.needs_contents || s.current_layout != use.layout ||
                          use.needs_upgrade_storage || use.needs_upgrade_formats)) {
            if (!need) {
                cause = (use.needs_contents && !use.needs_upgrade_storage &&
                         !use.needs_upgrade_formats)
                            ? BreakCause::ContentsUpload
                            : BreakCause::LayoutChange;
                if (pass_open && Debug::Get().op_log &&
                    Debug::FrameSelected(impl.presents_recorded + 1)) {
                    LOG_INFO(Render_Vulkan,
                             "[nvn] pass break ({}): {}x{} format {} layout {} -> {} contents {} "
                             "origin {}",
                             BreakCauseName(cause), s.extent.width, s.extent.height,
                             static_cast<int>(s.host.format), static_cast<int>(s.current_layout),
                             static_cast<int>(use.layout), use.needs_contents,
                             static_cast<int>(s.origin));
                }
            }
            need = true;
        }
    }
    if (!need && plan.mirror_ranges) {
        for (const DrawPlan::RangeUse& use : plan.ranges) {
            if (use.pool->backing == Pool::Backing::Mirror && !use.direct_imported &&
                host->HostMirrorNeedsUpload(*use.pool, use.offset, use.size)) {
                cause = BreakCause::MirrorUpload;
                need = true;
                break;
            }
        }
    }
    if (!need && plan.raw_global) {
        for (Pool* const mp : impl.raw_table.mirror_pools) {
            if (host->HostMirrorNeedsUpload(*mp, 0, mp->size)) {
                cause = BreakCause::MirrorUpload;
                need = true;
                break;
            }
        }
    }
    if ((plan.flush_inline && !inline_updates.empty()) || !plan.uniform_copies.empty()) {
        if (!need) {
            cause = BreakCause::InlineUpdate;
        }
        need = true;
    }
    ShadowDecision shadow;
    if ((!pass_open || need) && (plan.shadow_candidates || !shadows.empty())) {
        shadow.any = true;
    } else if (plan.shadow_candidates || !shadows.empty()) {
        shadow = ClassifyShadows(plan);
        if (shadow.flush_needed || shadow.need_outside_pass) {
            if (!need) {
                cause = shadow.flush_needed ? BreakCause::ShadowAlias : BreakCause::MirrorUpload;
            }
            need = true;
        }
    }
    if (!plan.feedback.empty()) {
        if (!need && pass_open &&
            (VideoCommon::VR::nvn_stereo.debug.load(std::memory_order_relaxed) & 512) == 0) {
            PruneFreshFeedback(plan);
        }
        if (!plan.feedback.empty()) {
            if (!need) {
                cause = BreakCause::FeedbackCopy;
            }
            need = true;
        }
    }
    if (!need && pass_open && WritesOrderedPassReads(plan)) {
        cause = BreakCause::Barrier;
        need = true;
    }
    if (need && pass_open && Debug::Tracing()) {
        ++dbg.break_reasons[BreakCauseName(cause)];
    }
    if (need && pass_open) {
        EndPass(cause);
    }
    if (!pass_open) {
        if (resolve_reports) {
            host->HostResolveCounterBatch();
        }
        if (plan.flush_inline && !inline_updates.empty()) {
            FlushInlineUpdates();
        }
        RecordFeedbackCopies(plan);
        transition_scratch.clear();
        for (DrawPlan::ImageUse& use : plan.images) {
            if (use.skip) {
                continue;
            }
            Storage& s = *use.storage;
            if (use.needs_upgrade_storage || use.needs_upgrade_formats) {
                if (!host->HostUpgradeImageCaps(s, use.needs_upgrade_storage,
                                                use.needs_upgrade_formats)) {
                    use.skip = true;
                    continue;
                }
            }
            if (use.needs_contents || use.will_overwrite) {
                const char* const caller = use.from_bindless_prime
                                               ? "BindlessPrime"
                                               : (plan.graphics ? "Draw" : "Compute");
                host->HostEnsureContents(s, use.will_overwrite, caller);
            }
            bool need_transition = true;
            if (use.sample_only) {
                if (use.layout == VK_IMAGE_LAYOUT_GENERAL &&
                    s.current_layout != VK_IMAGE_LAYOUT_GENERAL) {
                    use.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                }
                need_transition = s.current_layout != use.layout;
            }
            if (need_transition) {
                transition_scratch.emplace_back(&s, use.layout);
            }
            if (use.from_bindless_prime && (use.needs_contents || use.will_overwrite) &&
                host->HostUploadEarlySubmitDue()) {
                if (!transition_scratch.empty()) {
                    host->HostTransitionMany(transition_scratch, false);
                    transition_scratch.clear();
                }
                host->HostSubmitUploadPiece();
            }
        }
        host->HostTransitionMany(transition_scratch, false);
        mirror_upload_scratch.clear();
        if (plan.mirror_ranges) {
            for (const DrawPlan::RangeUse& use : plan.ranges) {
                if (use.pool->backing == Pool::Backing::Mirror && !use.direct_imported) {
                    FlushShadowsOverlapping(*use.pool, use.offset, use.size);
                    mirror_upload_scratch.push_back({use.pool, use.offset, use.size});
                }
            }
        }
        if (plan.raw_global) {
            for (Pool* const mp : impl.raw_table.mirror_pools) {
                FlushShadowsOverlapping(*mp, 0, mp->size);
                mirror_upload_scratch.push_back({mp, 0, mp->size});
            }
        }
        host->HostUploadRanges(mirror_upload_scratch);
        if (shadow.any) {
            ApplyShadows(plan, true);
        }
        if (!plan.uniform_copies.empty()) {
            host->HostFlushBarrier();
            for (const DrawPlan::UniformCopy& copy : plan.uniform_copies) {
                const VkBufferCopy region{
                    .srcOffset = copy.src_offset,
                    .dstOffset = copy.dst_offset,
                    .size = copy.size,
                };
                host->HostCmd().CopyBuffer(copy.src, copy.dst, region);
            }
            host->HostMarkTransferWritten();
        }
        if (plan.graphics) {
            host->HostFlushBarrier();
        } else {
            host->HostFlushBarrierBeforeDispatch();
        }
    } else {
        if (shadow.any) {
            ApplyShadows(plan, false);
        }
    }
    if (plan.buffer_writes) {
        for (const DrawPlan::RangeUse& use : plan.WriteSpan()) {
            if (!use.write) {
                continue;
            }
            InvalidateInlineUniformCopies(*use.pool, use.offset, use.size);
            pass_buffer_writes = true;
            pass_shader_writes = true;
            if (use.redirected) {
                host->HostNoteShadowedWrite(*use.pool, use.offset, use.size);
            } else if (use.direct_imported) {
                host->HostNoteDirectPoolWrite(*use.pool, use.offset, use.size);
            } else {
                if (use.pool->backing == Pool::Backing::Mirror && use.size >= (u64{1} << 20)) {
                    static std::mutex ssbo_diag_mutex;
                    static std::set<std::tuple<u64, u64, u64>> ssbo_diag_seen;
                    std::scoped_lock lock{ssbo_diag_mutex};
                    if (ssbo_diag_seen.size() < 8 &&
                        ssbo_diag_seen.emplace(use.pool->serial, use.offset, use.size).second) {
                        LOG_INFO(Render_Vulkan,
                                 "[nvn] large mirror ssbo write #{}: {} prog={:016x} "
                                 "pool={:#x} off={:#x} sz={:#x} flags={:#x}",
                                 ssbo_diag_seen.size(), plan.graphics ? "graphics" : "compute",
                                 ProfStageHash(plan.graphics ? 1u : STAGE_COMPUTE),
                                 use.pool->serial, use.offset, use.size, use.pool->flags);
                    }
                }
                host->HostNotePoolWrite(*use.pool, use.offset, use.size);
            }
        }
    }
    if (plan.image_writes) {
        pass_shader_writes = true;
        for (const DrawPlan::ImageUse& use : plan.images) {
            if (use.write && !use.skip) {
                host->HostNoteImageWrite(*use.storage);
            }
        }
    }
    if (plan.raw_global_writes) {
        pass_buffer_writes = true;
        pass_shader_writes = true;
        ClearInlineUniformCopies();
        host->HostNoteRawGlobalWrite(plan.raw_stores_written_through);
        impl.MirrorInvalidateReadOnly(plan.raw_stores_written_through);
    }
    for (const auto& [guest, bytes] : plan.gpu_written) {
        NoteGpuWrite(guest, bytes);
    }
    if (plan.graphics) {
        NotePassReads(plan);
    }
    if (count_repeats) {
        binding_repeats.Keep(plan);
        KeepImageChecks(plan);
    }
    return true;
}

void DrawContext::FinishImages(DrawPlan& plan) {
    const u64 seq = (*flight_ptr).seq;
    for (const DrawPlan::ImageBinding& binding : plan.bindings) {
        VkDescriptorImageInfo& info = scratch_images[binding.index];
        if (binding.view_resolved) {
            info.imageLayout = plan.images[binding.use_index].layout;
            continue;
        }
        const Storage& storage = *binding.texture->storage;
        ViewKey key = binding.key;
        if (!binding.is_image && storage.host.bc_standin &&
            !ViewsBcStandin(key.format, storage.host.format)) {
            key.format = StandinViewFormat(binding.texture->host, storage.host);
            key.swizzle = PackSwizzle(ComposeStandinSwizzle(TextureSwizzle(*binding.texture),
                                                          BcStandinOf(storage.host)));
        }
        VkImageView view = VK_NULL_HANDLE;
        if (storage.image && key.format != VK_FORMAT_UNDEFINED) {
            auto& cached = binding.texture->descriptor;
            if (cached.storage == &storage && cached.storage_format == storage.host.format &&
                cached.key == key) {
                if (!cached.view || cached.epoch != storage.view_epoch) {
                    cached.view = resources.GetView(*binding.texture, key);
                    cached.epoch = storage.view_epoch;
                }
                view = cached.view;
            } else {
                view = resources.GetView(*binding.texture, key);
            }
        }
        if (view) {
            info.imageView = view;
            info.imageLayout = plan.images[binding.use_index].layout;
            if (!binding.scratch && storage.scale_owner == nullptr) {
                impl.NoteUse(*binding.texture, seq);
            }
            if (impl.vr.active && storage.eye && storage.eye->image &&
                (storage.eye_valid ||
                 std::ranges::find(eye_dispatch_targets, &storage) != eye_dispatch_targets.end()))
                [[unlikely]] {
                // The right eye reads its own version of the picture (same layout: the twin's
                // follows the image's).
                plan_eye_dependent = true;
                // (Diagnostic, stereo_dbg bit 7: pictures of the formats in bits 8-15 and 16-23, each
                // format + 1 with 0 = none and both 0 = any, and of width bits 24-31 * 64, 0 = any,
                // are read from the left eye.)
                const u32 eye_filter = EyeDebugBits();
                const u32 filter_a = (eye_filter >> 8) & 0xff;
                const u32 filter_b = (eye_filter >> 16) & 0xff;
                const u32 filter_format = static_cast<u32>(storage.desc.format) + 1;
                const bool filtered =
                    (eye_filter & 128) != 0 &&
                    ((filter_a == 0 && filter_b == 0) || filter_a == filter_format ||
                     filter_b == filter_format) &&
                    ((eye_filter >> 24) == 0 || (eye_filter >> 24) * 64 == storage.extent.width);
                if (impl.vr.trace && pass_open) [[unlikely]] {
                    ++pass_trace_twins[fmt::format("{}x{}/f{:#x}{}", storage.extent.width,
                                                   storage.extent.height, storage.desc.format,
                                                   binding.scratch ? "/scratch" : "")];
                }
                if (filtered) [[unlikely]] {
                    continue;
                }
                if (const std::shared_ptr<Texture> twin = impl.EyeTextureOf(*binding.texture)) {
                    if (const VkImageView eye_view = resources.GetView(*twin, key)) {
                        eye_image_overrides.emplace_back(binding.index, eye_view);
                    }
                }
            }
            continue;
        }
        ++counters.descriptors_unsupported;
        NoteFallback(plan.graphics, DescReason::TextureNoView);
        info.imageView = binding.is_image ? VK_NULL_HANDLE : resources.DummyView(binding.dummy_type);
        info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
}

bool DrawContext::EyeCameraBank(u32 stage, u32 slot, bool graphics) {
    namespace VR = VideoCommon::VR;
    if (slot >= stages[stage].uniform.size()) {
        return false;
    }
    const BufferBinding& binding = stages[stage].uniform[slot];
    const u32 bank = slot + VC::FirstUniformBank;
    // The banks the game keeps cameras in (and the sizes they come in), as on the emulated GPU.
    const bool small = binding.size >= 0x30 && binding.size <= 4096;
    // (Diagnostic, stereo_dbg: 8192 leaves the larger graphics banks alone, 16384 the larger
    // compute ones.)
    const u32 bank_dbg = static_cast<u32>(VR::nvn_stereo.debug.load(std::memory_order_relaxed));
    if (graphics) {
        const bool lens = bank == 9 && binding.size >= 0x3e10 && binding.size <= 0x10000;
        // Two passes keep cameras in larger banks: the mesh-shader draw into the half-size
        // effects image (bank 3, 0x2900 bytes: the game's view and view-projection), and the
        // light volumes' pass (bank 4, 0x4800 bytes: a view-space placement per volume).
        const bool wide = (bank_dbg & 8192) == 0 && (bank == 3 || bank == 4) &&
                          binding.size > 4096 && binding.size <= 0x8000;
        if (!lens && !wide && !(small && (bank == 3 || bank == 4 || bank == 8))) {
            return false;
        }
        if (!EyeTargetsShaped()) {
            return false;
        }
    } else if (bank != 3 || !(small || ((bank_dbg & 16384) == 0 && binding.size > 4096 &&
                                        binding.size <= 0x4000))) {
        // (The larger ones: the fog volume's, 0x2800 bytes; see TransformVolumeCamera.)
        return false;
    }
    return EyeBankCopies(binding, bank, stage, graphics, slot);
}

void DrawContext::NoteRejectedCamera(std::span<const u8> bytes, u32 size) {
    namespace VR = VideoCommon::VR;
    VR::Matrix p;
    std::memcpy(p.data(), bytes.data() + 0x70, sizeof(p));
    // A perspective projection: nothing but the two focal lengths, the lens centre and the depth
    // row, and -1 for w. (Most banks 4 are no camera at all.)
    for (const float value : p) {
        if (!std::isfinite(value)) {
            return;
        }
    }
    for (const size_t i : {1U, 3U, 4U, 7U, 8U, 9U, 12U, 13U, 15U}) {
        if (p[i] != 0) {
            return;
        }
    }
    if (p[14] != -1 || p[0] <= 0 || p[5] <= 0) {
        return;
    }
    const int reason = VR::IsMainCameraProjection(p) ? 2 : 1;
    const std::array<float, 6> terms{p[0], p[5], p[2], p[6], p[10], p[11]};
    const u64 frame = VR::geometry_probe.live_frames.load(std::memory_order_relaxed);
    bool is_new = false;
    {
        std::scoped_lock lock{VR::nvn_stereo.refs_mutex};
        auto& rejects = VR::nvn_stereo.rejects;
        auto* slot = &rejects[0];
        bool known = false;
        for (auto& reject : rejects) {
            bool same = reject.count != 0 && reject.reason == reason && reject.size == size;
            for (size_t i = 0; same && i < terms.size(); ++i) {
                same = std::abs(reject.p[i] - terms[i]) <= .002f + std::abs(terms[i]) * .002f;
            }
            if (same) {
                slot = &reject;
                known = true;
                break;
            }
            if (reject.frame < slot->frame) {
                slot = &reject; // the one not seen for longest
            }
        }
        if (!known) {
            *slot = {.p = terms, .size = size, .reason = reason, .count = 0, .frame = 0};
            is_new = true;
        }
        ++slot->count;
        slot->frame = frame;
    }
    if (is_new && impl.vr.reject_lines < 200) {
        ++impl.vr.reject_lines;
        LOG_INFO(Render_Vulkan,
                 "[nvn] vr: no eye camera for a projection in a bank 4 of {:#x} (reason {}): "
                 "p0={:.4f} p5={:.4f} p2={:.4f} p6={:.4f} near={:.4f} far={:.1f}, frame {}",
                 size, reason, p[0], p[5], p[2], p[6], p[11] / (p[10] - 1.0f),
                 p[11] / (p[10] + 1.0f), frame);
    }
}

void DrawContext::WatchChaseCamera(u32 stage, u32 slot) {
    namespace VR = VideoCommon::VR;
    VrState& vr = impl.vr;
    if (vr.chase_seen || slot + VC::FirstUniformBank != 4 ||
        stage == static_cast<u32>(VC::ShaderStage::Fragment) ||
        slot >= stages[stage].uniform.size()) {
        return;
    }
    const BufferBinding& binding = stages[stage].uniform[slot];
    const u64 seq = (*flight_ptr).seq;
    if (binding.address == 0 || binding.size < 0xb0 || binding.size > 4096 ||
        (binding.address == vr.watch_address && seq == vr.watch_seq)) {
        return; // no compact camera bank, or the one looked at last
    }
    vr.watch_address = binding.address;
    vr.watch_seq = seq;
    // (The bytes as EyeBankCopies takes them, without the inline updates still to reach them:
    // those hold the camera of this frame or the last, which answers the same.)
    const u32 size = static_cast<u32>(binding.size);
    const size_t snapshot =
        usnap.Active() ? usnap.Find(binding.address, size) : UniformSnapshotView::npos;
    const u8* const source = snapshot != UniformSnapshotView::npos
                                 ? usnap.Bytes(snapshot, binding.address)
                                 : impl.GuestPointer(binding.address, size);
    if (source == nullptr) {
        return;
    }
    VR::Matrix projection;
    std::memcpy(projection.data(), source + 0x70, sizeof(projection));
    vr.chase_seen = VR::IsChaseProjection(projection);
    vr.other_seen = vr.other_seen || (!vr.chase_seen && VR::IsMainCameraProjection(projection));
}

bool DrawContext::EyeInstanceTable(const BufferBinding& binding, u32 stage) {
    namespace VR = VideoCommon::VR;
    // The table of MKW's blob shadows is 0x14000 bytes, read by the vertex stage (see
    // TransformInstanceTable, which knows its records by what they hold). The shader adds the
    // address's low bits to its offsets, so only a table that has none is replaced by a copy.
    // (Diagnostic, stereo_dbg 32768: left alone.)
    if (stage != static_cast<u32>(VC::ShaderStage::Vertex) || binding.size != 0x14000 ||
        (binding.address & 15) != 0 ||
        (static_cast<u32>(VR::nvn_stereo.debug.load(std::memory_order_relaxed)) & 32768) != 0 ||
        !EyeTargetsShaped()) {
        return false;
    }
    return EyeBankCopies(binding, VR::InstanceTableBank, stage, true);
}

bool DrawContext::EyeBankCopies(const BufferBinding& binding, u32 bank, u32 stage, bool graphics,
                                u32 slot) {
    namespace VR = VideoCommon::VR;
    if (binding.address == 0) {
        return false;
    }
    const u32 size = static_cast<u32>(binding.size);
    const u64 seq = (*flight_ptr).seq;
    const bool geometry_stage = graphics && stage != static_cast<u32>(VC::ShaderStage::Fragment);
    const u8 flags = static_cast<u8>((graphics ? 0 : 1) | (geometry_stage ? 2 : 0));
    VrState& vr = impl.vr;
    if (vr.camera_cache_seq != seq) {
        // The copies live in the submission's arena; the vectors and index are kept for reuse.
        vr.camera_index.clear();
        vr.camera_cache_cursor = 0;
        vr.camera_cache_seq = seq;
    }
    ++vr.camera_stats[0];
    VrState::CameraSlotCache* const slot_cache =
        slot < 32 && stage < 8 ? &vr.camera_slot_cache[stage][slot] : nullptr;
    if (slot_cache != nullptr && slot_cache->seq == seq &&
        slot_cache->address == binding.address && slot_cache->size == size &&
        slot_cache->bank == bank && slot_cache->flags == flags && slot_cache->result != 0) {
        bool inline_overlap = false;
        if (!inline_updates.empty()) {
            for (const InlineUpdate& update : inline_updates) {
                if (update.address < binding.address + size &&
                    binding.address < update.address + update.size) {
                    inline_overlap = true;
                    break;
                }
            }
        }
        bool hit = false;
        if (!inline_overlap) {
            if (slot_cache->has_snapshot) {
                hit = usnap.ValidAt(slot_cache->snapshot_index, binding.address, size,
                                    slot_cache->stable_gen);
            } else if (slot_cache->watch_epoch != nullptr &&
                       slot_cache->watch_epoch->load(std::memory_order_acquire) ==
                           slot_cache->watch_epoch_value) {
                const u64 written_gen = VC::SharedUniformSnapshot().Generation();
                bool overlap_free = false;
                if (slot_cache->written_gen == written_gen) {
                    overlap_free = slot_cache->overlap_free != 0;
                } else {
                    overlap_free = !VC::SharedUniformSnapshot().Overlaps(binding.address,
                                                                         binding.address + size);
                    slot_cache->written_gen = written_gen;
                    slot_cache->overlap_free = overlap_free ? 1 : 0;
                }
                hit = overlap_free;
            }
        }
        if (hit) {
            ++vr.camera_stats[slot_cache->has_snapshot ? 1 : 2];
            if (slot_cache->result != 2) {
                return false;
            }
            eye_buffer_overrides.emplace_back(static_cast<u32>(scratch_buffers.size()),
                                              slot_cache->info[1]);
            scratch_buffers.push_back(slot_cache->info[0]);
            plan_eye_dependent = true;
            return true;
        }
    }
    // The bytes the draw reads are the submission's snapshot of the range where it has one (as
    // BuildDescriptors takes them), else guest memory with the inline updates still to reach it;
    // the inline updates of the open recording lie over either.
    const size_t snapshot =
        usnap.Active() ? usnap.Find(binding.address, size) : UniformSnapshotView::npos;
    bool overlaps = false;
    for (const InlineUpdate& update : inline_updates) {
        if (update.address < binding.address + size &&
            binding.address < update.address + update.size) {
            overlaps = true;
            break;
        }
    }
    // A snapshot's bytes only change when an inline update is layered into that range, which
    // bumps its generation, so copies made from them are found again without reading the bank.
    const u8* const stable = snapshot != UniformSnapshotView::npos && !overlaps
                                 ? usnap.Bytes(snapshot, binding.address)
                                 : nullptr;
    const u64 stable_gen = stable != nullptr ? usnap.GenerationAt(snapshot) : 0;
    const u64 key = (binding.address * 0x9e3779b97f4a7c15ULL) ^ (u64{size} << 20) ^
                    (u64{bank} << 8) ^ flags;
    const u64 map_key = (key << 1) | (stable != nullptr ? 1ULL : 0ULL);
    const auto existing = vr.camera_index.find(map_key);
    VrState::CameraCopy* found = nullptr;
    u32 found_slot = 0;
    if (existing != vr.camera_index.end() && stable != nullptr) {
        VrState::CameraCopy& copy = vr.camera_cache[existing->second];
        if (copy.stable == stable && copy.stable_gen == stable_gen &&
            copy.address == binding.address && copy.size == size && copy.bank == bank &&
            copy.flags == flags) {
            found = &copy;
            found_slot = static_cast<u32>(existing->second);
            ++vr.camera_stats[1];
        }
    }
    // A copy whose bytes are not in a uniform snapshot lives in guest memory that the guest may
    // still be writing. For a large binding, the pages' write epoch stands in for comparing the
    // whole range on every draw; the bytes are copied again only when that epoch changes.
    VC::GuestMemory* const memory = impl.guest.load(std::memory_order_acquire);
    if (found == nullptr && stable == nullptr && existing != vr.camera_index.end()) {
        VrState::CameraCopy& copy = vr.camera_cache[existing->second];
        if (copy.stable == nullptr && copy.address == binding.address && copy.size == size &&
            copy.bank == bank && copy.flags == flags && copy.watch_epoch != nullptr &&
            copy.watch_epoch->load(std::memory_order_acquire) == copy.watch_epoch_value &&
            !VC::SharedUniformSnapshot().Overlaps(binding.address, binding.address + size)) {
            found = &copy;
            found_slot = static_cast<u32>(existing->second);
            ++vr.camera_stats[2];
        }
    }
    thread_local std::vector<u8> bytes;
    if (found == nullptr) {
        if (vr.trace) [[unlikely]] {
            ++vr.camera_stats[snapshot == UniformSnapshotView::npos ? (usnap.Active() ? 4 : 5)
                              : overlaps ? 6 : 7];
            if (vr.trace_cameras < 40) {
                ++vr.trace_cameras;
                LOG_INFO(Render_Vulkan,
                         "[nvn] vr trace:   camera lookup slow: bank {} size {:#x} addr {:#x} "
                         "graphics={} stage {} snapshot={} active={} overlaps={} inline={} "
                         "gen={}",
                         bank, size, binding.address, graphics, stage,
                         snapshot != UniformSnapshotView::npos, usnap.Active(), overlaps,
                         inline_updates.size(), stable_gen);
            }
            if (snapshot == UniformSnapshotView::npos && vr.trace_unsnap_logs < 30) {
                ++vr.trace_unsnap_logs;
                Pool* trace_pool = nullptr;
                u64 trace_offset = 0;
                const bool trace_resolved =
                    impl.ResolveBuffer(binding.address, size, trace_pool, trace_offset);
                LOG_INFO(Render_Vulkan,
                         "[nvn] vr trace:   camera lookup unsnapshotted: bank {} size {:#x} addr "
                         "{:#x} graphics={} stage {} active={} overlaps={} inline={} state={} "
                         "resolved={} pool={:#x} flags={:#x} backing={} mirror_track={} "
                         "mirror_epoch={} pages={}",
                         bank, size, binding.address, graphics, stage, usnap.Active(), overlaps,
                         inline_updates.size(), usnap.LookupState(binding.address, size),
                         trace_resolved, trace_resolved ? trace_pool->serial : 0,
                         trace_resolved ? trace_pool->flags : 0,
                         trace_resolved ? static_cast<int>(trace_pool->backing) : -1,
                         trace_resolved ? trace_pool->mirror_track : 0,
                         trace_resolved && trace_pool->mirror_write_epoch ? 1 : 0,
                         trace_resolved ? trace_pool->page_write_gen.size() : 0);
            }
            if (snapshot == UniformSnapshotView::npos && vr.trace_unsnap_logs <= 3) {
                LOG_INFO(Render_Vulkan,
                         "[nvn] vr trace:   unsnapshotted binding gpu-written={} track_capable={}",
                         VC::SharedUniformSnapshot().Overlaps(
                             binding.address, binding.address + size),
                         memory != nullptr);
            }
        }
        // Where nothing lies over the bytes they are compared where they are.
        const u8* direct = stable;
        if (snapshot == UniformSnapshotView::npos && !overlaps && impl.pending_inline == 0) {
            direct = impl.GuestPointer(binding.address, size);
        }
        if (direct == nullptr) {
            bytes.resize(size);
            if (snapshot != UniformSnapshotView::npos) {
                std::memcpy(bytes.data(), usnap.Bytes(snapshot, binding.address), size);
            } else {
                if (const u8* const source = impl.GuestPointer(binding.address, size)) {
                    std::memcpy(bytes.data(), source, size);
                } else if (VC::GuestMemory* source_memory =
                               impl.guest.load(std::memory_order_acquire);
                           !source_memory ||
                           !source_memory->Read(binding.address, bytes.data(), size)) {
                    return false;
                }
                impl.ApplyPendingInlineWrites(binding.address, bytes.data(), size, seq);
            }
            for (const InlineUpdate& update : inline_updates) {
                const u64 begin = (std::max)(update.address, binding.address);
                const u64 end = (std::min)(update.address + update.size, binding.address + size);
                if (begin < end) {
                    std::memcpy(bytes.data() + (begin - binding.address),
                                update.data + (begin - update.address), end - begin);
                }
            }
        }
        const u8* const current = direct != nullptr ? direct : bytes.data();
        if (stable == nullptr && existing != vr.camera_index.end()) {
            VrState::CameraCopy& copy = vr.camera_cache[existing->second];
            if (copy.stable == nullptr && copy.watch_epoch == nullptr &&
                copy.address == binding.address && copy.size == size && copy.bank == bank &&
                copy.flags == flags && copy.source.size() == size &&
                std::memcmp(copy.source.data(), current, size) == 0) {
                found = &copy;
                found_slot = static_cast<u32>(existing->second);
                ++vr.camera_stats[2];
            }
        }
        if (found == nullptr) {
            ++vr.camera_stats[3];
            u64 watch_track = 0;
            const std::atomic<u64>* watch_epoch = nullptr;
            u64 watch_epoch_value = 0;
            if (stable == nullptr && direct != nullptr && size >= 0x4000 && memory) {
                const VrState::CameraWatch* found_watch = nullptr;
                for (const VrState::CameraWatch& watch : vr.camera_watches) {
                    if (watch.address == binding.address && watch.size == size) {
                        found_watch = &watch;
                        break;
                    }
                }
                if (found_watch == nullptr && vr.camera_watches.size() < 16 &&
                    !VC::SharedUniformSnapshot().Overlaps(binding.address,
                                                          binding.address + size)) {
                    const u64 track = memory->Track(binding.address, size);
                    if (track != 0) {
                        memory->Arm(track, binding.address, size);
                        vr.camera_watches.push_back(
                            {binding.address, size, track, memory->WriteEpoch(track)});
                        found_watch = &vr.camera_watches.back();
                    }
                }
                if (found_watch != nullptr) {
                    watch_track = found_watch->track;
                    watch_epoch = found_watch->write_epoch.get();
                }
            }
            if (direct != nullptr) {
                bool fresh = false;
                if (watch_epoch != nullptr) {
                    thread_local std::vector<std::pair<u64, u64>> drained;
                    for (int attempt = 0; attempt < 2; ++attempt) {
                        drained.clear();
                        memory->TakeWritten(watch_track, binding.address, size, drained);
                        const u64 before = watch_epoch->load(std::memory_order_acquire);
                        bytes.assign(direct, direct + size);
                        if (watch_epoch->load(std::memory_order_acquire) == before) {
                            watch_epoch_value = before;
                            fresh = true;
                            break;
                        }
                    }
                }
                if (!fresh) {
                    if (watch_epoch != nullptr) {
                        watch_epoch = nullptr;
                    } else {
                        bytes.assign(direct, direct + size);
                    }
                }
            }
            u32 copy_slot = 0;
            const bool had_entry = existing != vr.camera_index.end();
            if (had_entry) {
                copy_slot = static_cast<u32>(existing->second);
            } else if (vr.camera_cache_cursor < vr.camera_cache.size()) {
                copy_slot = vr.camera_cache_cursor++;
            } else {
                copy_slot = static_cast<u32>(vr.camera_cache.size());
                vr.camera_cache.emplace_back();
                vr.camera_cache_cursor = copy_slot + 1;
            }
            if (!had_entry) {
                vr.camera_index.emplace(map_key, static_cast<size_t>(copy_slot));
            }
            VrState::CameraCopy& copy = vr.camera_cache[copy_slot];
            copy.address = binding.address;
            copy.size = size;
            copy.bank = static_cast<u8>(bank);
            copy.flags = flags;
            copy.stable = stable;
            copy.stable_gen = stable_gen;
            copy.watch_epoch = stable == nullptr ? watch_epoch : nullptr;
            copy.watch_epoch_value = stable == nullptr ? watch_epoch_value : 0;
            copy.matched = false;
            copy.info = {};
            if (stable != nullptr) {
                copy.source.clear();
            } else {
                copy.source.assign(bytes.data(), bytes.data() + size);
            }
            if (geometry_stage && !vr.chase_seen &&
                ((bank == 4 && size >= 0xb0) || (bank == 8 && size >= 0xc0))) {
                VR::Matrix view = VR::Identity(), projection;
                std::memcpy(view.data(), bytes.data(), 48);
                std::memcpy(projection.data(), bytes.data() + (bank == 4 ? 0x70 : 0x40),
                            sizeof(projection));
                impl.VrObserveCamera(view, projection);
            }
            if (bank == 4 && geometry_stage && size >= 0xb0 && !vr.chase_seen) {
                VR::Matrix projection;
                std::memcpy(projection.data(), bytes.data() + 0x70, sizeof(projection));
                vr.chase_seen = VR::IsChaseProjection(projection);
                vr.other_seen =
                    vr.other_seen || (!vr.chase_seen && VR::IsMainCameraProjection(projection));
            }
            std::array<float, 16> original_trace{};
            const size_t trace_at = bank == 4 ? 0x70 : bank == 8 ? 0x40 : 0xa0;
            const bool save_trace = impl.vr.trace && trace_at + 64 <= size;
            if (save_trace) {
                std::memcpy(original_trace.data(), bytes.data() + trace_at, 64);
            }
            thread_local std::vector<u8> right;
            right = bytes;
            VR::ProbeEyeContext* const outer = VR::probe_eye;
            const u64 ui_before = vr.eye[1].ui_camera_matches;
            VR::probe_eye = &vr.eye[0];
            const bool matched_left =
                VR::camera_override.Apply(bytes, bank, !graphics, geometry_stage);
            VR::probe_eye = &vr.eye[1];
            const bool matched_right =
                VR::camera_override.Apply(right, bank, !graphics, geometry_stage);
            VR::probe_eye = outer;
            VR::nvn_stereo.ui_cameras.fetch_add(vr.eye[1].ui_camera_matches - ui_before,
                                                std::memory_order_relaxed);
            if (vr.trace && bank == 4 && geometry_stage && size >= 0xb0 && !matched_left &&
                !matched_right) {
                NoteRejectedCamera(bytes, size);
            }
            if (impl.vr.trace && (matched_left || matched_right) && vr.trace_cameras < 12)
                [[unlikely]] {
                ++vr.trace_cameras;
                std::array<float, 16> l{}, r{};
                if (trace_at + 64 <= size) {
                    std::memcpy(l.data(), bytes.data() + trace_at, 64);
                    std::memcpy(r.data(), right.data() + trace_at, 64);
                }
                LOG_INFO(Render_Vulkan,
                         "[nvn] vr trace:   camera bank {} size {:#x} stage {} matched L{} R{} "
                         "proj[0,2,5,6] game {:.3f} {:.3f} {:.3f} {:.3f} left {:.3f} {:.3f} "
                         "{:.3f} {:.3f} right {:.3f} {:.3f} {:.3f} {:.3f} view.x L {:.4f} R "
                         "{:.4f}",
                         bank, size, stage, matched_left, matched_right, original_trace[0],
                         original_trace[2], original_trace[5], original_trace[6], l[0], l[2],
                         l[5], l[6], r[0], r[2], r[5], r[6],
                         [&] { float v; std::memcpy(&v, bytes.data() + 12, 4); return v; }(),
                         [&] { float v; std::memcpy(&v, right.data() + 12, 4); return v; }());
            }
            if (matched_left || matched_right) {
                u8* left_pointer = nullptr;
                u8* right_pointer = nullptr;
                const BufferRef left_copy = AllocArena(size, 256, &left_pointer);
                const BufferRef right_copy = AllocArena(size, 256, &right_pointer);
                if (left_copy.buffer && right_copy.buffer && left_pointer && right_pointer) {
                    std::memcpy(left_pointer, bytes.data(), size);
                    std::memcpy(right_pointer, right.data(), size);
                    if (const int debug = VR::nvn_stereo.debug.load(std::memory_order_relaxed))
                        [[unlikely]] {
                        if (debug & 1) {
                            std::memset(left_pointer, 0, size);
                        }
                        if (debug & 2) {
                            std::memset(right_pointer, 0, size);
                        }
                    }
                    copy.info[0] = {left_copy.buffer, left_copy.offset, size};
                    copy.info[1] = {right_copy.buffer, right_copy.offset, size};
                    copy.matched = true;
                    VR::nvn_stereo.camera_copies.fetch_add(1, std::memory_order_relaxed);
                    if (bank < vr.bank_matches.size()) {
                        ++vr.bank_matches[bank];
                    }
                }
            }
            found = &copy;
            found_slot = copy_slot;
        }
    }
    if (slot_cache != nullptr) {
        slot_cache->seq = seq;
        slot_cache->address = binding.address;
        slot_cache->size = size;
        slot_cache->bank = static_cast<u8>(bank);
        slot_cache->flags = flags;
        slot_cache->snapshot_index = 0;
        slot_cache->stable_gen = 0;
        slot_cache->watch_epoch = nullptr;
        slot_cache->watch_epoch_value = 0;
        slot_cache->copy_slot = found_slot;
        slot_cache->info = found->info;
        slot_cache->has_snapshot = 0;
        slot_cache->result = 0;
        if (found->stable != nullptr && snapshot != UniformSnapshotView::npos) {
            slot_cache->has_snapshot = 1;
            slot_cache->snapshot_index = static_cast<u32>(snapshot);
            slot_cache->stable_gen = found->stable_gen;
            slot_cache->result = found->matched ? 2 : 1;
        } else if (found->stable == nullptr && found->watch_epoch != nullptr) {
            slot_cache->watch_epoch = found->watch_epoch;
            slot_cache->watch_epoch_value = found->watch_epoch_value;
            slot_cache->written_gen = VC::SharedUniformSnapshot().Generation();
            slot_cache->overlap_free =
                VC::SharedUniformSnapshot().Overlaps(binding.address, binding.address + size) ? 0 : 1;
            slot_cache->result = found->matched ? 2 : 1;
        }
    }
    if (!found->matched) {
        return false; // not a camera: the ordinary binding
    }
    eye_buffer_overrides.emplace_back(static_cast<u32>(scratch_buffers.size()), found->info[1]);
    scratch_buffers.push_back(found->info[0]);
    plan_eye_dependent = true;
    return true;
}

u32 DrawContext::EyeDebugBits() const {
    // (The half-size copy of the scene is left alone: stereo_show of it shows the right eye's
    // scene as it is.)
    if (pass_open && pass_storage_count != 0 && pass_storages[0]->extent.width == 1280 &&
        pass_storages[0]->desc.format == 0x3f) {
        return 0;
    }
    return static_cast<u32>(VideoCommon::VR::nvn_stereo.debug.load(std::memory_order_relaxed));
}

void DrawContext::BuildEyeWrites() {
    const u32 eye_dbg = EyeDebugBits();
    eye_buffers.assign(scratch_buffers.begin(), scratch_buffers.end());
    for (const auto& [index, info] : eye_buffer_overrides) {
        if ((eye_dbg & 32) == 0) {
            eye_buffers[index] = info;
        }
    }
    eye_images.assign(scratch_images.begin(), scratch_images.end());
    for (const auto& [index, view] : eye_image_overrides) {
        if ((eye_dbg & 16) == 0) {
            eye_images[index].imageView = view;
        }
    }
    eye_writes.assign(scratch_writes.begin(), scratch_writes.end());
    for (VkWriteDescriptorSet& write : eye_writes) {
        if (write.pBufferInfo != nullptr) {
            write.pBufferInfo = eye_buffers.data() + (write.pBufferInfo - scratch_buffers.data());
        }
        if (write.pImageInfo != nullptr) {
            write.pImageInfo = eye_images.data() + (write.pImageInfo - scratch_images.data());
        }
    }
}

u64 DrawContext::EyeOverrideSig() const {
    u64 sig = 0;
    const auto mix = [&](u64 value) {
        sig ^= value + 0x9e3779b97f4a7c15ULL + (sig << 6) + (sig >> 2);
    };
    for (const auto& [index, info] : eye_buffer_overrides) {
        mix(index);
        mix(std::bit_cast<u64>(info.buffer));
        mix(info.offset);
    }
    for (const auto& [index, view] : eye_image_overrides) {
        mix(index | (u64{1} << 32));
        mix(std::bit_cast<u64>(view));
    }
    return sig | 1; // never 0: that is "the same descriptors as the left eye"
}

void DrawContext::PlanEyeDispatch(DrawPlan& plan) {
    // Eye-dependent: it reads an eye's camera or an eye's picture. It runs once more for the right
    // eye when all it writes are images (their eye twins then); a dispatch that writes buffers
    // runs once, and both eyes read what it wrote for the left.
    bool dependent = !eye_buffer_overrides.empty();
    bool buffer_writes = plan.raw_global_writes;
    for (const DrawPlan::RangeUse& use : plan.ranges) {
        buffer_writes = buffer_writes || use.write;
    }
    u32 written = 0;
    u32 reads = 0;
    for (const DrawPlan::ImageUse& use : plan.images) {
        if (!use.storage) {
            continue;
        }
        if (use.storage->eye_valid && use.storage->eye && use.storage->eye->image) {
            dependent = true;
            ++reads;
        }
        written += use.write ? 1 : 0;
    }
    if (dependent && !buffer_writes && written != 0) {
        bool ok = true;
        for (const DrawPlan::ImageUse& use : plan.images) {
            if (!use.storage || !use.write) {
                continue;
            }
            ok = use.storage->eye_owner == nullptr && use.storage->scale_owner == nullptr &&
                 host->HostEyePrepareTarget(*use.storage);
            if (!ok) {
                break;
            }
            eye_dispatch_targets.push_back(use.storage);
        }
        if (!ok) {
            eye_dispatch_targets.clear();
        }
        eye_dispatch = ok;
    }
    if (impl.vr.trace) [[unlikely]] {
        std::string targets;
        for (const DrawPlan::ImageUse& use : plan.images) {
            if (use.storage && use.write) {
                targets += fmt::format(" {}x{}x{}/f{:#x}", use.storage->extent.width,
                                       use.storage->extent.height, use.storage->extent.depth,
                                       use.storage->desc.format);
            }
        }
        u32 range_writes = 0;
        for (const DrawPlan::RangeUse& use : plan.ranges) {
            range_writes += use.write ? 1 : 0;
            if (use.write && dependent) {
                targets += fmt::format(" range({:#x} of pool {:#x})", use.size, use.pool->size);
            }
        }
        if (dependent) {
            for (const DrawPlan::ImageUse& use : plan.images) {
                if (use.storage && !use.write) {
                    targets += fmt::format(" reads {}x{}x{}/f{:#x}{}", use.storage->extent.width,
                                           use.storage->extent.height, use.storage->extent.depth,
                                           use.storage->desc.format,
                                           use.storage->eye_valid ? "/eye" : "");
                }
            }
        }
        LOG_INFO(Render_Vulkan,
                 "[nvn] vr trace: dispatch cs={:016x} camera={} eye_reads={} buffer_writes={} "
                 "(raw {} ranges {}) writes{} -> {}",
                 ProfStageHash(static_cast<u32>(VC::ShaderStage::Compute)),
                 eye_buffer_overrides.size(), reads, buffer_writes, plan.raw_global_writes,
                 range_writes, targets,
                 eye_dispatch ? "both eyes" : dependent ? "left only (shared)" : "mono");
    }
}

bool DrawContext::PushEyePlan(PipelineBase& pipe, VkPipelineBindPoint bind_point) {
    const bool use_template = scratch_template_ok;
    if ((!use_template && scratch_writes.empty()) || !pipe.set_layout) {
        return true;
    }
    vk::CommandBuffer cmd = host->HostCmdMain();
    BuildEyeWrites();
    if (use_template) {
        // As PushPlan: a layout with an update template has its descriptors set through it, and
        // BuildDescriptors then made no writes. (Taken for "nothing to push", the dispatch
        // ran a second time on the left eye's cameras and targets, and the right eye went on
        // reading what its twins held when they were made.)
        const void* const eye_data = pipe.shared_layout->descriptor_scratch.Pack(
            eye_buffers, eye_images, scratch_views, eye_template_data);
        if (eye_data != nullptr && !pipe.push_descriptors) {
            // (Too many descriptors to push.)
            const VkDescriptorSet set = AllocateSet(pipe.set_layout);
            if (!set) {
                return false;
            }
            impl.device.GetLogical().UpdateDescriptorSet(set, pipe.update_template, eye_data);
            cmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&set, 1}, {});
            return true;
        }
        if (eye_data != nullptr) {
            const size_t bytes = scratch_buffers.size() * sizeof(VkDescriptorBufferInfo) +
                                 scratch_images.size() * sizeof(VkDescriptorImageInfo) +
                                 scratch_views.size() * sizeof(VkBufferView);
            CommandStream::PushTemplate(cmd, pipe.update_template, pipe.layout, 0,
                                        {static_cast<const std::byte*>(eye_data), bytes});
            return true;
        }
    }
    if (eye_writes.empty()) {
        return false; // nothing the right eye could be given: the dispatch stays the left's
    }
    if (pipe.push_descriptors) {
        cmd.PushDescriptorSetKHR(bind_point, pipe.layout, 0, eye_writes);
        return true;
    }
    const VkDescriptorSet set = AllocateSet(pipe.set_layout);
    if (!set) {
        return false;
    }
    for (VkWriteDescriptorSet& write : eye_writes) {
        write.dstSet = set;
    }
    impl.dld.vkUpdateDescriptorSets(impl.logical, static_cast<u32>(eye_writes.size()),
                                    eye_writes.data(), 0, nullptr);
    cmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&set, 1}, {});
    return true;
}

void DrawContext::FinishEyeDispatch() {
    for (Storage* const target : eye_dispatch_targets) {
        target->eye_valid = true;
    }
    eye_dispatch = false;
    VideoCommon::VR::nvn_stereo.eye_dispatches.fetch_add(1, std::memory_order_relaxed);
}

bool DrawContext::PushPlan(PipelineBase& pipe, DrawPlan& plan, VkPipelineBindPoint bind_point) {
    if (!plan.images_resolved) {
        FinishImages(plan);
    }
    vk::CommandBuffer cmd = host->HostCmd();
    // Stereo rendering: the open pass is also recorded for the right eye. `cmd` reaches both; a
    // draw's own descriptors are recorded per eye (`dcmd` the left, `ecmd` the right).
    const vk::CommandBuffer ecmd =
        bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS ? host->HostEyeCmd() : vk::CommandBuffer{};
    const bool eye_open = *ecmd != VK_NULL_HANDLE;
    const u32 eye_dbg = eye_open ? EyeDebugBits() : 0u;
    const bool eye_differs =
        eye_open && (eye_dbg & 8) == 0 &&
        (!eye_buffer_overrides.empty() || !eye_image_overrides.empty());
    vk::CommandBuffer dcmd = eye_open ? host->HostCmdMain() : cmd;
    if (impl.vr.trace && bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS && pass_open &&
        pass_trace_draws < 3) [[unlikely]] {
        std::string line;
        for (const DrawPlan::ImageBinding& binding : plan.bindings) {
            const Storage& st = *binding.texture->storage;
            const bool overridden =
                std::ranges::find_if(eye_image_overrides, [&](const auto& entry) {
                    return entry.first == binding.index;
                }) != eye_image_overrides.end();
            line += fmt::format(" {}x{}/f{:#x}{}{}{}", st.extent.width, st.extent.height,
                                st.desc.format, st.eye_valid ? "/eye" : "",
                                overridden ? "/twin" : "", binding.scratch ? "/scratch" : "");
        }
        LOG_INFO(Render_Vulkan,
                 "[nvn] vr trace:   draw {} vs={:016x} fs={:016x} eye_open={} banks={} tex:{}",
                 pass_trace_draws, ProfStageHash(0), ProfStageHash(1),
                 eye_open, eye_buffer_overrides.size(), line);
        std::string buffers;
        for (const VC::DescriptorBinding& binding : pipe.descriptors.bindings) {
            const u32 stage = static_cast<u32>(binding.stage);
            if (binding.kind == VC::DescriptorKind::UniformBuffer) {
                if (binding.role != VC::DescriptorRole::UniformBuffer) {
                    buffers += fmt::format(" s{}:role{}", stage, static_cast<u32>(binding.role));
                    continue;
                }
                const BufferBinding bound = binding.slot < stages[stage].uniform.size()
                                                ? stages[stage].uniform[binding.slot]
                                                : BufferBinding{};
                buffers += fmt::format(" s{}:c{}@{:#x}/{:#x}", stage,
                                       binding.slot + VC::FirstUniformBank, bound.address,
                                       bound.size);
            } else if (binding.kind == VC::DescriptorKind::StorageBuffer) {
                const BufferBinding bound = ResolveStorageBinding(binding, 0);
                buffers += fmt::format(" s{}:ssbo{}(src{} c{}+{:#x})@{:#x}/{:#x}", stage,
                                       binding.slot, static_cast<u32>(binding.storage_source),
                                       binding.storage_bank, binding.storage_offset,
                                       bound.address, bound.size);
            }
        }
        LOG_INFO(Render_Vulkan, "[nvn] vr trace:     buffers:{}", buffers);
        std::string overrides;
        for (const auto& [index, info] : eye_buffer_overrides) {
            overrides += fmt::format(" [{}] L {:#x}+{:#x} R {:#x}+{:#x}", index,
                                     std::bit_cast<u64>(scratch_buffers[index].buffer),
                                     scratch_buffers[index].offset,
                                     std::bit_cast<u64>(info.buffer), info.offset);
        }
        LOG_INFO(Render_Vulkan,
                 "[nvn] vr trace:     overrides:{} template_ok={} push={} writes={} counts b{} i{}",
                 overrides, scratch_template_ok, pipe.push_descriptors, scratch_writes.size(),
                 scratch_buffers.size(), scratch_images.size());
    }
    if (impl.vr.trace && bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS && pass_open) [[unlikely]] {
        std::string key;
        for (const VC::DescriptorBinding& binding : pipe.descriptors.bindings) {
            const u32 stage = static_cast<u32>(binding.stage);
            if (binding.kind == VC::DescriptorKind::UniformBuffer &&
                binding.role == VC::DescriptorRole::UniformBuffer) {
                const u32 bank = binding.slot + VC::FirstUniformBank;
                if (bank != 3 && bank != 4 && bank != 8 && bank != 9) {
                    continue;
                }
                const BufferBinding bound = binding.slot < stages[stage].uniform.size()
                                                ? stages[stage].uniform[binding.slot]
                                                : BufferBinding{};
                bool overridden = false;
                for (const auto& entry : trace_banks) {
                    overridden = overridden ||
                                 (entry[0] == stage && entry[1] == binding.slot && entry[2] != 0);
                }
                key += fmt::format(" s{}:c{}/{:#x}{}", stage, bank, bound.size,
                                   overridden ? "*" : "");
            } else if (binding.kind == VC::DescriptorKind::StorageBuffer) {
                key += fmt::format(" s{}:ssbo{}", stage, binding.slot);
            }
        }
        ++pass_trace_census[key];
    }
    if (bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS && pass_open) {
        pass_eye_dependent = pass_eye_dependent || plan_eye_dependent;
        ++pass_trace_draws;
        pass_trace_camera += eye_buffer_overrides.empty() ? 0 : 1;
        pass_trace_texture += eye_image_overrides.empty() ? 0 : 1;
    }
    if (pipe.descriptors.uses_bindless_table) {
        BindlessBind(pipe, bind_point);
    }
    if (cs_mode == CostSplit::Mode::NoBind && bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS &&
        pipe.layout) [[unlikely]] {
        if (cs_draw_index > 0 && pipe.layout == cs_pushed_layout) {
            return true;
        }
        cs_pushed_layout = pipe.layout;
    }
    const bool track = bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS && pass_open &&
                       !Debug::Get().no_state_elide && (eye_dbg & 64) == 0;
    static_assert(Rescale::PUSH_WORDS == 6);
    PassBoundState::PushWords pushed;
    pushed.words = plan.rescale_words.Get();
    if (bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS && targets_scaled) {
        pushed.down_factor = target_scale.DownFactor();
    }
    if (pipe.descriptors.UsesPushConstants() && pipe.layout &&
        track && bound_state.TakePushConstants(pipe.descriptors.uses_render_area, pushed)) {
        ++counters.elided_push_constants;
    } else if (pipe.descriptors.UsesPushConstants() && pipe.layout) {
        using namespace Shader::Backend::SPIRV;
        const VkShaderStageFlags stage_flags = pipe.push_constant_stages;
        if (bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS) {
            struct ScalingConstants {
                std::array<u32, Rescale::PUSH_WORDS> words;
                f32 down_factor;
            };
            static_assert(RESCALING_LAYOUT_DOWN_FACTOR_OFFSET ==
                          RESCALING_LAYOUT_WORDS_OFFSET + offsetof(ScalingConstants, down_factor));
            const ScalingConstants constants{pushed.words, pushed.down_factor};
            cmd.PushConstants(pipe.layout, stage_flags, RESCALING_LAYOUT_WORDS_OFFSET,
                              sizeof(constants), &constants);
        } else {
            cmd.PushConstants(pipe.layout, stage_flags, RESCALING_LAYOUT_WORDS_OFFSET,
                              sizeof(pushed.words), pushed.words.data());
        }
        if (pipe.descriptors.uses_render_area) {
            const std::array<f32, 4> area{static_cast<f32>(framebuffer_extent.width),
                                          static_cast<f32>(framebuffer_extent.height), 0.0f, 0.0f};
            cmd.PushConstants(pipe.layout, stage_flags, RENDERAREA_LAYOUT_OFFSET, sizeof(area),
                              area.data());
        }
    }
    const bool use_template = scratch_template_ok;
    if ((!use_template && scratch_writes.empty()) || !pipe.set_layout) {
        return true;
    }
    const bool need_sigs =
        (track && (!use_template || !scratch_views.empty())) || !pipe.push_descriptors;
    bool comparable = false;
    if (need_sigs) {
        comparable = true;
        scratch_write_sigs.clear();
        for (const VkWriteDescriptorSet& write : scratch_writes) {
            comparable &= write.pTexelBufferView == nullptr;
            scratch_write_sigs.push_back(
                {write.dstBinding, static_cast<u32>(write.descriptorType), write.descriptorCount});
        }
        scratch_image_sigs.clear();
        for (const VkDescriptorImageInfo& info : scratch_images) {
            scratch_image_sigs.push_back({info.sampler, info.imageView, info.imageLayout});
        }
    }
    if (track) {
        if (use_template && scratch_views.empty()) {
            if (bound_state.TakeTemplateDescriptors(pipe.layout, scratch_buffers, scratch_images)) {
                ++counters.elided_descriptors;
                return true;
            }
        } else if (!comparable) {
            bound_state.ForgetDescriptors();
        } else if (bound_state.TakeDescriptors(pipe.layout, scratch_write_sigs, scratch_buffers,
                                               scratch_image_sigs)) {
            ++counters.elided_descriptors;
            return true;
        }
    }
    // (The queued template push records through the direct dispatch, so it reaches `cmd` only:
    // with an eye pass open the descriptors are pushed per eye below, like any other path.)
    if (!eye_open && use_template && pipe.push_descriptors &&
        CommandStream::QueueTemplate(impl.dld, *cmd, pipe.update_template, pipe.layout,
                                     scratch_buffers, scratch_images, scratch_views)) {
        return true;
    }
    const void* template_data = use_template
                                    ? pipe.shared_layout->descriptor_scratch.Pack(
                                          scratch_buffers, scratch_images, scratch_views,
                                          scratch_template_data)
                                    : nullptr;
    if (template_data && pipe.push_descriptors) {
        const size_t bytes = scratch_buffers.size() * sizeof(VkDescriptorBufferInfo) +
                             scratch_images.size() * sizeof(VkDescriptorImageInfo) +
                             scratch_views.size() * sizeof(VkBufferView);
        CommandStream::PushTemplate(dcmd, pipe.update_template, pipe.layout, 0,
                                    {static_cast<const std::byte*>(template_data), bytes});
        if (eye_differs) {
            // The right eye's descriptors: the same layout, its own cameras and pictures.
            BuildEyeWrites();
            const void* const eye_data = pipe.shared_layout->descriptor_scratch.Pack(
                eye_buffers, eye_images, scratch_views, eye_template_data);
            CommandStream::PushTemplate(ecmd, pipe.update_template, pipe.layout, 0,
                                        {static_cast<const std::byte*>(eye_data), bytes});
        } else if (eye_open) {
            CommandStream::PushTemplate(ecmd, pipe.update_template, pipe.layout, 0,
                                        {static_cast<const std::byte*>(template_data), bytes});
        }
        return true;
    }
    if (pipe.push_descriptors) {
        dcmd.PushDescriptorSetKHR(bind_point, pipe.layout, 0, scratch_writes);
        if (eye_differs) {
            BuildEyeWrites();
            ecmd.PushDescriptorSetKHR(bind_point, pipe.layout, 0, eye_writes);
        } else if (eye_open) {
            ecmd.PushDescriptorSetKHR(bind_point, pipe.layout, 0, scratch_writes);
        }
        return true;
    }
    const u64 eye_sig = eye_differs ? EyeOverrideSig() : 0;
    // An allocated set, kept alive by the submission. Reuse an identical set allocated earlier in
    // this submission when all descriptors are comparable (no texel buffer views).
    DescSetSlot* cache_slot = nullptr;
    u64 cache_hash = 0;
    const u64 flight_seq = (*flight_ptr).seq;
    if (comparable) {
        if (desc_set_cache.empty()) {
            desc_set_cache.resize(512);
        }
        const auto mix = [](u64 h, u64 v) noexcept {
            h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
            return h;
        };
        cache_hash = mix(0, std::bit_cast<u64>(pipe.set_layout));
        for (const PassBoundState::WriteSig& w : scratch_write_sigs) {
            cache_hash = mix(cache_hash, (static_cast<u64>(w.binding) << 32) |
                                             (static_cast<u64>(w.type) << 16) | w.count);
        }
        for (const VkDescriptorBufferInfo& b : scratch_buffers) {
            cache_hash = mix(cache_hash, std::bit_cast<u64>(b.buffer));
            cache_hash = mix(cache_hash, b.offset);
            cache_hash = mix(cache_hash, b.range);
        }
        for (const PassBoundState::ImageSig& im : scratch_image_sigs) {
            cache_hash = mix(cache_hash, std::bit_cast<u64>(im.sampler));
            cache_hash = mix(cache_hash, std::bit_cast<u64>(im.view));
            cache_hash = mix(cache_hash, static_cast<u64>(im.layout));
        }
        cache_slot = &desc_set_cache[static_cast<size_t>(cache_hash) & (desc_set_cache.size() - 1)];
        if (cache_slot->seq == flight_seq && cache_slot->hash == cache_hash &&
            cache_slot->set_layout == pipe.set_layout && cache_slot->set != VK_NULL_HANDLE &&
            cache_slot->writes == scratch_write_sigs &&
            cache_slot->buffers.size() == scratch_buffers.size() &&
            (scratch_buffers.empty() ||
             std::memcmp(cache_slot->buffers.data(), scratch_buffers.data(),
                         scratch_buffers.size() * sizeof(VkDescriptorBufferInfo)) == 0) &&
            cache_slot->images == scratch_image_sigs &&
            (!eye_open || cache_slot->eye_sig == eye_sig)) {
            dcmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&cache_slot->set, 1}, {});
            if (eye_open) {
                const VkDescriptorSet& eye_set =
                    eye_sig != 0 ? cache_slot->eye_set : cache_slot->set;
                ecmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&eye_set, 1}, {});
            }
            return true;
        }
    }
    const VkDescriptorSet set = AllocateSet(pipe.set_layout);
    if (!set) {
        bound_state.ForgetDescriptors();
        host->HostFailed("Draw", "descriptor set allocation failed");
        return false;
    }
    if (template_data) {
        impl.device.GetLogical().UpdateDescriptorSet(set, pipe.update_template,
                                                     template_data);
    } else {
        for (VkWriteDescriptorSet& write : scratch_writes) {
            write.dstSet = set;
        }
        impl.dld.vkUpdateDescriptorSets(impl.logical, static_cast<u32>(scratch_writes.size()),
                                        scratch_writes.data(), 0, nullptr);
    }
    VkDescriptorSet eye_set = set;
    if (eye_differs) {
        // The right eye's descriptors differ: a set of its own.
        eye_set = AllocateSet(pipe.set_layout);
        if (!eye_set) {
            bound_state.ForgetDescriptors();
            host->HostFailed("Draw", "descriptor set allocation failed");
            return false;
        }
        BuildEyeWrites();
        if (template_data) {
            // As the left eye's set above: with an update template BuildDescriptors makes no
            // writes, and a set filled from them is never written at all (black trees, hills and
            // boost effects in the right eye: the pipelines with too many descriptors to push).
            impl.device.GetLogical().UpdateDescriptorSet(
                eye_set, pipe.update_template,
                pipe.shared_layout->descriptor_scratch.Pack(eye_buffers, eye_images, scratch_views,
                                                            eye_template_data));
        } else {
            for (VkWriteDescriptorSet& write : eye_writes) {
                write.dstSet = eye_set;
            }
            impl.dld.vkUpdateDescriptorSets(impl.logical, static_cast<u32>(eye_writes.size()),
                                            eye_writes.data(), 0, nullptr);
        }
    }
    if (cache_slot != nullptr) {
        cache_slot->seq = flight_seq;
        cache_slot->hash = cache_hash;
        cache_slot->set_layout = pipe.set_layout;
        cache_slot->set = set;
        cache_slot->eye_set = eye_differs ? eye_set : VkDescriptorSet{VK_NULL_HANDLE};
        cache_slot->eye_sig = eye_open ? eye_sig : ~u64{0};
        cache_slot->writes = scratch_write_sigs;
        cache_slot->buffers = scratch_buffers;
        cache_slot->images = scratch_image_sigs;
    }
    dcmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&set, 1}, {});
    if (eye_open) {
        ecmd.BindDescriptorSets(bind_point, pipe.layout, 0, std::span{&eye_set, 1}, {});
    }
    return true;
}

VkDescriptorSet DrawContext::AllocateSet(VkDescriptorSetLayout layout) {
    constexpr u32 SETS_PER_POOL = 256;
    for (u32 attempt = 0; attempt < 2; ++attempt) {
        const bool fresh = !set_pool || set_pool_used >= SETS_PER_POOL;
        if (fresh) {
            set_pool = resources.AcquireDescriptorPool(SETS_PER_POOL);
            if (!set_pool) {
                return VK_NULL_HANDLE;
            }
            (*flight_ptr).descriptor_pools.push_back(set_pool);
            set_pool_used = 0;
        }
        const VkDescriptorSetAllocateInfo info{
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .pNext = nullptr,
            .descriptorPool = **set_pool,
            .descriptorSetCount = 1,
            .pSetLayouts = &layout,
        };
        VkDescriptorSet set = VK_NULL_HANDLE;
        const VkResult result = impl.dld.vkAllocateDescriptorSets(impl.logical, &info, &set);
        if (result == VK_SUCCESS) {
            ++set_pool_used;
            return set;
        }
        if (fresh || (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL)) {
            return VK_NULL_HANDLE;
        }
        set_pool_used = SETS_PER_POOL;
    }
    return VK_NULL_HANDLE;
}

bool DrawContext::BindDescriptors(PipelineBase& pipe, VkPipelineBindPoint bind_point) {
    EndPass(BreakCause::Dispatch);
    DrawPlan& plan = draw_plan;
    plan.Clear();
    for (const auto& use : extra_uses) {
        plan.UseRange(use.pool, use.offset, use.size, use.write);
    }
    extra_uses.clear();
    diag_bindings = bind_point == VK_PIPELINE_BIND_POINT_COMPUTE && impl.debug_capture &&
                    CaptureWantsSampled();
    const bool built = BuildDescriptors(pipe, plan, bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS);
    diag_bindings = false;
    if (!built) {
        return false;
    }
    if (impl.vr.active && bind_point == VK_PIPELINE_BIND_POINT_COMPUTE) [[unlikely]] {
        PlanEyeDispatch(plan);
    }
    if (!PrepareOutsidePass(plan)) {
        return false;
    }
    return PushPlan(pipe, plan, bind_point);
}

}
