// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "video_core/vulkan_common/vulkan.h"

#include "common/common_types.h"
#include "common/settings_enums.h"
#include "video_core/renderer_vulkan/nvn/nvn_features.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

#ifdef HAS_LSFG
#include "video_core/renderer_vulkan/present/frame_gen_pacer.h"
#endif

namespace Vulkan {
class Device;
class MemoryAllocator;
struct Frame;
}

namespace Vulkan::Nvn {

enum class PresentFrameGenAction {
    Off,
    Dlss,
    Interpolate,
    NotApplied,
};

[[nodiscard]] constexpr PresentFrameGenAction ClassifyPresentFrameGen(
    bool frame_gen_enabled, Settings::FrameGenType type) {
    if (!frame_gen_enabled) {
        return PresentFrameGenAction::Off;
    }
    if (!FrameGenTypeSupported(type)) {
        return PresentFrameGenAction::NotApplied;
    }
    return PresentFrameGenAction::Interpolate;
}

[[nodiscard]] constexpr const char* FrameGenTypeName(Settings::FrameGenType type) {
    switch (type) {
    case Settings::FrameGenType::Lsfg:
        return "Lsfg";
    case Settings::FrameGenType::Fsr3:
        return "Fsr3";
    }
    return "unknown";
}

class NotAppliedWarning {
public:
    [[nodiscard]] bool ShouldWarn(Settings::FrameGenType type) {
        if (warned == type) {
            return false;
        }
        warned = type;
        return true;
    }

private:
    std::optional<Settings::FrameGenType> warned;
};

struct PresentRecording {
    vk::CommandBuffer cmdbuf;
    std::vector<std::shared_ptr<void>>* keepalive{};
};

class PresentFrameGen {
public:
    PresentFrameGen();
    ~PresentFrameGen();

    PresentFrameGen(const PresentFrameGen&) = delete;
    PresentFrameGen& operator=(const PresentFrameGen&) = delete;

    [[nodiscard]] size_t Process(const Device& device, MemoryAllocator& allocator,
                                 const Frame& frame, VkExtent2D guest_extent,
                                 const PresentRecording& recording, size_t max_extra_frames);

    void GenerateInto(const Device& device, const PresentRecording& recording,
                      const Frame& destination, size_t generation);

    [[nodiscard]] bool IsBuilding() const;

private:
    struct Target {
        Settings::FrameGenType type{};
        u32 width{};
        u32 height{};
        VkFormat format{VK_FORMAT_UNDEFINED};
        f32 flow_scale{};

        [[nodiscard]] bool operator==(const Target&) const = default;
    };
    struct Chain;

    [[nodiscard]] bool SelectChain(const Device& device, MemoryAllocator& allocator,
                                   const Target& wanted);
    void Reset();

    NotAppliedWarning not_applied_warning;
#ifdef HAS_LSFG
    FrameGenPacer pacer;
#endif
    std::shared_ptr<Chain> chain;
    std::future<std::shared_ptr<Chain>> build;
    std::optional<Target> build_target;
    std::optional<Target> failed;
    VkExtent2D peak_guest_extent{};
    u64 frame_count{};
    u64 last_count{};
    size_t last_generations{};
    u32 warm_streak{};
};

}
