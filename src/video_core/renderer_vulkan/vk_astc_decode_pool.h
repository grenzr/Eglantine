// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>

#include "common/alignment.h"
#include "common/common_types.h"

namespace VideoCore::AstcDecodePool {

inline constexpr u64 MaxDecodeBytes = u64{128} << 20;

[[nodiscard]] inline u32 SizeClass(u32 size) {
    return size <= 512 ? std::bit_ceil((std::max)(size, 4U)) : Common::AlignUp(size, 512U);
}

[[nodiscard]] inline u64 DecodeChainBytes(u32 width, u32 height, u32 levels) {
    u64 bytes = 0;
    for (u32 level = 0; level < levels; ++level) {
        bytes += u64{(std::max)(width >> level, 1U)} * (std::max)(height >> level, 1U) * 4;
    }
    return bytes;
}

[[nodiscard]] inline u32 CapacityLevels(u32 width, u32 height) {
    return static_cast<u32>(std::bit_width((std::max)(width, height)));
}

[[nodiscard]] inline u32 DecodeLevels(u32 width, u32 height, u32 levels) {
    const u32 capacity = CapacityLevels(width, height);
    return DecodeChainBytes(width, height, capacity) <= MaxDecodeBytes ? (std::max)(levels, capacity)
                                                                       : levels;
}

[[nodiscard]] inline u32 BatchLayers(u64 layer_bytes, u32 layers) {
    if (layer_bytes == 0 || layer_bytes * layers <= MaxDecodeBytes) {
        return layers;
    }
    return static_cast<u32>(std::clamp<u64>(MaxDecodeBytes / layer_bytes, 1, layers));
}

struct ScratchCapacity {
    u32 width;
    u32 height;
    u32 levels;
    u32 layers;
};

[[nodiscard]] inline bool Fits(const ScratchCapacity& scratch, u32 width, u32 height, u32 levels,
                               u32 layers) {
    return scratch.width >= width && scratch.height >= height && scratch.levels >= levels &&
           scratch.layers >= layers;
}

[[nodiscard]] inline u64 ScratchBytes(const ScratchCapacity& scratch) {
    return DecodeChainBytes(scratch.width, scratch.height, scratch.levels) * scratch.layers;
}

[[nodiscard]] inline bool Smaller(const ScratchCapacity& a, const ScratchCapacity& b) {
    const u64 a_bytes = ScratchBytes(a);
    const u64 b_bytes = ScratchBytes(b);
    if (a_bytes != b_bytes) {
        return a_bytes < b_bytes;
    }
    if (a.width != b.width) {
        return a.width < b.width;
    }
    if (a.height != b.height) {
        return a.height < b.height;
    }
    if (a.levels != b.levels) {
        return a.levels < b.levels;
    }
    return a.layers < b.layers;
}

}
