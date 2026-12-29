// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <vector>

#include "common/common_types.h"
#include "video_core/renderer_vulkan/nvn/nvn_draw_plan.h"

namespace Vulkan::Nvn {

class ImageCheckRepeats {
public:
    static constexpr u64 SAMPLE_EVERY = 8;
    static constexpr size_t ENTRIES = 1024;

    enum class Result : u32 {
        NotSampled,
        SamePass,
        OtherPass,
        Changed,
        NewSet,
        Written,
    };

    [[nodiscard]] static constexpr u64 Mix(u64 hash, u64 value) noexcept {
        hash = (hash ^ value) * 0xff51afd7ed558ccdull;
        return hash ^ (hash >> 32);
    }

    [[nodiscard]] static u64 HashOf(const DrawPlan& plan, u64 submission) {
        u64 hash = Mix(0x9E3779B97F4A7C15ull, submission);
        for (const DrawPlan::ImageUse& use : plan.images) {
            hash = Mix(hash, reinterpret_cast<uintptr_t>(use.storage));
            hash = Mix(hash, static_cast<u64>(use.layout) << 32 | static_cast<u32>(use.view_format));
        }
        return hash;
    }

    void EndPass() noexcept {
        ++pass;
    }

    template <typename StateOf>
    [[nodiscard]] Result Compare(const DrawPlan& plan, u64 submission, StateOf&& state_of) {
        current = nullptr;
        if (plan.images.empty()) {
            return Result::NotSampled;
        }
        const u64 hash = HashOf(plan, submission);
        if (hash % SAMPLE_EVERY != 0) {
            return Result::NotSampled;
        }
        for (const DrawPlan::ImageUse& use : plan.images) {
            if (use.write || use.is_storage_image || !use.sample_only) {
                return Result::Written;
            }
        }
        if (entries.empty()) {
            entries.resize(ENTRIES);
        }
        current = &entries[(hash / SAMPLE_EVERY) % ENTRIES];
        const Result result = current->hash != hash                   ? Result::NewSet
                              : current->state != State(plan, state_of) ? Result::Changed
                              : current->pass != pass                 ? Result::OtherPass
                                                                      : Result::SamePass;
        current->hash = hash;
        return result;
    }

    template <typename StateOf>
    void Keep(const DrawPlan& plan, StateOf&& state_of) {
        if (current != nullptr) {
            current->state = State(plan, state_of);
            current->pass = pass;
            current = nullptr;
        }
    }

private:
    struct Entry {
        u64 hash{};
        u64 state{};
        u64 pass{};
    };

    template <typename StateOf>
    [[nodiscard]] static u64 State(const DrawPlan& plan, StateOf&& state_of) {
        u64 state = plan.images.size();
        for (const DrawPlan::ImageUse& use : plan.images) {
            state = Mix(state, state_of(*use.storage));
        }
        return state;
    }

    std::vector<Entry> entries;
    Entry* current{};
    u64 pass{1};
};

}
