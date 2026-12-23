// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/gpu_dirty_memory_manager.h"

namespace {
std::vector<std::pair<PAddr, size_t>> PendingSnapshot(Core::GPUDirtyMemoryManager& manager) {
    std::vector<std::pair<PAddr, size_t>> runs;
    std::function<void(PAddr, size_t)> callback{
        [&runs](PAddr address, size_t size) { runs.emplace_back(address, size); }};
    manager.ForEachPending(callback);
    return runs;
}
std::vector<std::pair<PAddr, size_t>> GatherAll(Core::GPUDirtyMemoryManager& manager) {
    std::vector<std::pair<PAddr, size_t>> runs;
    std::function<void(PAddr, size_t)> callback{
        [&runs](PAddr address, size_t size) { runs.emplace_back(address, size); }};
    manager.Gather(callback);
    return runs;
}
}

TEST_CASE("GPUDirtyMemoryManager gathers nothing until a write and every write after one",
          "[core][gpu_dirty_memory]") {
    Core::GPUDirtyMemoryManager manager;
    CHECK(GatherAll(manager).empty());
    CHECK(GatherAll(manager).empty());

    manager.Collect(0x10000, 4);
    auto runs = GatherAll(manager);
    REQUIRE(runs.size() == 1);
    CHECK(runs[0].first == 0x10000);
    CHECK(runs[0].second == 64);
    CHECK(GatherAll(manager).empty());

    manager.Collect(0x20000, 128);
    manager.Collect(0x40040, 8);
    runs = GatherAll(manager);
    REQUIRE(runs.size() == 2);
    CHECK(runs[0] == std::pair<PAddr, size_t>{0x20000, 128});
    CHECK(runs[1] == std::pair<PAddr, size_t>{0x40040, 64});
    CHECK(GatherAll(manager).empty());
}

TEST_CASE("GPUDirtyMemoryManager readback waits for a write reported during the copy",
          "[core][gpu_dirty_memory]") {
    Core::GPUDirtyMemoryManager manager;
    constexpr PAddr page = 0x10000;
    std::array<u8, 64> memory{};
    const std::array<u8, 64> gpu_result{};

    manager.BeginReadback(page);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const auto snapshot = PendingSnapshot(manager);
    CHECK(snapshot.empty());

    std::atomic<bool> stored{false};
    std::thread writer([&] {
        manager.Collect(page, 8);
        memory[5] = 0x5A;
        stored.store(true, std::memory_order_release);
    });

    while (manager.Generation() == 0) {
        std::this_thread::yield();
    }
    for (int spin = 0; spin < 64; ++spin) {
        std::this_thread::yield();
    }
    CHECK_FALSE(stored.load(std::memory_order_acquire));

    for (size_t i = 0; i < 8; ++i) {
        const bool protected_by_snapshot = std::any_of(
            snapshot.begin(), snapshot.end(), [&](const auto& run) {
                return page + i >= run.first && page + i < run.first + run.second;
            });
        if (!protected_by_snapshot) {
            memory[i] = gpu_result[i];
        }
    }
    CHECK(memory[5] == 0);
    manager.EndReadback();
    writer.join();
    CHECK(stored.load(std::memory_order_acquire));
    CHECK(memory[5] == 0x5A);
}

TEST_CASE("GPUDirtyMemoryManager readback sees a write reported before it begins",
          "[core][gpu_dirty_memory]") {
    Core::GPUDirtyMemoryManager manager;
    constexpr PAddr page = 0x18000;
    std::array<u8, 64> memory{};
    const std::array<u8, 64> gpu_result{};

    manager.Collect(page, 8);
    memory[5] = 0x5A;
    manager.BeginReadback(page);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const auto snapshot = PendingSnapshot(manager);
    for (size_t i = 0; i < 8; ++i) {
        const bool protected_by_snapshot = std::any_of(
            snapshot.begin(), snapshot.end(), [&](const auto& run) {
                return page + i >= run.first && page + i < run.first + run.second;
            });
        if (!protected_by_snapshot) {
            memory[i] = gpu_result[i];
        }
    }
    manager.EndReadback();
    CHECK(memory[5] == 0x5A);
}

TEST_CASE("GPUDirtyMemoryManager readback protocol stress loses no writes",
          "[core][gpu_dirty_memory]") {
    Core::GPUDirtyMemoryManager manager;
    constexpr PAddr page = 0x20000;
    std::array<u8, 64> memory{};
    std::atomic<u32> go{};
    std::atomic<u32> writer_done{};
    constexpr u32 rounds = 10000;
    u64 lost = 0;
    std::thread writer([&] {
        for (u32 i = 0; i < rounds; ++i) {
            while (go.load(std::memory_order_acquire) != i + 1) {
                std::this_thread::yield();
            }
            manager.Collect(page, 8);
            memory[5] = 0x5A;
            writer_done.store(i + 1, std::memory_order_release);
        }
    });
    for (u32 i = 0; i < rounds; ++i) {
        if (i != 0) {
            while (writer_done.load(std::memory_order_acquire) != i) {
                std::this_thread::yield();
            }
            std::function<void(PAddr, size_t)> callback = [](PAddr, size_t) {};
            manager.Gather(callback);
            manager.ClearGathered();
            memory[5] = 0;
        }
        manager.BeginReadback(page);
        go.store(i + 1, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        auto snapshot = PendingSnapshot(manager);
        for (int spin = 0; spin < 64; ++spin) {
            std::this_thread::yield();
        }
        for (size_t byte = 0; byte < 8; ++byte) {
            const bool protected_by_snapshot = std::any_of(
                snapshot.begin(), snapshot.end(), [&](const auto& run) {
                    return page + byte >= run.first && page + byte < run.first + run.second;
                });
            if (!protected_by_snapshot) {
                memory[byte] = 0;
            }
        }
        manager.EndReadback();
        while (writer_done.load(std::memory_order_acquire) != i + 1) {
            std::this_thread::yield();
        }
        if (memory[5] != 0x5A) {
            ++lost;
        }
    }
    writer.join();
    INFO("lost writes: " << lost << " of " << rounds);
    REQUIRE(lost == 0);
}

TEST_CASE("GPUDirtyMemoryManager gathered reports stay pending until cleared",
          "[core][gpu_dirty_memory]") {
    Core::GPUDirtyMemoryManager manager;
    constexpr PAddr page = 0x30000;
    manager.Collect(page, 64);
    std::vector<std::pair<PAddr, size_t>> gathered;
    std::function<void(PAddr, size_t)> callback{
        [&gathered](PAddr address, size_t size) { gathered.emplace_back(address, size); }};
    manager.Gather(callback);
    REQUIRE(gathered.size() == 1);
    const auto pending = PendingSnapshot(manager);
    REQUIRE(std::any_of(pending.begin(), pending.end(), [&](const auto& run) {
        return run.first <= page && page + 64 <= run.first + run.second;
    }));
    const u64 generation = manager.Generation();
    manager.ClearGathered();
    CHECK(manager.Generation() != generation);
    CHECK(PendingSnapshot(manager).empty());
}
