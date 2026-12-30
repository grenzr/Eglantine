// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <chrono>

namespace Common {

class HostCompileClock {
public:
    using Clock = std::chrono::steady_clock;

    class Scope {
    public:
        explicit Scope(HostCompileClock& clock_) : clock{clock_}, start{Clock::now()} {
            clock.since.store(start.time_since_epoch().count(), std::memory_order_release);
        }
        ~Scope() {
            clock.total.fetch_add((Clock::now() - start).count(), std::memory_order_acq_rel);
            clock.since.store(0, std::memory_order_release);
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        HostCompileClock& clock;
        Clock::time_point start;
    };

    [[nodiscard]] std::chrono::nanoseconds Elapsed() const {
        const Clock::rep open = since.load(std::memory_order_acquire);
        const Clock::duration done{total.load(std::memory_order_acquire)};
        if (open == 0) {
            return done;
        }
        return done + (Clock::now().time_since_epoch() - Clock::duration{open});
    }

private:
    std::atomic<Clock::rep> total{};
    std::atomic<Clock::rep> since{};
};

inline HostCompileClock g_replay_compile_clock;

class GuestWaitDeadline {
public:
    static constexpr std::chrono::nanoseconds HANG_LIMIT = std::chrono::seconds{1};

    GuestWaitDeadline(const HostCompileClock& clock_, std::chrono::nanoseconds timeout)
        : clock{clock_}, extends{timeout >= HANG_LIMIT}, credited{clock_.Elapsed()} {}

    [[nodiscard]] std::chrono::nanoseconds Extension() {
        if (!extends) {
            return {};
        }
        const std::chrono::nanoseconds now = clock.Elapsed();
        if (now <= credited) {
            return {};
        }
        const std::chrono::nanoseconds grown = now - credited;
        credited = now;
        return grown;
    }

private:
    const HostCompileClock& clock;
    bool extends;
    std::chrono::nanoseconds credited;
};

}
