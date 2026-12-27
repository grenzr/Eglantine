// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <chrono>

#include "common/common_types.h"

namespace Core {

struct StallGateStats {
    std::atomic<u64> blocks_helped{};
    std::atomic<u64> held_opens{};
    std::atomic<u64> held_ns{};
    std::atomic<u64> late_opens{};
};

inline StallGateStats g_stall_gate_stats;

class StallGate {
public:
    static constexpr std::chrono::microseconds LongestHelperWait{50};

    void Close() {
        m_state.fetch_add(Compile, std::memory_order_acq_rel);
    }

    bool Open() {
        std::chrono::steady_clock::time_point begin{};
        bool held = false;
        bool helpers_done = true;
        u64 state = m_state.load(std::memory_order_acquire);
        while (true) {
            if (helpers_done && Compiles(state) == 1 && Helpers(state) != 0) {
                const auto now = std::chrono::steady_clock::now();
                if (!held) {
                    held = true;
                    begin = now;
                }
                helpers_done = now - begin < LongestHelperWait;
                state = m_state.load(std::memory_order_acquire);
                continue;
            }
            if (m_state.compare_exchange_weak(state, state - Compile, std::memory_order_acq_rel,
                                              std::memory_order_acquire)) {
                if (held) {
                    CountHeldOpen(std::chrono::steady_clock::now() - begin, !helpers_done);
                }
                return helpers_done;
            }
        }
    }

    [[nodiscard]] bool IsClosed() const {
        return Compiles(m_state.load(std::memory_order_acquire)) != 0;
    }

    [[nodiscard]] bool BeginHelp() {
        u64 state = m_state.load(std::memory_order_acquire);
        while (Compiles(state) != 0) {
            if (m_state.compare_exchange_weak(state, state + Helper, std::memory_order_acq_rel,
                                              std::memory_order_acquire)) {
                return true;
            }
        }
        return false;
    }

    void EndHelp() {
        m_state.fetch_sub(Helper, std::memory_order_acq_rel);
    }

private:
    static void CountHeldOpen(std::chrono::nanoseconds held, bool late) {
        g_stall_gate_stats.held_opens.fetch_add(1, std::memory_order_relaxed);
        g_stall_gate_stats.held_ns.fetch_add(static_cast<u64>(held.count()),
                                             std::memory_order_relaxed);
        g_stall_gate_stats.late_opens.fetch_add(late, std::memory_order_relaxed);
    }

    static constexpr u64 Compile = 1;
    static constexpr u64 Helper = u64{1} << 32;

    static constexpr u32 Compiles(u64 state) {
        return static_cast<u32>(state);
    }
    static constexpr u32 Helpers(u64 state) {
        return static_cast<u32>(state >> 32);
    }

    std::atomic<u64> m_state{};
};

}
