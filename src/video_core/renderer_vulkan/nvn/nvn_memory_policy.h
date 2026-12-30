// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/nvn/nvn_storage_pressure.h"

namespace Vulkan::Nvn {

struct MemoryFacts {
    u64 heap{};
    u64 budget{};
    u64 occupied{};
    u64 image_cache{};
    bool unified{};
};

struct MemoryPolicy {
    static constexpr u64 MIB = u64{1} << 20;
    static constexpr u64 LIMITED_ENTER = u64{8} << 30;
    static constexpr u64 LIMITED_LEAVE = u64{9} << 30;
    static constexpr u64 IMAGE_CACHE_MOST = 4096 * MIB;
    static constexpr u64 IMAGE_CACHE_LEAST = 2816 * MIB;
    static constexpr u64 LARGE_POOL = 64 * MIB;
    static constexpr u64 ALIAS_BATCH_MOST = 32 * MIB;

    [[nodiscard]] static constexpr bool AutoDisableHostImport(bool linux_host, bool discrete,
                                                               u64 host_ram, u64 device_ram,
                                                               bool switch_set) {
        return linux_host && discrete && host_ram != 0 && host_ram <= (u64{16} << 30) &&
               device_ram >= (u64{7} << 30) && !switch_set;
    }

    [[nodiscard]] static constexpr bool Limited(u64 heap, u64 budget, bool was_limited,
                                                bool unified = false) {
        if (heap != 0 && (heap <= LIMITED_ENTER || !unified)) {
            return heap <= LIMITED_ENTER;
        }
        return budget != 0 && budget <= (was_limited ? LIMITED_LEAVE : LIMITED_ENTER);
    }

    [[nodiscard]] static constexpr u64 Reserve(u64 budget, bool limited) {
        return limited ? (std::min)(budget / 12, 512 * MIB) : 0;
    }

    [[nodiscard]] static constexpr StoragePressure Pressure(u64 budget, u64 occupied, u64 slack,
                                                            bool limited, u64 reserve_pct = 15) {
        return MeasureStoragePressure(budget - Reserve(budget, limited), occupied, slack,
                                      reserve_pct);
    }

    [[nodiscard]] static constexpr u64 Usable(u64 budget, bool limited) {
        const u64 kept = budget - Reserve(budget, limited);
        return kept - (kept * 15) / 100;
    }

    [[nodiscard]] static constexpr u64 ImageCache(const MemoryFacts& facts, bool limited) {
        const u64 percent = facts.budget <= 6144 * MIB ? 45 : 60;
        const u64 most = (std::min)(facts.budget * percent / 100, IMAGE_CACHE_MOST);
        if (!limited) {
            return most;
        }
        const u64 usable = Usable(facts.budget, limited);
        const u64 others = facts.occupied - (std::min)(facts.occupied, facts.image_cache);
        const u64 room = usable - (std::min)(usable, others);
        return (std::clamp)(room, (std::min)(most, IMAGE_CACHE_LEAST), most);
    }

    [[nodiscard]] static constexpr u64 PoolMirrors(u64 budget, u64 most, bool limited) {
        return limited && budget != 0 ? (std::min)(most, (std::max)(budget / 6, 512 * MIB)) : most;
    }

    [[nodiscard]] static constexpr bool PoolInHostMemory(const MemoryFacts& facts, u64 size,
                                                         bool limited) {
        return limited && !facts.unified && facts.budget != 0 && size >= LARGE_POOL &&
               facts.occupied + size + facts.budget / 8 > Usable(facts.budget, limited);
    }

    [[nodiscard]] static constexpr u64 RetryDelay(u32 failures) {
        return u64{1} << (std::min)(failures, 6u);
    }

    [[nodiscard]] static constexpr u64 SparsePages(u64 local_heaps, u64 budget, bool limited) {
        const u64 local =
            limited && budget != 0 ? (std::min)(local_heaps, budget) : local_heaps;
        return (std::clamp)(local / 5 * 2, u64{1} << 30, u64{12} << 30);
    }
};

struct ImageCacheBudget {
    static constexpr u64 SHRINK_STEP = 128 * MemoryPolicy::MIB;
    static constexpr u64 GROW_STEP = 256 * MemoryPolicy::MIB;
    static constexpr u64 GROW_DELAY = 600;

    u64 grow_present{};
    bool started{};

    [[nodiscard]] constexpr u64 Next(u64 current, u64 wanted, u64 present, bool limited) {
        if (!started) {
            started = true;
            return wanted;
        }
        if (!limited) {
            wanted = (std::max)(wanted, current);
        }
        if (wanted < current + GROW_STEP) {
            grow_present = 0;
            return wanted + SHRINK_STEP <= current ? wanted : current;
        }
        if (grow_present == 0) {
            grow_present = present + GROW_DELAY;
        }
        if (present < grow_present) {
            return current;
        }
        grow_present = 0;
        return wanted;
    }
};

}
