// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/frame_stats.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "common/background_writer.h"
#include "common/loading_signal.h"
#include "common/switches.h"
#include "common/logging.h"
#include "common/polyfill_thread.h"
#include "common/thread.h"

#ifdef _WIN32
#include "common/windows/gpu_load.h"
#endif

namespace Common::FrameStats {

namespace {

const char* Env() {
    const char* value = Common::Switch::Get("EDEN_NX2_FRAME_STATS");
    return (value == nullptr || value[0] == '\0' || (value[0] == '0' && value[1] == '\0')) ? nullptr
                                                                                              : value;
}

double NanosecondsPerTick() {
#if defined(__x86_64__) || defined(_M_X64)
    const auto begin = std::chrono::steady_clock::now();
    const u64 first = Detail::Ticks();
    auto now = begin;
    while (now - begin < std::chrono::milliseconds{20}) {
        now = std::chrono::steady_clock::now();
    }
    const u64 last = Detail::Ticks();
    return std::chrono::duration<double, std::nano>(now - begin).count() /
           static_cast<double>(last - first);
#else
    return 1.0;
#endif
}

constexpr size_t CauseCount = static_cast<size_t>(Cause::Count);
constexpr size_t CounterCount = static_cast<size_t>(Counter::Count);
constexpr u32 WindowPresents = 600;

struct State {
    std::mutex mutex;
    bool started{};
    std::chrono::steady_clock::time_point first{};
    std::chrono::steady_clock::time_point last{};
    std::array<u64, CauseCount> last_stall{};
    std::array<u64, CounterCount> last_counters{};
    u64 presents{};
    std::vector<u32> window;
    std::array<u64, CauseCount> slow_ns{};
    std::array<u32, CauseCount> slow_frames{};
    std::array<u64, CauseCount> window_ns{};
    u64 lost_33_us{};
    std::ofstream csv;
    std::optional<BackgroundWriter> csv_writer;
};

constexpr u32 AlwaysOnWindowPresents = 300;

struct AlwaysOnState {
    std::mutex mutex;
    bool started{};
    std::chrono::steady_clock::time_point last{};
    std::array<u64, CauseCount> last_stall{};
    std::array<u64, CauseCount> window_ns{};
    std::vector<u32> window;
    SlowFrameTracker tracker;
};

std::string FormatCauses(const std::array<u64, CauseCount>& ns, double divisor) {
    std::string text;
    for (size_t i = 0; i < CauseCount; ++i) {
        const double ms = static_cast<double>(ns[i]) / 1e6 / divisor;
        if (AlwaysCounted(static_cast<Cause>(i)) && ms >= 0.1) {
            text += fmt::format(" {}={:.1f}", CauseNames[i], ms);
        }
    }
    return text;
}

State& GetState() {
    static State state;
    return state;
}

u32 Percentile(const std::vector<u32>& sorted, double q) {
    if (sorted.empty()) {
        return 0;
    }
    const size_t index = std::min(sorted.size() - 1, static_cast<size_t>(q * (sorted.size() - 1) + 0.5));
    return sorted[index];
}

std::string Summarize(const State& state) {
    std::vector<u32> sorted = state.window;
    std::sort(sorted.begin(), sorted.end());
    u64 sum = 0;
    u32 over_17 = 0, over_33 = 0, over_50 = 0, over_100 = 0;
    for (const u32 dt : sorted) {
        sum += dt;
        over_17 += dt > 16'700;
        over_33 += dt > 33'400;
        over_50 += dt > 50'000;
        over_100 += dt > 100'000;
    }
    std::string causes;
    for (size_t i = 0; i < CauseCount; ++i) {
        if (state.slow_ns[i] >= 1'000'000) {
            causes += fmt::format(" {}={:.0f}ms/{}fr", CauseNames[i], state.slow_ns[i] / 1e6,
                                  state.slow_frames[i]);
        }
    }
    std::string totals;
    for (size_t i = 0; i < CauseCount; ++i) {
        if (state.window_ns[i] >= 1'000'000) {
            totals += fmt::format(" {}={:.0f}", CauseNames[i], state.window_ns[i] / 1e6);
        }
    }
    return fmt::format(
        "[framestats] presents={} window={}: mean {} us, p50 {}, p95 {}, p99 {}, max {} us; "
        ">16.7ms {}, >33ms {}, >50ms {}, >100ms {}; lost over 16.7ms in >33ms frames {:.0f} ms; "
        "cause ms (total in window):{}; cause ms inside >33ms frames (ms/frames):{}",
        state.presents, sorted.size(), sorted.empty() ? 0 : sum / sorted.size(),
        Percentile(sorted, 0.50), Percentile(sorted, 0.95), Percentile(sorted, 0.99),
        sorted.empty() ? 0 : sorted.back(), over_17, over_33, over_50, over_100,
        state.lost_33_us / 1000.0, totals, causes);
}

void FlushWindow(State& state) {
    LOG_INFO(Core, "{}", Summarize(state));
    state.window.clear();
    state.slow_ns.fill(0);
    state.slow_frames.fill(0);
    state.window_ns.fill(0);
    state.lost_33_us = 0;
}

}

namespace Detail {
std::atomic<u64> g_present_count{};
std::atomic<u64> g_last_present_ns{};
std::atomic<bool> g_enabled{};
std::atomic<double> g_ns_per_tick{1.0};
std::array<std::atomic<u64>, CauseCount> g_stall_ns{};
std::array<std::atomic<u64>, CounterCount> g_counters{};
std::atomic<u64> g_present_crop{};
}

namespace {

const Common::Switch::Latch g_enabled_latch{[] {
    const bool enabled = Env() != nullptr;
    if (enabled) {
        static const double ns_per_tick = NanosecondsPerTick();
        Detail::g_ns_per_tick.store(ns_per_tick, std::memory_order_relaxed);
    }
    Detail::g_enabled.store(enabled, std::memory_order_relaxed);
}};

std::array<IdleClock, GuestCores> g_guest_idle{};

std::array<std::atomic<u32>, static_cast<size_t>(GpuGauge::Count)> g_gpu_gauges{};

struct OverlayGpu {
    double sum{};
    double highest{};
    u32 samples{};
    std::string source;
};

std::mutex g_overlay_gpu_mutex;
OverlayGpu g_overlay_gpu;

void SetGpuGauge(GpuGauge gauge, double value) {
    g_gpu_gauges[static_cast<size_t>(gauge)].store(static_cast<u32>(value + 0.5),
                                                   std::memory_order_relaxed);
}

#ifdef _WIN32
constexpr std::chrono::seconds GpuSampleInterval{2};
constexpr u32 GpuSamplesPerLine = 5;

constexpr std::array<const char*, Windows::GPU_ENGINES> GpuEngineNames{"3D", "compute", "copy",
                                                                       "video"};
static_assert(static_cast<size_t>(GpuGauge::ClockMhz) == 2 * Windows::GPU_ENGINES);

std::string TakeOverlayGpu() {
    std::scoped_lock lock{g_overlay_gpu_mutex};
    const OverlayGpu overlay = std::exchange(g_overlay_gpu, {});
    return overlay.samples == 0
               ? "off"
               : fmt::format("{:.0f}% (highest {:.0f}%, from {})", overlay.sum / overlay.samples,
                             overlay.highest, overlay.source);
}

void MonitorGpu(std::stop_token stop) {
    SetCurrentThreadName("GpuLoadMonitor");
    SetCurrentThreadPriority(ThreadPriority::Low);
    Windows::GpuLoadSampler sampler;
    (void)sampler.Sample();
    std::mutex mutex;
    std::condition_variable_any wake;
    Windows::GpuLoad total{};
    u32 samples = 0;
    u64 last_busy = Loading::GpuBusyNs();
    u64 total_busy = 0;
    u64 last_present = Detail::g_present_count.load(std::memory_order_relaxed);
    while (true) {
        {
            std::unique_lock lock{mutex};
            wake.wait_for(lock, stop, GpuSampleInterval, [] { return false; });
        }
        if (stop.stop_requested()) {
            return;
        }
        const u64 present = Detail::g_present_count.load(std::memory_order_relaxed);
        if (std::exchange(last_present, present) == present) {
            continue;
        }
        const u64 busy_total = Loading::GpuBusyNs();
        const u64 busy = busy_total - std::exchange(last_busy, busy_total);
        const auto load = sampler.Sample();
        if (!load) {
            continue;
        }
        total.Add(*load);
        total_busy += busy;
        const auto busy_percent = [](u64 busy_ns, u64 elapsed_ns) {
            return elapsed_ns == 0 ? 0.0
                                   : std::min(100.0, 100.0 * static_cast<double>(busy_ns) /
                                                         static_cast<double>(elapsed_ns));
        };
        SetGpuGauge(GpuGauge::Busy, busy_percent(busy, load->elapsed_ns));
        std::string shares;
        for (size_t i = 0; i < Windows::GPU_ENGINES; ++i) {
            const auto engine = static_cast<Windows::GpuEngine>(i);
            SetGpuGauge(static_cast<GpuGauge>(i), load->ProcessPercent(engine));
            SetGpuGauge(static_cast<GpuGauge>(Windows::GPU_ENGINES + i),
                        load->OtherPercent(engine));
            shares += fmt::format("{}{} {:.0f}%+{:.0f}%", i == 0 ? "" : ", ", GpuEngineNames[i],
                                  total.ProcessPercent(engine), total.OtherPercent(engine));
        }
        SetGpuGauge(GpuGauge::ClockMhz, load->clock_mhz);
        if (++samples == GpuSamplesPerLine) {
            LOG_INFO(Core,
                     "[frame] GPU busy {:.0f}% by time stamps, clock {} of {} MHz, overlay {}; "
                     "engines held as in Task Manager, waiting included "
                     "(Eglantine+other programs): {}",
                     busy_percent(total_busy, total.elapsed_ns), load->clock_mhz, load->max_clock_mhz, TakeOverlayGpu(), shares);
            total = {};
            total_busy = 0;
            samples = 0;
        }
    }
}

void StartGpuMonitor() {
    static std::jthread monitor{MonitorGpu};
}
#else
void StartGpuMonitor() {}
#endif

u64 SteadyNanoseconds() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

Cause GuestIdleCause(size_t core) {
    return static_cast<Cause>(static_cast<size_t>(Cause::GuestIdle0) + core);
}

void SampleGuest() {
    struct PresentThread {
        std::mutex mutex;
        std::thread::id id{};
        std::optional<ThreadClock> clock;
        u64 at_ns{};
    };
    static PresentThread last;
    std::scoped_lock lock{last.mutex};
    const u64 now = SteadyNanoseconds();
    for (size_t core = 0; core < GuestCores; ++core) {
        AddStall(GuestIdleCause(core), g_guest_idle[core].Sample(now));
    }
    const auto clock = ReadThreadClock();
    const auto id = std::this_thread::get_id();
    if (clock && last.clock && id == last.id) {
        AddStall(Cause::GuestPresentCpu, CpuNanoseconds(*last.clock, *clock, now - last.at_ns));
    }
    last.id = id;
    last.clock = clock;
    last.at_ns = now;
}

void NoteAlwaysOn(std::chrono::steady_clock::time_point now, u64 present) {
    static AlwaysOnState state;
    std::scoped_lock lock{state.mutex};
    std::array<u64, CauseCount> delta{};
    for (size_t i = 0; i < CauseCount; ++i) {
        const u64 total = Detail::g_stall_ns[i].load(std::memory_order_relaxed);
        delta[i] = total - std::exchange(state.last_stall[i], total);
    }
    const auto previous = std::exchange(state.last, now);
    if (!std::exchange(state.started, true)) {
        return;
    }
    const auto to_us = [](auto duration) {
        return std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
    };
    const u32 frame_us = static_cast<u32>(std::clamp<s64>(to_us(now - previous), 0, 3'600'000'000));
    if (const auto slow =
            state.tracker.Note(frame_us, static_cast<u64>(to_us(now.time_since_epoch())))) {
        LOG_INFO(Core, "[frame] slow present {}: {:.1f} ms (median {:.1f}); ms by cause:{}; {} "
                       "slow frames not logged",
                 present, frame_us / 1000.0, slow->median_us / 1000.0, FormatCauses(delta, 1.0),
                 slow->unlogged);
    }
    for (size_t i = 0; i < CauseCount; ++i) {
        state.window_ns[i] += delta[i];
    }
    state.window.push_back(frame_us);
    if (state.window.size() < AlwaysOnWindowPresents) {
        return;
    }
    std::sort(state.window.begin(), state.window.end());
    LOG_INFO(Core, "[frame] last {} presents: p50 {:.1f}, p90 {:.1f}, max {:.1f} ms; mean ms per "
                   "frame by cause:{}",
             state.window.size(), Percentile(state.window, 0.50) / 1000.0,
             Percentile(state.window, 0.90) / 1000.0, state.window.back() / 1000.0,
             FormatCauses(state.window_ns, static_cast<double>(state.window.size())));
    state.window.clear();
    state.window_ns.fill(0);
}

}

GuestIdleScope::GuestIdleScope(size_t core_) : core{core_} {
    if (core < GuestCores) {
        g_guest_idle[core].Begin(SteadyNanoseconds());
    }
}

GuestIdleScope::~GuestIdleScope() {
    if (core < GuestCores) {
        AddStall(GuestIdleCause(core), g_guest_idle[core].End(SteadyNanoseconds()));
    }
}

std::optional<SlowFrameTracker::Slow> SlowFrameTracker::Note(u32 frame_us, u64 now_us) {
    const size_t filled = std::min(count, HISTORY);
    std::optional<Slow> result;
    if (filled >= MIN_HISTORY) {
        std::array<u32, HISTORY> sorted = history;
        const auto middle = sorted.begin() + filled / 2;
        std::nth_element(sorted.begin(), middle, sorted.begin() + filled);
        if (frame_us > MIN_SLOW_US && u64{frame_us} * 5 > u64{*middle} * 7) {
            if (now_us - second_start >= 1'000'000) {
                second_start = now_us;
                lines = 0;
            }
            if (lines < LINES_PER_SECOND) {
                ++lines;
                result = Slow{*middle, std::exchange(unlogged, 0)};
            } else {
                ++unlogged;
            }
        }
    }
    history[count++ % HISTORY] = frame_us;
    return result;
}

void NotePresentCrop(u32 width, u32 height) {
    if (Enabled()) {
        Detail::g_present_crop.store(u64{width} << 32 | height, std::memory_order_relaxed);
    }
}

u64 NoteGuestPresent(std::chrono::steady_clock::time_point now) {
    const u64 ns = static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
    Detail::g_last_present_ns.store(ns, std::memory_order_relaxed);
    return Detail::g_present_count.fetch_add(1, std::memory_order_relaxed) + 1;
}

void OnPresent(std::chrono::steady_clock::time_point now) {
    const u64 present = NoteGuestPresent(now);
    SampleGuest();
    NoteAlwaysOn(now, present);
    StartGpuMonitor();
    if (!Enabled()) {
        return;
    }
    State& state = GetState();
    std::scoped_lock lock{state.mutex};
    std::array<u64, CauseCount> stall{};
    for (size_t i = 0; i < CauseCount; ++i) {
        stall[i] = Detail::g_stall_ns[i].load(std::memory_order_relaxed);
    }
    std::array<u64, CounterCount> counters{};
    for (size_t i = 0; i < CounterCount; ++i) {
        const u64 total = Detail::g_counters[i].load(std::memory_order_relaxed);
        counters[i] = total - std::exchange(state.last_counters[i], total);
    }
    ++state.presents;
    if (!state.started) {
        state.started = true;
        state.first = now;
        state.last = now;
        state.last_stall = stall;
        const char* env = Env();
        if (env != nullptr && std::strcmp(env, "1") != 0) {
            state.csv.open(env, std::ios::trunc);
            if (state.csv) {
                std::string header = "present,t_ms,dt_us";
                for (const char* name : CauseNames) {
                    header += ',';
                    header += name;
                }
                header += ",crop_width,crop_height";
                for (const char* name : CounterNames) {
                    header += ',';
                    header += name;
                }
                for (const char* name : GpuGaugeNames) {
                    header += ',';
                    header += name;
                }
                header += '\n';
                state.csv_writer.emplace([&state](std::string_view text, u64) {
                    state.csv.write(text.data(), static_cast<std::streamsize>(text.size()));
                    state.csv.flush();
                });
                state.csv_writer->Append(header);
            } else {
                LOG_ERROR(Core, "[framestats] cannot open {}", env);
            }
        }
        LOG_INFO(Core, "[framestats] enabled{}", state.csv_writer ? fmt::format(", csv {}", env) : "");
        return;
    }
    const u32 dt_us = static_cast<u32>(
        std::chrono::duration_cast<std::chrono::microseconds>(now - state.last).count());
    std::array<u64, CauseCount> delta{};
    for (size_t i = 0; i < CauseCount; ++i) {
        delta[i] = stall[i] - state.last_stall[i];
        state.window_ns[i] += delta[i];
    }
    state.last = now;
    state.last_stall = stall;
    state.window.push_back(dt_us);
    if (dt_us > 33'400) {
        state.lost_33_us += dt_us - 16'700;
        for (size_t i = 0; i < CauseCount; ++i) {
            state.slow_ns[i] += delta[i];
            state.slow_frames[i] += delta[i] * 4 >= static_cast<u64>(dt_us) * 1000;
        }
    }
    if (state.csv_writer) {
        std::string row = fmt::format(
            "{},{},{}", state.presents,
            std::chrono::duration_cast<std::chrono::milliseconds>(now - state.first).count(), dt_us);
        for (size_t i = 0; i < CauseCount; ++i) {
            row += fmt::format(",{}", delta[i] / 1000);
        }
        const u64 crop = Detail::g_present_crop.load(std::memory_order_relaxed);
        row += fmt::format(",{},{}", crop >> 32, static_cast<u32>(crop));
        for (size_t i = 0; i < CounterCount; ++i) {
            row += fmt::format(",{}", CounterForCsv(static_cast<Counter>(i), counters[i]));
        }
        for (const auto& gauge : g_gpu_gauges) {
            row += fmt::format(",{}", gauge.load(std::memory_order_relaxed));
        }
        row += '\n';
        state.csv_writer->Append(row);
    }
    if (state.window.size() >= WindowPresents) {
        FlushWindow(state);
    }
}

u32 GpuGaugeValue(GpuGauge gauge) noexcept {
    return g_gpu_gauges[static_cast<size_t>(gauge)].load(std::memory_order_relaxed);
}

u64 PresentCount() {
    return Detail::g_present_count.load(std::memory_order_relaxed);
}

void NoteOverlayGpu(double percent, std::string_view source) {
    SetGpuGauge(GpuGauge::Overlay, percent);
    std::scoped_lock lock{g_overlay_gpu_mutex};
    g_overlay_gpu.sum += percent;
    ++g_overlay_gpu.samples;
    if (g_overlay_gpu.source.empty() || percent > g_overlay_gpu.highest) {
        g_overlay_gpu.highest = percent;
        g_overlay_gpu.source = source;
    }
}

u64 LastPresentNs() noexcept {
    return Detail::g_last_present_ns.load(std::memory_order_relaxed);
}

void DumpNow(const std::filesystem::path& directory) {
    if (!Enabled()) {
        return;
    }
    State& state = GetState();
    std::string text;
    {
        std::scoped_lock lock{state.mutex};
        text = Summarize(state);
        text += fmt::format("\npresents since start: {}, since start {:.1f} s\n", state.presents,
                            std::chrono::duration<double>(state.last - state.first).count());
        text += "stall time since start (ms):";
        for (size_t i = 0; i < CauseCount; ++i) {
            const u64 ns = Detail::g_stall_ns[i].load(std::memory_order_relaxed);
            text += fmt::format(" {}={:.0f}", CauseNames[i], ns / 1e6);
        }
        text += "\ncurrent window frame times (us), histogram bucket upper bound: count\n";
        constexpr std::array<u32, 8> bounds{8'000, 12'000, 16'700, 20'000, 25'000, 33'400, 50'000, 100'000};
        std::array<u32, bounds.size() + 1> counts{};
        for (const u32 dt : state.window) {
            size_t bucket = 0;
            while (bucket < bounds.size() && dt > bounds[bucket]) {
                ++bucket;
            }
            ++counts[bucket];
        }
        for (size_t i = 0; i < counts.size(); ++i) {
            text += i < bounds.size() ? fmt::format("  <= {}: {}\n", bounds[i], counts[i])
                                      : fmt::format("  > {}: {}\n", bounds.back(), counts[i]);
        }
    }
    LOG_INFO(Core, "[diag] stats:\n{}", text);
    const std::filesystem::path path = directory / "frame-stats.txt";
    std::ofstream out{path, std::ios::trunc};
    out << text;
    out.close();
    if (!out) {
        LOG_ERROR(Core, "[diag] cannot write stats to {}", path.string());
        return;
    }
    LOG_INFO(Core, "[diag] stats written to {}", path.string());
}

}
