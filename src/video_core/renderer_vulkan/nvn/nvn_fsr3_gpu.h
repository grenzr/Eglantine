// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <limits>
#include <memory>
#include <vector>

#include "common/alignment.h"
#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {
class Device;
class MemoryAllocator;
}

namespace Vulkan::Nvn {

class Fsr3Gpu {
public:
    static constexpr u32 PYRAMID_MIPS = 6;
    static constexpr u32 PYRAMID_TILE = 64;

    [[nodiscard]] static constexpr VkExtent2D ImageCapacity(VkExtent2D render,
                                                            VkExtent2D upscale) noexcept {
        return {
            .width = (std::max)(render.width, upscale.width),
            .height = (std::max)(render.height, upscale.height),
        };
    }
    [[nodiscard]] static constexpr u32 PyramidLevels(VkExtent2D capacity) noexcept {
        return static_cast<u32>(
            std::bit_width((std::max)({capacity.width / 2, capacity.height / 2, 1u})));
    }
    [[nodiscard]] static constexpr VkExtent2D PyramidExtent(VkExtent2D capacity) noexcept {
        return {
            .width = Common::AlignUp(capacity.width, PYRAMID_TILE) / 2,
            .height = Common::AlignUp(capacity.height, PYRAMID_TILE) / 2,
        };
    }
    [[nodiscard]] static constexpr s32 JitterPhaseCount(u32 render_width,
                                                        u32 display_width) noexcept {
        const f32 ratio = static_cast<f32>(display_width) / static_cast<f32>(render_width);
        return (std::max)(static_cast<s32>(8.0f * ratio * ratio), 1);
    }
    [[nodiscard]] static constexpr bool SupportsSize(VkExtent2D render,
                                                     VkExtent2D upscale) noexcept {
        return render.width >= 2 && render.height >= 2 && upscale.width >= 2 &&
               upscale.height >= 2 &&
               PyramidLevels(ImageCapacity(render, upscale)) >= PYRAMID_MIPS;
    }

    enum class MotionSize : u8 { Input, Output, Unsupported };

    [[nodiscard]] static constexpr MotionSize ClassifyMotion(VkExtent2D motion, VkExtent2D render,
                                                             VkExtent2D upscale) noexcept {
        if (motion.width == render.width && motion.height == render.height) {
            return MotionSize::Input;
        }
        if (motion.width == upscale.width && motion.height == upscale.height) {
            return MotionSize::Output;
        }
        return MotionSize::Unsupported;
    }

    static constexpr u64 IDLE_PRESENTS = 600;

    [[nodiscard]] static constexpr bool IsIdle(u64 last_present, u64 present) noexcept {
        return present - last_present > IDLE_PRESENTS;
    }
    [[nodiscard]] static constexpr f32 UsablePreExposure(f32 value) noexcept {
        return value > 0.0f && value <= (std::numeric_limits<f32>::max)() ? value : 1.0f;
    }

    enum class Profile : u8 {
        HdrReversedDepth = 0,
        LdrStandardDepth = 1,
    };

    struct Inputs {
        VkImageView color{};
        VkImageView depth{};
        VkImageView motion_vectors{};
        VkExtent2D render_size{};
        VkExtent2D upscale_size{};
        std::array<f32, 2> jitter{};
        std::array<f32, 2> motion_vector_uv_scale{};
        f32 frame_time_ms{};
        f32 pre_exposure{1.0f};
        bool reset{};
        bool output_size_motion{};
        bool sharpen{};
        f32 sharpness{};
    };

    struct Resources;

    struct Viewport {
        std::shared_ptr<Resources> resources;
        Profile profile{Profile::HdrReversedDepth};
        VkExtent2D render_capacity{};
        VkExtent2D upscale_extent{};
        std::array<s32, 2> previous_render_size{};
        std::array<s32, 2> previous_upscale_size{};
        std::array<f32, 2> previous_jitter{};
        f32 previous_pre_exposure{1.0f};
        f32 jitter_phase_count{};
        f32 frame_index{};
        u32 frame_parity{};
        bool first_execution{true};
        u64 last_present{};
        std::chrono::steady_clock::time_point last_time{};
        bool has_last_time{};
    };

    [[nodiscard]] static bool Supported(const Device& device);

    explicit Fsr3Gpu(const Device& device, MemoryAllocator& allocator);
    ~Fsr3Gpu();

    [[nodiscard]] VkImage Record(vk::CommandBuffer cmd, Profile profile, Viewport& viewport,
                                 const Inputs& inputs,
                                 std::vector<std::shared_ptr<void>>& keepalive);

private:
    struct Pass;

    void EnsureProfile(Profile profile);
    std::shared_ptr<Resources> CreateResources(VkExtent2D render_capacity,
                                               VkExtent2D upscale_extent) const;

    const Device& device;
    MemoryAllocator& allocator;
    vk::Sampler point_sampler;
    vk::Sampler linear_sampler;
    std::array<std::vector<std::unique_ptr<Pass>>, 2> profile_passes;
};

}
