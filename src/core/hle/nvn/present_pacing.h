// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <span>
#include <string_view>

#include "common/common_types.h"

namespace Core::NvnHle {

[[nodiscard]] constexpr s32 AdaptivePresentInterval(s32 requested, bool mkw_adaptive,
                                                    bool video) noexcept {
    return mkw_adaptive && !video && requested == 2 ? 1 : requested;
}

inline constexpr u32 ConsoleDisplayHz = 60;

[[nodiscard]] constexpr u32 EmulatedDisplayHz(u32 frame_rate_cap, s32 present_interval,
                                              bool fixed_step, bool video,
                                              u32 console_hz = ConsoleDisplayHz) noexcept {
    if (fixed_step || video || present_interval != 1 || console_hz < ConsoleDisplayHz) {
        return console_hz;
    }
    return std::max(frame_rate_cap, console_hz);
}

[[nodiscard]] constexpr u64 DisplayPeriodNs(u32 display_hz) noexcept {
    return (1'000'000'000ULL + display_hz / 2) / display_hz;
}

struct PresentPaceInputs {
    s32 present_interval{1};
    u32 display_hz{ConsoleDisplayHz};
    u32 frame_rate_cap{};
    bool use_speed_limit{true};
    u32 speed_limit_percent{100};
    bool video_framerate{};
    bool immediate_vsync{};
};

enum class PaceMode {
    None,
    Interval,
};

struct PacePlan {
    PaceMode mode{PaceMode::None};
    std::chrono::nanoseconds interval{};
};

[[nodiscard]] constexpr PacePlan PlanPresentPacing(const PresentPaceInputs& in) noexcept {
    const bool limited = in.use_speed_limit && in.speed_limit_percent != 0;
    if (!in.video_framerate) {
        if (in.frame_rate_cap == 0 || !limited) {
            return {PaceMode::None, {}};
        }
    }
    const s64 percent = in.video_framerate ? 100 : in.speed_limit_percent;
    const s64 swap = std::clamp<s64>(in.present_interval, 1, 4);
    s64 ns = 100'000'000'000LL * swap / in.display_hz / percent;
    if (in.frame_rate_cap != 0) {
        ns = std::max<s64>(ns, 100'000'000'000LL / in.frame_rate_cap / percent);
    }
    return {PaceMode::Interval, std::chrono::nanoseconds{ns}};
}

[[nodiscard]] constexpr u64 ScaledDisplayPeriodNs(u64 period_ns,
                                                  const PresentPaceInputs& in) noexcept {
    if (in.video_framerate || !in.use_speed_limit || in.speed_limit_percent == 0) {
        return period_ns;
    }
    return period_ns * 100 / in.speed_limit_percent;
}

[[nodiscard]] constexpr u64 WindowSlotPeriodNs(const PresentPaceInputs& in) noexcept {
    if (in.immediate_vsync && !in.use_speed_limit && in.frame_rate_cap == 0 &&
        !in.video_framerate) {
        return 0;
    }
    return ScaledDisplayPeriodNs(
        DisplayPeriodNs(in.display_hz) * static_cast<u64>(std::max(in.present_interval, 0)), in);
}

inline constexpr u64 SlotOnDisplay = ~u64{0};

inline constexpr u32 WindowLeadSteps = 16;

[[nodiscard]] constexpr u64 ExtraLeadAfterSwitch(u64 last_lead_ns, u64 period_ns, u32 old_active,
                                                 u32 new_active) noexcept {
    if (new_active == 0 || new_active >= old_active) {
        return 0;
    }
    const u64 own_ns = (new_active - 1) * period_ns;
    return std::min(last_lead_ns - std::min(last_lead_ns, own_ns),
                    (old_active - new_active) * period_ns);
}

[[nodiscard]] constexpr u64 WindowLeadAfterPresent(u64 extra_lead_ns, u64 period_ns) noexcept {
    return extra_lead_ns - std::min(extra_lead_ns, std::max<u64>(period_ns / WindowLeadSteps, 1));
}

[[nodiscard]] constexpr u64 ReleaseWithExtraLead(u64 release_ns, u64 last_display_ns,
                                                 u64 period_ns, u32 active_count,
                                                 u64 extra_lead_ns) noexcept {
    if (extra_lead_ns == 0 || active_count == 0) {
        return release_ns;
    }
    const u64 newest_ns = last_display_ns + period_ns;
    const u64 lead_ns = (active_count - 1) * period_ns + extra_lead_ns;
    return std::min(release_ns, newest_ns - std::min(newest_ns, lead_ns));
}

[[nodiscard]] constexpr u64 ReleaseWithinLead(u64 release_ns, u64 last_display_ns, u64 period_ns,
                                              u32 active_count) noexcept {
    if (active_count == 0) {
        return release_ns;
    }
    const u64 newest_ns = last_display_ns + period_ns;
    return std::max(release_ns,
                    newest_ns - std::min(newest_ns, (active_count - 1) * period_ns));
}

struct WindowSlotRelease {
    bool acquired{};
    u64 seq{};
    u64 release_ns{};
};

struct WindowSlotChoice {
    int slot{-1};
    u64 wait_ns{~u64{0}};
};

[[nodiscard]] constexpr bool WindowSlotReleased(const WindowSlotRelease& slot, u64 completed_seq,
                                                u64 now_ns) noexcept {
    return slot.seq <= completed_seq && slot.release_ns <= now_ns;
}

[[nodiscard]] constexpr WindowSlotChoice ChooseWindowSlot(std::span<const WindowSlotRelease> slots,
                                                          u64 completed_seq, u64 now_ns,
                                                          bool sync_waits_for_release) noexcept {
    WindowSlotChoice choice;
    u64 best_seq = 0;
    for (size_t i = 0; i < slots.size(); ++i) {
        const WindowSlotRelease& slot = slots[i];
        if (slot.acquired) {
            continue;
        }
        const bool usable = sync_waits_for_release
                                ? slot.release_ns != SlotOnDisplay
                                : WindowSlotReleased(slot, completed_seq, now_ns);
        if (!usable) {
            if (slot.seq <= completed_seq && slot.release_ns != SlotOnDisplay) {
                choice.wait_ns = std::min(choice.wait_ns, slot.release_ns - now_ns);
            }
            continue;
        }
        if (choice.slot < 0 || slot.seq < best_seq) {
            choice.slot = static_cast<int>(i);
            best_seq = slot.seq;
        }
    }
    return choice;
}

class PresentDepthLimit {
public:
    static constexpr u32 MaxDepth = 7;

    explicit constexpr PresentDepthLimit(u32 max_unfinished) noexcept
        : limit{std::min(max_unfinished, MaxDepth)} {}

    [[nodiscard]] constexpr u32 Limit() const noexcept {
        return limit;
    }

    [[nodiscard]] constexpr u64 OnPresent(u64 seq) noexcept {
        ring[count % ring.size()] = seq;
        ++count;
        if (count <= limit) {
            return 0;
        }
        return ring[(count - 1 - limit) % ring.size()];
    }

private:
    u32 limit;
    u64 count{};
    std::array<u64, MaxDepth + 1> ring{};
};

[[nodiscard]] inline std::optional<u32> ParseMaxFramesInFlight(const char* value) noexcept {
    if (value == nullptr) {
        return 1;
    }
    if (std::string_view{value} == "self") {
        return 0;
    }
    if (std::string_view{value} == "off") {
        return std::nullopt;
    }
    if (*value < '0' || *value > '9') {
        return std::nullopt;
    }
    char* end = nullptr;
    const unsigned long n = std::strtoul(value, &end, 10);
    if (*end != '\0' || n == 0) {
        return std::nullopt;
    }
    return static_cast<u32>(std::min<unsigned long>(n, PresentDepthLimit::MaxDepth));
}

}
