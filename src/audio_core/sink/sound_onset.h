// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include <fmt/format.h>

#include "audio_core/common/common.h"
#include "common/common_types.h"

namespace AudioCore::Sink {

class VoiceStarts {
public:
    using Clock = std::chrono::steady_clock;

    static VoiceStarts& Instance() {
        static VoiceStarts starts;
        return starts;
    }

    void Add(Clock::time_point time) {
        std::scoped_lock lock{mutex};
        if (used != 0) {
            auto& last = starts[(next + Capacity - 1) % Capacity];
            if (time - last.time < SameStart) {
                ++last.voices;
                return;
            }
        }
        starts[next] = {time, 1};
        next = (next + 1) % Capacity;
        used = std::min(used + 1, Capacity);
    }

    std::string Describe(Clock::time_point now) const {
        std::scoped_lock lock{mutex};
        std::string text;
        for (std::size_t i = 0; i < used; ++i) {
            const auto& start = starts[(next + Capacity - used + i) % Capacity];
            if (now - start.time > Window) {
                continue;
            }
            text += fmt::format(
                "{}{} at -{} ms", text.empty() ? "" : ", ", start.voices,
                std::chrono::duration_cast<std::chrono::milliseconds>(now - start.time).count());
        }
        return text.empty() ? "none" : text;
    }

private:
    struct Start {
        Clock::time_point time;
        u32 voices;
    };

    static constexpr std::size_t Capacity = 8;
    static constexpr std::chrono::milliseconds SameStart{5};
    static constexpr std::chrono::seconds Window{10};

    mutable std::mutex mutex;
    std::array<Start, Capacity> starts{};
    std::size_t next{};
    std::size_t used{};
};

class SoundGaps {
public:
    using Clock = std::chrono::steady_clock;

    struct Entry {
        u64 device_gaps;
        u64 device_frames;
        u64 voice_gaps;
    };

    static SoundGaps& Instance() {
        static SoundGaps gaps;
        return gaps;
    }

    void AddDevice(u64 frames) {
        device_gaps.fetch_add(1, std::memory_order_relaxed);
        device_frames.fetch_add(frames, std::memory_order_relaxed);
    }

    void AddVoice() {
        voice_gaps.fetch_add(1, std::memory_order_relaxed);
    }

    std::optional<Entry> Take(Clock::time_point now) {
        if (device_gaps.load(std::memory_order_relaxed) == 0 &&
            voice_gaps.load(std::memory_order_relaxed) == 0) {
            return std::nullopt;
        }
        std::scoped_lock lock{mutex};
        if (taken_at && now - *taken_at < Interval) {
            return std::nullopt;
        }
        taken_at = now;
        return Entry{device_gaps.exchange(0, std::memory_order_relaxed),
                     device_frames.exchange(0, std::memory_order_relaxed),
                     voice_gaps.exchange(0, std::memory_order_relaxed)};
    }

private:
    static constexpr std::chrono::seconds Interval{1};

    std::atomic<u64> device_gaps{};
    std::atomic<u64> device_frames{};
    std::atomic<u64> voice_gaps{};
    std::mutex mutex;
    std::optional<Clock::time_point> taken_at;
};

struct HeldVoices {
    u32 dropped{};
    u32 unmapped{};

    bool operator==(const HeldVoices&) const = default;
};

class HeldVoiceReport {
public:
    using Clock = std::chrono::steady_clock;

    struct Entry {
        HeldVoices voices;
        std::chrono::milliseconds age;
    };

    std::optional<Entry> Add(HeldVoices voices, Clock::time_point now) {
        if (voices != reported && !changed_at) {
            changed_at = now;
        }
        most.dropped = std::max(most.dropped, voices.dropped);
        most.unmapped = std::max(most.unmapped, voices.unmapped);
        if (reported_at && now - *reported_at < Interval) {
            return std::nullopt;
        }
        const HeldVoices seen = std::exchange(most, {});
        const auto first = std::exchange(changed_at, std::nullopt);
        if (seen == reported) {
            return std::nullopt;
        }
        reported = seen;
        reported_at = now;
        return Entry{seen, std::chrono::duration_cast<std::chrono::milliseconds>(
                               now - first.value_or(now))};
    }

private:
    static constexpr std::chrono::seconds Interval{1};

    HeldVoices reported;
    HeldVoices most;
    std::optional<Clock::time_point> reported_at;
    std::optional<Clock::time_point> changed_at;
};

class UpdateGap {
public:
    using Clock = std::chrono::steady_clock;

    bool Rendered(Clock::time_point now) {
        if (!last_update || late || now - *last_update < Late) {
            return false;
        }
        late = true;
        return true;
    }

    std::optional<std::chrono::milliseconds> Updated(Clock::time_point now) {
        const auto previous = std::exchange(last_update, now);
        if (!std::exchange(late, false)) {
            return std::nullopt;
        }
        return std::chrono::duration_cast<std::chrono::milliseconds>(now - *previous);
    }

    void Reset() {
        last_update.reset();
        late = false;
    }

private:
    static constexpr std::chrono::milliseconds Late{100};

    std::optional<Clock::time_point> last_update;
    bool late{};
};

class SoundOnset {
public:
    std::optional<u64> Add(std::span<const s16> samples, u64 frames) {
        const bool audible = std::ranges::any_of(
            samples, [](s16 sample) { return std::abs(static_cast<s32>(sample)) > Threshold; });
        if (!audible) {
            silent_frames += frames;
            return std::nullopt;
        }
        const u64 silent_ms = silent_frames * 1000 / TargetSampleRate;
        silent_frames = 0;
        if (silent_ms < MinimumSilenceMs) {
            return std::nullopt;
        }
        return silent_ms;
    }

private:
    static constexpr s32 Threshold = 16;
    static constexpr u64 MinimumSilenceMs = 500;

    u64 silent_frames{};
};

}
