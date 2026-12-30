// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include "common/common_types.h"

namespace Tegra::DMA {

constexpr GPUVAddr LinearToBlockLinearAddress(GPUVAddr address) {
    return (address & ~0x1f0ULL) | ((address & 0x40) >> 2) | ((address & 0x10) << 1) |
           ((address & 0x180) >> 1) | ((address & 0x20) << 3);
}

template <typename Copy>
void CopyLinearTiledRange(GPUVAddr source, GPUVAddr destination, u32 length,
                          bool source_pitch, Copy&& copy) {
    while (length != 0) {
        const GPUVAddr tiled_address = source_pitch ? destination : source;
        const u32 count = std::min(length, 16U - static_cast<u32>(tiled_address & 15));
        copy(source_pitch ? source : LinearToBlockLinearAddress(source),
             source_pitch ? LinearToBlockLinearAddress(destination) : destination, count);
        source += count;
        destination += count;
        length -= count;
    }
}

}
