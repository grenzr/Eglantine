// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <vulkan/vulkan_core.h>

#include "video_core/vr_camera_override.h"
#include "video_core/vr_geometry_probe.h"

namespace Vulkan {

// One already-rendered, same-frame stereo pair waiting to be shown in the headset. Both the
// geometry probe and the presenter run on the GPU owner thread, so no locking is needed; the
// probe keeps ownership of the images until it replaces them.
struct StereoPresentSlot {
    std::array<VkImage, 2> image{};
    VkExtent2D extent{};
    std::array<VideoCommon::VR::EyeFrustum, 2> fov{}; // each eye's own render frustum
    std::uint64_t guest_frame{};
    std::uint64_t serial{};
    bool ready{};
    bool continuous{};
    std::array<VideoCommon::VR::GeometryEyePose, 2> poses{};
};

inline StereoPresentSlot stereo_present;

} // namespace Vulkan
