// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "video_core/renderer_vulkan/nvn/nvn_standin_upgrade.h"

namespace Vulkan::Nvn {

std::vector<BcChunk> SplitBcUpgrade(u32 level, u32 layers, u32 width, u32 height, u32 tile_width,
                                    u32 tile_height, u32 max_texels) {
    std::vector<BcChunk> chunks;
    if (width == 0 || height == 0 || layers == 0 || tile_width == 0 || tile_height == 0) {
        return chunks;
    }
    const u64 layer_texels = u64{width} * height;
    if (layer_texels <= max_texels) {
        const u32 per_chunk = static_cast<u32>((std::min)(u64{layers}, max_texels / layer_texels));
        for (u32 layer = 0; layer < layers; layer += per_chunk) {
            chunks.push_back({
                .level = level,
                .first_layer = layer,
                .layers = (std::min)(per_chunk, layers - layer),
                .width = width,
                .height = height,
            });
        }
        return chunks;
    }
    const u32 rows = static_cast<u32>((std::max)(u64{1}, max_texels / (u64{width} * tile_height)));
    const u32 band = (std::min)(height, rows * tile_height);
    const u32 columns = (std::max)(1u, max_texels / band / tile_width);
    const u32 strip = (std::min)(width, columns * tile_width);
    for (u32 layer = 0; layer < layers; ++layer) {
        for (u32 y = 0; y < height; y += band) {
            for (u32 x = 0; x < width; x += strip) {
                chunks.push_back({
                    .level = level,
                    .first_layer = layer,
                    .layers = 1,
                    .width = (std::min)(strip, width - x),
                    .height = (std::min)(band, height - y),
                    .x = x,
                    .y = y,
                });
            }
        }
    }
    return chunks;
}

void StandinUpgrades::Drop() {
    if (!active) {
        return;
    }
    waiting.push_back(active->storage);
    active.reset();
    dropped.fetch_add(1, std::memory_order_relaxed);
}

}
