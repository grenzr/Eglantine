// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "common/common_types.h"

enum class PerfGpuSource {
    None,
    Timestamps,
    Driver,
    Device,
    SystemCounter,
};

struct PerfGpuLoad {
    std::optional<double> percent;
    PerfGpuSource source = PerfGpuSource::None;
    bool shared = false;

    [[nodiscard]] bool UpperBound() const {
        return source == PerfGpuSource::SystemCounter;
    }
    [[nodiscard]] bool IncludesOthers() const {
        return shared || source == PerfGpuSource::Device;
    }
};

[[nodiscard]] constexpr std::string_view PerfGpuSourceName(PerfGpuSource source) {
    switch (source) {
    case PerfGpuSource::Timestamps:
        return "time stamps";
    case PerfGpuSource::Driver:
        return "driver, this program";
    case PerfGpuSource::Device:
        return "driver, whole GPU";
    case PerfGpuSource::SystemCounter:
        return "Windows counter, upper bound";
    case PerfGpuSource::None:
        break;
    }
    return "none";
}

class PerfBusyWindow {
public:
    static constexpr double Seconds = 1.0;

    [[nodiscard]] std::optional<double> Add(double now, u64 total_busy_ns) {
        if (!samples.empty() && total_busy_ns < samples.back().busy_ns) {
            samples.clear();
        }
        samples.push_back({now, total_busy_ns});
        while (samples.size() > 2 && now - samples[1].time >= Seconds) {
            samples.pop_front();
        }
        const Sample& first = samples.front();
        if (now <= first.time || total_busy_ns == first.busy_ns) {
            return std::nullopt;
        }
        const double busy = static_cast<double>(total_busy_ns - first.busy_ns) / 1e9;
        return std::min(100.0, 100.0 * busy / (now - first.time));
    }

private:
    struct Sample {
        double time;
        u64 busy_ns;
    };
    std::deque<Sample> samples;
};

struct PerfProcessShare {
    unsigned pid;
    unsigned percent;
};

struct PerfDeviceShare {
    std::optional<double> own;
    double others = 0.0;
};

[[nodiscard]] inline PerfDeviceShare SplitProcessShares(std::span<const PerfProcessShare> samples,
                                                        unsigned pid) {
    double own = 0.0;
    size_t own_samples = 0;
    std::vector<std::pair<unsigned, std::pair<double, size_t>>> rest;
    for (const PerfProcessShare& sample : samples) {
        if (sample.pid == pid) {
            own += sample.percent;
            ++own_samples;
            continue;
        }
        const auto it = std::ranges::find(rest, sample.pid, [](const auto& e) { return e.first; });
        auto& total = it != rest.end() ? it->second
                                       : rest.emplace_back(sample.pid, std::pair{0.0, 0}).second;
        total.first += sample.percent;
        ++total.second;
    }
    PerfDeviceShare share;
    if (own_samples != 0) {
        share.own = std::min(100.0, own / static_cast<double>(own_samples));
    }
    for (const auto& [other, total] : rest) {
        share.others += total.first / static_cast<double>(total.second);
    }
    share.others = std::min(100.0, share.others);
    return share;
}

template <typename T>
class PerfHeldValue {
public:
    static constexpr double Seconds = 1.0;

    [[nodiscard]] T Update(double now, T value, bool valid) {
        if (valid) {
            held = value;
            time = now;
        } else if (!time || now - *time > Seconds) {
            held = {};
        }
        return held;
    }

private:
    T held{};
    std::optional<double> time;
};

[[nodiscard]] inline std::vector<double> PerfFrameTail(const std::vector<double>& frames,
                                                       double span_ms) {
    double sum = 0.0;
    size_t first = frames.size();
    while (first > 0 && (first == frames.size() || sum + frames[first - 1] <= span_ms)) {
        sum += frames[--first];
    }
    return {frames.begin() + static_cast<std::ptrdiff_t>(first), frames.end()};
}

[[nodiscard]] inline double PerfFrameRate(const std::vector<double>& frames, double span_ms) {
    double sum = 0.0;
    double count = 0.0;
    for (size_t i = frames.size(); i > 0 && sum < span_ms; --i) {
        const double ms = frames[i - 1];
        const double part = sum + ms <= span_ms ? 1.0 : (span_ms - sum) / ms;
        count += part;
        sum += ms * part;
    }
    return sum > 0.0 ? 1000.0 * count / sum : 0.0;
}

enum class PerfLimit {
    SteadyCap,
    Gpu,
    SharedGpu,
    Thread,
    Waiting,
};

struct PerfLimitInput {
    double median_ms = 0.0;
    double fps = 0.0;
    bool thread_saturated = false;
    PerfGpuLoad gpu;
};

[[nodiscard]] inline PerfLimit FindPerfLimit(const PerfLimitInput& in) {
    constexpr double PeriodMs = 1000.0 / 60.0;
    constexpr double GpuLimit = 90.0;
    const bool gpu_full =
        in.gpu.percent && !in.gpu.UpperBound() && *in.gpu.percent >= GpuLimit;
    if (in.median_ms > 0 && !in.thread_saturated && !gpu_full) {
        const double periods = std::round(in.median_ms / PeriodMs);
        if (periods >= 1 && periods <= 4 &&
            std::abs(in.median_ms - periods * PeriodMs) < 0.05 * periods * PeriodMs &&
            in.fps >= 0.95 * 1000.0 / (periods * PeriodMs)) {
            return PerfLimit::SteadyCap;
        }
    }
    if (gpu_full) {
        return in.gpu.IncludesOthers() ? PerfLimit::SharedGpu : PerfLimit::Gpu;
    }
    return in.thread_saturated ? PerfLimit::Thread : PerfLimit::Waiting;
}
