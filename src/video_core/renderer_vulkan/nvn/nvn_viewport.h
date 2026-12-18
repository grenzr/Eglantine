// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

// NVN's viewport setup translates Y by y + height / 2 in both modes. Its Y scale is
// +height / 2 for LOWER_LEFT and -height / 2 for UPPER_LEFT.

#pragma once

#include "common/common_types.h"

namespace Vulkan::Nvn {

struct ViewportRect {
    float x;
    float y;
    float width;
    float height;
};

[[nodiscard]] constexpr ViewportRect ToVulkanViewport(ViewportRect rect, bool lower_left,
                                                      bool invert_y = false) {
    if (lower_left != invert_y) {
        return rect;
    }
    return {rect.x, rect.y + rect.height, rect.width, -rect.height};
}

/// Vulkan `frontFace == COUNTER_CLOCKWISE` for the NVN front face (non-zero: counter-clockwise).
/// `invert` is the experiment knob EDEN_NX2_NVN_FACE=1.
[[nodiscard]] constexpr bool VulkanFrontFaceCcw(bool nvn_ccw, bool invert = false) {
    return nvn_ccw != invert;
}

} // namespace Vulkan::Nvn
