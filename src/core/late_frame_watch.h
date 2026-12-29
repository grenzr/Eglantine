// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "common/common_types.h"
#include "common/polyfill_thread.h"
#include "common/thread_cpu_clock.h"
#include "core/hardware_properties.h"

namespace Core {

class System;

struct LateFrameSample {
    struct Core {
        std::optional<Common::ThreadClock> clock;
        u64 thread_id{};
        s32 priority{};
        std::optional<u32> svc;
        bool idle{true};
    };

    u64 now_ns{};
    std::array<Core, Hardware::NUM_CPU_CORES> cores{};
};

class LateFrame {
public:
    static constexpr u64 LateNs = 100'000'000;
    static constexpr u64 IntervalNs = 50'000'000;
    static constexpr u32 MaxSamples = 20;

    enum class Step {
        Wait,
        Sample,
        Report,
    };

    [[nodiscard]] Step Next(u64 present, u64 last_present_ns, u64 now_ns);
    void Add(const LateFrameSample& sample);
    [[nodiscard]] std::string Take();

private:
    struct Seen {
        u64 thread_id{};
        s32 priority{};
        std::optional<u32> svc;
        bool idle{};
        u32 samples{};
    };

    u64 watched_present{};
    u64 present_ns{};
    u32 samples{};
    bool reported{};
    LateFrameSample first{};
    LateFrameSample last{};
    std::array<std::vector<Seen>, Hardware::NUM_CPU_CORES> seen{};
};

class LateFrameWatch {
public:
    explicit LateFrameWatch(System& system);
    ~LateFrameWatch();
    LateFrameWatch(const LateFrameWatch&) = delete;
    LateFrameWatch& operator=(const LateFrameWatch&) = delete;

    void RegisterCurrentThread(std::size_t core);

private:
    struct CoreThreads;

    void Run(std::stop_token stop);
    [[nodiscard]] LateFrameSample Read() const;

    System& system;
    std::unique_ptr<CoreThreads> threads;
    std::jthread worker;
};

}
