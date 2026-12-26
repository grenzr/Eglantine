// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_light_lock.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "tests/core/system_test_context.h"

TEST_CASE("A host thread acting as a guest thread waits for a light lock", "[core][kernel]") {
    ScopedSystemTestContext environment;
    Core::System system;
    system.Initialize();
    auto& kernel = system.Kernel();
    Kernel::KThread bootstrap{kernel};
    REQUIRE(Kernel::KThread::InitializeDummyThread(system, &bootstrap, nullptr).IsSuccess());
    kernel.SetCurrentEmuThread(&bootstrap);
    kernel.Initialize();

    Kernel::KThread guest{kernel};
    REQUIRE_FALSE(guest.IsDummyThread());

    Kernel::KLightLock light_lock{kernel};
    const auto owner_is_suspended = [&] {
        return (bootstrap.GetRawState() & Kernel::ThreadState::SuspendFlagMask) !=
               Kernel::ThreadState{};
    };
    std::atomic<bool> acquired{false};
    std::atomic<bool> owned{false};
    light_lock.Lock();
    bootstrap.RequestSuspend(kernel, Kernel::SuspendType::System);
    REQUIRE(owner_is_suspended());
    std::thread host{[&] {
        kernel.SetCurrentEmuThread(&guest);
        light_lock.Lock();
        acquired = true;
        owned = light_lock.IsLockedByCurrentThread();
        if (owned) {
            light_lock.Unlock();
        }
        kernel.SetCurrentEmuThread(nullptr);
    }};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
    while (owner_is_suspended() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    CHECK_FALSE(owner_is_suspended());
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    CHECK_FALSE(acquired);
    light_lock.Unlock();
    CHECK(owner_is_suspended());
    host.join();
    CHECK(owned);
    CHECK_FALSE(light_lock.IsLocked());
    bootstrap.Resume(kernel, Kernel::SuspendType::System);

    system.CoreTiming().ClearPendingEvents();
    kernel.Shutdown();
    kernel.SetCurrentEmuThread(nullptr);
    kernel.UnregisterKernelObject(&guest);
    kernel.UnregisterKernelObject(&bootstrap);
}
