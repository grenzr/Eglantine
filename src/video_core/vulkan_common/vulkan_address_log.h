// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class AddressLog {
public:
    static constexpr size_t MAX_RELEASED = 1u << 17;
    static constexpr size_t MAX_FRAMES = 12;
    static constexpr size_t MAX_PRINTED = 24;

    struct Event {
        std::chrono::steady_clock::time_point time{};
        u64 submission{};
        u64 completed{};
        u32 thread{};
        std::array<u64, MAX_FRAMES> frames{};
    };

    struct Object {
        u64 address{};
        u64 size{};
        VkObjectType type{};
        u64 handle{};
        bool internal{};
        bool released{};
        std::string name;
        Event bind;
        Event unbind;
    };

    [[nodiscard]] static bool Enabled();
    [[nodiscard]] static AddressLog& Get();
    [[nodiscard]] static vk::DebugUtilsMessenger CreateMessenger(const vk::Instance& instance);

    void NoteSubmission(u64 sequence) noexcept {
        submission.store(sequence, std::memory_order_relaxed);
    }

    void NoteCompletion(u64 sequence) noexcept {
        completed.store(sequence, std::memory_order_relaxed);
    }

    void Bind(Object object);
    void Release(u64 address, u64 size, u64 handle);

    [[nodiscard]] std::vector<Object> Find(u64 address, u64 precision) const;
    [[nodiscard]] std::vector<Object> Neighbours(u64 address) const;
    [[nodiscard]] std::vector<std::string> Describe(u64 address, u64 precision) const;

private:
    [[nodiscard]] Event Now() const;

    mutable std::mutex mutex;
    std::multimap<u64, Object> live;
    std::deque<Object> released;
    u64 released_total{};
    u64 longest{};
    std::atomic<u64> submission{};
    std::atomic<u64> completed{};
};

}
