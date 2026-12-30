// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2012 The Android Open Source Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/math_util.h"
#include "core/hle/service/nvdrv_types.h"

namespace Service::android {

class Fence {
public:
    static constexpr Fence NoFence() {
        Fence fence{};
        fence.fences[0].id = -1;
        fence.fences[1].id = -1;
        fence.fences[2].id = -1;
        fence.fences[3].id = -1;
        return fence;
    }

    u32 num_fences{};
    std::array<Service::Nvidia::NvFence, 4> fences{};
};
static_assert(sizeof(Fence) == 36, "Fence has wrong size");

}

namespace Service::android {

enum class PixelFormat : u32 {
    NoFormat = 0,
    Rgba8888 = 1,
    Rgbx8888 = 2,
    Rgb888 = 3,
    Rgb565 = 4,
    Bgra8888 = 5,
    Rgba5551 = 6,
    Rgba4444 = 7,
    Rgba1010102 = 43,
};

}

namespace Service::android {

enum class BufferTransformFlags : u32 {
    Unset = 0x00,
    FlipH = 0x01,
    FlipV = 0x02,
    Rotate90 = 0x04,
    Rotate180 = 0x03,
    Rotate270 = 0x07,
};
DECLARE_ENUM_FLAG_OPERATORS(BufferTransformFlags);

}

namespace Service::Nvnflinger {

enum class LayerBlending : u32 {
    None = 0x100,

    Premultiplied = 0x105,

    Coverage = 0x405,
};

enum class LayerStackId : u32 {
    Default = 0,
    Lcd = 1,
    Screenshot = 2,
    Recording = 3,
    LastFrame = 4,
    Arbitrary = 5,
    ApplicationForDebug = 6,
    Null = 10,
};

constexpr u32 LayerStackBit(LayerStackId id) {
    return 1U << static_cast<u32>(id);
}

constexpr u32 DefaultLayerStackMask =
    LayerStackBit(LayerStackId::Default) | LayerStackBit(LayerStackId::Screenshot) |
    LayerStackBit(LayerStackId::Recording) | LayerStackBit(LayerStackId::LastFrame);

struct HwcLayer {
    u32 buffer_handle;
    u32 offset;
    android::PixelFormat format;
    u32 width;
    u32 height;
    u32 stride;
    s32 z_index;
    LayerBlending blending;
    android::BufferTransformFlags transform;
    Common::Rectangle<int> crop_rect;
    android::Fence acquire_fence;
    u32 layer_stack_mask;
};

}
