// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <chrono>
#include <vector>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class Scheduler;

/// The bindless texture table of the emulated GPU path (Settings::EmulatedBindlessTable): what a
/// fragment shader samples when it reads a depth-compare texture handle at run time (a light's
/// shadow map handle in a light record). It has the layout of VTX-HLE's table
/// (shader_recompiler/bindless_table.h), indexed with the guest's ids as they are: entry `id` of
/// a depth texture array is the view of graphics texture header `id`, entry `id` of the sampler
/// array the sampler of graphics sampler `id`.
///
/// Only depth-compare samples go to it, so only the depth class of 2D, 2D array, cube and cube
/// array is filled: from the headers of the bound pool that hold a depth format, and the samplers
/// that enable the comparison. Every other entry of those arrays is a stand-in that compares as
/// lit (1.0).
///
/// The layout (a subset of Nvn::MakeBindlessSetLayout's) and the stand-in approach are adapted
/// from VTX-HLE by Vortex727 (https://github.com/Vortex727/FUKKO).
class EmulatedBindlessTable {
public:
    explicit EmulatedBindlessTable(const Device& device, MemoryAllocator& memory_allocator,
                                   Scheduler& scheduler);
    ~EmulatedBindlessTable();

    EmulatedBindlessTable(const EmulatedBindlessTable&) = delete;
    EmulatedBindlessTable& operator=(const EmulatedBindlessTable&) = delete;

    [[nodiscard]] bool IsValid() const noexcept {
        return set != VK_NULL_HANDLE;
    }

    [[nodiscard]] VkDescriptorSetLayout Layout() const noexcept {
        return *layout;
    }

    [[nodiscard]] VkDescriptorSet Set() const noexcept {
        return set;
    }

    /// Brings the table up to date with the bound pools. Called before the
    /// draw of a pipeline that samples through it, after the graphics descriptors were
    /// synchronized and outside of a render pass. The pools are scanned once a frame; between
    /// scans the entries found are resolved again when a pool is rebound or an image deleted.
    void Sync(TextureCache& texture_cache);

private:
    static constexpr size_t NUM_TYPES = 4; ///< Color2D, ColorArray2D, ColorCube, ColorArrayCube

    void CreateStandIns(MemoryAllocator& memory_allocator);
    void CreateSet();
    void PrepareStandIn();
    void Resolve(TextureCache& texture_cache);
    [[nodiscard]] bool StillValid(TextureCache& texture_cache, u32 id,
                                  VideoCommon::ImageViewId view_id) const;

    const Device& device;
    Scheduler& scheduler;

    vk::DescriptorSetLayout layout;
    vk::DescriptorPool pool;
    VkDescriptorSet set{};

    vk::Image standin_image;
    std::array<vk::ImageView, NUM_TYPES> standin_views;
    vk::Sampler standin_sampler;
    bool standin_ready{};

    /// What each depth texture array and the sampler array hold now.
    std::array<std::vector<VkImageView>, NUM_TYPES> written_views;
    std::vector<VkSampler> written_samplers;

    /// Ids the last scan found; ids found the scan before (reset to the stand-ins when gone).
    std::vector<u32> texture_ids;
    std::vector<u32> sampler_ids;
    std::vector<u32> previous_texture_ids;
    std::vector<u32> previous_sampler_ids;
    std::vector<u64> texture_keys; ///< Header hash of each of texture_ids.
    /// Per id: the header hash its entry was resolved from (0: not resolved) and the view it
    /// resolved to (none: the stand-in).
    struct Resolved {
        u64 key{};
        VideoCommon::ImageViewId view{};
    };
    std::vector<Resolved> resolved_entries;
    /// Index into texture_ids where the next frame's retries of stand-in entries start.
    size_t retry_cursor{};

    u64 scanned_frame{~0ULL};
    u64 resolved_generation{~0ULL};
    bool warned_linked{};
    u32 scanned_frames{};
    std::chrono::steady_clock::duration sync_time{};
    std::chrono::steady_clock::duration scan_time{};
    u32 resolves{};
};

} // namespace Vulkan
