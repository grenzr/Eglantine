// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/nvn/nvn_astc_gpu.h"
#include "video_core/renderer_vulkan/nvn/nvn_bc_encode.h"

namespace Vulkan::Nvn {

struct Storage;

struct StandinUpgradePolicy {
    static constexpr u32 QUALITY = 0;
    static constexpr u64 GPU_NS = 500'000;
    static constexpr u64 MIN_TEXELS = u64{64} << 10;
    static constexpr u64 MAX_TEXELS = u64{4} << 20;
    static constexpr u32 CHUNK_TEXELS = u32{64} << 10;
    static constexpr u32 FIRST_PS_PER_TEXEL = 5000;
    static constexpr u64 SCAN_PRESENTS = 30;
    static constexpr size_t SCAN_KEEP = 64;
    static constexpr u64 QUIET_PRESENTS = 60;
    static constexpr u64 USED_PRESENTS = 120;
    static constexpr u64 BUSY_PRESENTS = 16;

    struct Memory {
        u64 cache{};
        u64 cache_budget{};
        u64 occupied{};
        u64 device_budget{};
    };

    [[nodiscard]] static constexpr bool HasRoom(const Memory& memory, u64 old_bytes,
                                                u64 new_bytes) {
        const u64 growth = new_bytes - (std::min)(new_bytes, old_bytes);
        const u64 cache_line =
            growth == 0 ? memory.cache_budget : memory.cache_budget / 5 * 4;
        return memory.cache + growth <= cache_line &&
               !UnderPressure(memory.occupied + new_bytes, memory.device_budget);
    }

    [[nodiscard]] static constexpr u64 QuietPresents(u32 attempts) {
        return QUIET_PRESENTS << (2 * (std::min)(attempts, 5u));
    }

    [[nodiscard]] static constexpr u64 Texels(u32 ps_per_texel) {
        return (std::clamp)(GPU_NS * 1000 / (std::max)(ps_per_texel, 1u), MIN_TEXELS, MAX_TEXELS);
    }

    [[nodiscard]] static constexpr bool UnderPressure(u64 occupied, u64 device_budget) {
        return device_budget == 0 || occupied > device_budget / 4 * 3;
    }

    [[nodiscard]] static constexpr u64 Rest(u64 texels, u32 ps_per_texel) {
        return (std::max)(u64{1}, (texels * ps_per_texel / 1000 + GPU_NS - 1) / GPU_NS);
    }

    [[nodiscard]] static constexpr bool Turn(bool gpu_behind, u64 present, u64 next_turn) {
        return present >= next_turn + (gpu_behind ? BUSY_PRESENTS : 0);
    }

    [[nodiscard]] static constexpr u32 Average(u32 ps_per_texel, u64 texels, u64 ns) {
        if (texels < MIN_TEXELS / 4) {
            return ps_per_texel;
        }
        const u64 sample = (std::clamp<u64>)(ns * 1000 / texels, 50, 500'000);
        return static_cast<u32>((u64{ps_per_texel} * 7 + sample) / 8);
    }
};

[[nodiscard]] std::vector<BcChunk> SplitBcUpgrade(u32 level, u32 layers, u32 width, u32 height,
                                                  u32 tile_width, u32 tile_height,
                                                  u32 max_texels);

struct StandinUpgrades {
    struct Active {
        std::weak_ptr<Storage> storage;
        std::shared_ptr<Storage> target;
        std::vector<AstcGpuDecoder::Level> levels;
        std::vector<BcChunk> chunks;
        size_t next{};
        u32 image_gen{};
        u64 uploads{};
    };

    bool enabled{};
    std::vector<std::weak_ptr<Storage>> waiting;
    std::vector<std::weak_ptr<Storage>> ready;
    std::unique_ptr<Active> active;
    u64 next_scan{};
    u64 next_turn{};
    u64 last_present_seq{};
    u64 logged{};
    std::atomic<u32> ps_per_texel{StandinUpgradePolicy::FIRST_PS_PER_TEXEL};
    std::atomic<u64> finished{};
    std::atomic<u64> dropped{};
    std::atomic<u64> bytes{};
    std::atomic<u64> gpu_ns{};

    void Drop();

    [[nodiscard]] bool Idle() const {
        return !active && ready.empty() && waiting.empty();
    }
};

}
