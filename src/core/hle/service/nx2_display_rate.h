// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <numeric>

#include "common/common_types.h"

namespace Service::Nx2DisplayRate {

inline constexpr u64 Rate60 = u64{1} << 0;
inline constexpr u64 Rate120 = u64{1} << 1;
inline constexpr u64 SupportedRates = Rate60 | Rate120;
inline constexpr u32 DefaultHz = 60;
inline constexpr u32 MaxSwapHz = 240;

[[nodiscard]] constexpr u64 ApplyCapability(u64 rates, u64 value, u64 mask) noexcept {
    return (rates & ~mask) | (value & mask);
}

[[nodiscard]] constexpr u32 DisplayHz(u64 rates) noexcept {
    return (rates & Rate120) != 0 ? 120 : DefaultHz;
}

[[nodiscard]] constexpr u64 RateBit(u32 display_hz) noexcept {
    return display_hz == 120 ? Rate120 : Rate60;
}

struct Swap {
    u32 interval{1};
    u32 hz{DefaultHz};

    bool operator==(const Swap&) const = default;
};

[[nodiscard]] constexpr u32 SwapWord(s32 interval, s32 hz) noexcept {
    if (hz <= 0) {
        return 0;
    }
    if (interval <= 0) {
        return 1;
    }
    if (interval >= hz) {
        return (1U << 16) | 1U;
    }
    const s32 divisor = std::gcd(interval, hz);
    const u32 numerator = static_cast<u32>(interval / divisor);
    const u32 denominator = static_cast<u32>(hz / divisor);
    return denominator > 0xffff ? 0 : (numerator << 16) | denominator;
}

[[nodiscard]] constexpr Swap SwapOfWord(u32 word, u32 display_hz) noexcept {
    const u32 interval = word >> 16;
    const u32 hz = word & 0xffff;
    if (hz == 0 || hz > MaxSwapHz) {
        return {interval, DefaultHz};
    }
    if (interval == 0) {
        return {0, DefaultHz};
    }
    return {interval, std::min(hz, display_hz)};
}

struct State {
    std::atomic<u64> rates{Rate60};
    std::atomic<u32> layer_swap_word{0};

    void Reset() noexcept {
        rates.store(Rate60, std::memory_order_relaxed);
        layer_swap_word.store(0, std::memory_order_relaxed);
    }

    [[nodiscard]] u32 Hz() const noexcept {
        return DisplayHz(rates.load(std::memory_order_relaxed));
    }

    [[nodiscard]] Swap WindowSwap(s32 window_interval) const noexcept {
        const u32 word = layer_swap_word.load(std::memory_order_relaxed);
        if (word == 0) {
            return {static_cast<u32>(std::max(window_interval, 0)), DefaultHz};
        }
        return SwapOfWord(word, Hz());
    }
};

inline State g_state;

}
