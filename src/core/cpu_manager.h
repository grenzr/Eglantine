// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <thread>

#include "common/fiber.h"
#include "common/polyfill_thread.h"
#include "common/thread.h"
#include "core/hardware_properties.h"

namespace Kernel {
class KernelCore;
}

namespace Common {
class Event;
class Fiber;
}

namespace Core {

class LateFrameWatch;
class System;

class CpuManager {
public:
    explicit CpuManager(System& system_);
    CpuManager(const CpuManager&) = delete;
    CpuManager(CpuManager&&) = delete;

    ~CpuManager();

    CpuManager& operator=(const CpuManager&) = delete;
    CpuManager& operator=(CpuManager&&) = delete;

    void OnGpuReady() {
        gpu_barrier->Sync();
    }

    void Initialize();
    void Shutdown();

    [[nodiscard]] bool HasHostThreads() const {
        return core_data.front().host_thread.joinable();
    }

    std::function<void()> GetGuestActivateFunc(Kernel::KernelCore& kernel) {
        return [this, &kernel] { GuestActivate(kernel); };
    }
    std::function<void()> GetGuestThreadFunc(Kernel::KernelCore& kernel) {
        return [this, &kernel] { RunGuestThread(kernel); };
    }
    std::function<void()> GetIdleThreadStartFunc(Kernel::KernelCore& kernel) {
        return [this, &kernel] { RunIdleThread(kernel); };
    }
    std::function<void()> GetShutdownThreadStartFunc(Kernel::KernelCore& kernel) {
        return [this, &kernel] { ShutdownThread(kernel); };
    }

private:
    void RunGuestThread(Kernel::KernelCore& kernel);
    void RunIdleThread(Kernel::KernelCore& kernel);

    void GuestActivate(Kernel::KernelCore& kernel);
    void HandleInterrupt(Kernel::KernelCore& kernel);
    void ShutdownThread(Kernel::KernelCore& kernel);
    void RunThread(std::stop_token stop_token, std::size_t core);
    void SettleHeldReplies(Kernel::KernelCore& kernel);

    static constexpr std::size_t max_cycle_runs = 5;

    std::optional<Common::Barrier> gpu_barrier{};
    struct CoreData {
        std::shared_ptr<Common::Fiber> host_context;
        std::jthread host_thread;
    };
    std::array<CoreData, Core::Hardware::NUM_CPU_CORES> core_data{};
    std::unique_ptr<LateFrameWatch> late_frame_watch;
    Core::System& system;
};

}
