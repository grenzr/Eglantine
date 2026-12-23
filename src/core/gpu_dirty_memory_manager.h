// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <functional>
#include <limits>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "core/device_memory_manager.h"
#include "video_core/nx2_perf.h"

namespace Core {

class GPUDirtyMemoryManager {
public:
    GPUDirtyMemoryManager() : current{default_transform} {
        back_buffer.reserve(256);
        front_buffer.reserve(256);
    }

    ~GPUDirtyMemoryManager() = default;

    void Collect(PAddr address, size_t size) {
        const PAddr begin_address = address;
        const size_t total_size = size;
        while (size != 0) {
            const size_t in_page =
                (std::min)(size, static_cast<size_t>(page_size - (address & page_mask)));
            CollectInPage(address, in_page);
            address += in_page;
            size -= in_page;
        }
        if (total_size == 0) {
            return;
        }
        std::atomic_thread_fence(std::memory_order_seq_cst);
        const u64 first_page = static_cast<u64>(begin_address) >> DEVICE_PAGEBITS;
        const u64 last_page =
            static_cast<u64>(begin_address + total_size - 1) >> DEVICE_PAGEBITS;
        // Adapted from https://git.eden-emu.dev/eden-emu/eden/pulls/4996
        for (u64 page = readback_page.load(std::memory_order_acquire);
             page != NO_READBACK && page >= first_page && page <= last_page;
             page = readback_page.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
    }

    void BeginReadback(PAddr address) {
        readback_page.store(static_cast<u64>(address) >> DEVICE_PAGEBITS,
                            std::memory_order_relaxed);
    }

    void EndReadback() {
        readback_page.store(NO_READBACK, std::memory_order_release);
    }

    [[nodiscard]] u64 Generation() const {
        return generation.load(std::memory_order_acquire);
    }

    void ForEachPending(const std::function<void(PAddr, size_t)>& callback) {
        std::vector<TransformAddress> pending;
        {
            std::scoped_lock lk(guard);
            pending = back_buffer;
            pending.insert(pending.end(), front_buffer.begin(), front_buffer.end());
            const TransformAddress t = current.load(std::memory_order_acquire);
            if (IsValid(t.address)) {
                pending.push_back(t);
            }
        }
        for (const auto& transform : pending) {
            ForEachRun(transform, callback);
        }
    }

    [[nodiscard]] bool MayHavePending() const {
        return current.load(std::memory_order_acquire).mask != 0;
    }

    void Gather(std::function<void(PAddr, size_t)>& callback) {
        if (VideoCommon::Nx2Perf::On(VideoCommon::Nx2Perf::Opt::DirtyGatherFast) &&
            !IsValid(current.load(std::memory_order_acquire).address)) {
            return;
        }
        std::scoped_lock gather_lk(gather_guard);
        {
            std::scoped_lock lk(guard);
            if (!front_buffer.empty()) {
                front_buffer.clear();
                generation.fetch_add(1, std::memory_order_release);
            }
            TransformAddress t = current.exchange(default_transform, std::memory_order_relaxed);
            front_buffer.swap(back_buffer);
            if (IsValid(t.address)) {
                front_buffer.emplace_back(t);
            }
        }
        for (auto& transform : front_buffer) {
            ForEachRun(transform, callback);
        }
    }

    void ClearGathered() {
        std::scoped_lock gather_lk(gather_guard);
        std::scoped_lock lk(guard);
        if (!front_buffer.empty()) {
            front_buffer.clear();
            generation.fetch_add(1, std::memory_order_release);
        }
    }

private:
    struct alignas(8) TransformAddress {
        u32 address;
        u32 mask;
    };

    void CollectInPage(PAddr address, size_t size) {
        TransformAddress t = BuildTransform(address, size);
        TransformAddress tmp, original;
        do {
            tmp = current.load(std::memory_order_acquire);
            original = tmp;
            if (tmp.address != t.address) {
                if (IsValid(tmp.address)) {
                    std::scoped_lock lk(guard);
                    back_buffer.emplace_back(tmp);
                    current.exchange(t, std::memory_order_relaxed);
                    generation.fetch_add(1, std::memory_order_release);
                    return;
                }
                tmp.address = t.address;
                tmp.mask = 0;
            }
            if ((tmp.mask | t.mask) == tmp.mask) {
                return;
            }
            tmp.mask |= t.mask;
        } while (!current.compare_exchange_weak(original, tmp, std::memory_order_release,
                                                std::memory_order_relaxed));
        generation.fetch_add(1, std::memory_order_release);
    }

    template <typename Func>
    static void ForEachRun(const TransformAddress& transform, Func&& callback) {
        size_t offset = 0;
        u64 mask = transform.mask;
        while (mask != 0) {
            const size_t empty_bits = std::countr_zero(mask);
            offset += empty_bits << align_bits;
            mask = mask >> empty_bits;
            const size_t continuous_bits = std::countr_one(mask);
            callback((static_cast<PAddr>(transform.address) << page_bits) + offset,
                     continuous_bits << align_bits);
            mask = continuous_bits < align_size ? (mask >> continuous_bits) : 0;
            offset += continuous_bits << align_bits;
        }
    }

    constexpr static size_t page_bits = DEVICE_PAGEBITS - 1;
    constexpr static size_t page_size = 1ULL << page_bits;
    constexpr static size_t page_mask = page_size - 1;

    constexpr static size_t align_bits = 6U;
    constexpr static size_t align_size = 1U << align_bits;
    constexpr static size_t align_mask = align_size - 1;
    constexpr static TransformAddress default_transform = {.address = ~0U, .mask = 0U};
    constexpr static u64 NO_READBACK = std::numeric_limits<u64>::max();

    bool IsValid(PAddr address) {
        return address < (1ULL << 39);
    }

    template <typename T>
    T CreateMask(size_t top_bit, size_t minor_bit) {
        T mask = ~T(0);
        mask <<= (sizeof(T) * 8 - top_bit);
        mask >>= (sizeof(T) * 8 - top_bit);
        mask >>= minor_bit;
        mask <<= minor_bit;
        return mask;
    }

    TransformAddress BuildTransform(PAddr address, size_t size) {
        const size_t minor_address = address & page_mask;
        const size_t minor_bit = minor_address >> align_bits;
        const size_t top_bit = (minor_address + size + align_mask) >> align_bits;
        TransformAddress result{};
        result.address = static_cast<u32>(address >> page_bits);
        result.mask = CreateMask<u32>(top_bit, minor_bit);
        return result;
    }

    std::atomic<TransformAddress> current{};
    std::atomic<u64> generation{};
    std::atomic<u64> readback_page{NO_READBACK};
    std::mutex guard;
    std::mutex gather_guard;
    std::vector<TransformAddress> back_buffer;
    std::vector<TransformAddress> front_buffer;
};

}
