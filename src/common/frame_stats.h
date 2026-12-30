// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <string_view>

#include "common/common_types.h"
#include "common/thread_cpu_clock.h"

#if defined(__x86_64__) || defined(_M_X64)
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#endif

namespace Common::FrameStats {

enum class Cause : u32 {
    GuestAcquireWait,
    GuestSyncWait,
    GuestPace,
    LegacyFence,
    LegacyComposite,
    PipelineCompile,
    PoolBacking,
    RawTableRebuild,
    BackingWait,
    TextureUpload,
    CoherencyCheck,
    HeldBack,
    ReplayExecute,
    QueueSubmit,
    PresentBlit,
    PresentIdle,
    PresentAcquire,
    DrawPipeline,
    BuildDescriptors,
    PreparePass,
    MirrorWriteback,
    PresentHandOver,
    EncodeWait,
    EncodeInline,
    GuestSubmitCall,
    GuestExpand,
    GuestUniformCollect,
    GuestSnapshot,
    GuestSnapshotCopy,
    GuestSubmitRest,
    GuestRearm,
    ImageCreate,
    ImageTrim,
    UploadBind,
    UploadBuffers,
    UploadFill,
    UploadGpuWait,
    UploadJoin,
    ReplayCpu,
    ReplayDraw,
    ReplayDispatch,
    ReplayCopy,
    ReplaySync,
    ReplaySubmit,
    GuestPresentCpu,
    JitCompile,
    JitWait,
    FileRead,
    VramAllocate,
    VramFree,
    GuestIdle0,
    GuestIdle1,
    GuestIdle2,
    GuestIdle3,
    GuestIdle4,
    GuestIdle5,
    Count,
};

constexpr std::array<const char*, static_cast<size_t>(Cause::Count)> CauseNames{
    "guest_acquire", "guest_syncwait", "guest_pace",     "legacy_fence", "legacy_composite",
    "pipeline",      "pool_backing",   "raw_table",      "backing_wait", "tex_upload",   "coherency",
    "held_back",     "replay_exec",    "queue_submit",   "present_blit", "present_idle",
    "present_acquire", "draw_pipeline", "descriptors", "prepare_pass", "mirror_writeback",
    "present_handover", "encode_wait", "encode_inline",
    "guest_submit_call", "guest_expand", "guest_uniform_collect", "guest_snapshot",
    "guest_snapshot_copy", "guest_submit_rest", "guest_rearm",
    "image_create", "image_trim", "upload_bind", "upload_buffers", "upload_fill",
    "upload_gpu_wait", "upload_join",
    "replay_cpu", "replay_draw", "replay_dispatch", "replay_copy", "replay_sync",
    "replay_submit", "guest_present_cpu", "jit_compile", "jit_wait", "file_read",
    "vram_alloc", "vram_free", "guest_idle0", "guest_idle1", "guest_idle2",
    "guest_idle3", "guest_idle4", "guest_idle5",
};

enum class Counter : u32 {
    Draws,
    DrawImages,
    DrawRanges,
    GpuBusy,
    GpuSpan,
    PageArm,
    RepeatChecked,
    RepeatSame,
    ImagesChecked,
    ImagesSamePass,
    ImagesOtherPass,
    ImagesChanged,
    ImagesNewSet,
    ImagesWritten,
    Passes,
    PassSplits,
    Barriers,
    Dispatches,
    Uploads,
    PoolWrites,
    CpuWrites,
    Count,
};

enum class GpuGauge : u32 {
    Graphics,
    Compute,
    Copy,
    Video,
    OtherGraphics,
    OtherCompute,
    OtherCopy,
    OtherVideo,
    ClockMhz,
    Busy,
    Overlay,
    Count,
};

constexpr std::array<const char*, static_cast<size_t>(GpuGauge::Count)> GpuGaugeNames{
    "gpu_held_3d_pct",         "gpu_held_compute_pct",     "gpu_held_copy_pct",
    "gpu_held_video_pct",      "gpu_other_held_3d_pct",    "gpu_other_held_compute_pct",
    "gpu_other_held_copy_pct", "gpu_other_held_video_pct", "gpu_clock_mhz",
    "gpu_busy_pct",            "gpu_overlay_pct",
};

constexpr std::array<const char*, static_cast<size_t>(Counter::Count)> CounterNames{
    "draws", "draw_images", "draw_ranges", "gpu_busy_us", "gpu_span_us", "page_arm_us",
    "repeat_checked", "repeat_same", "images_checked", "images_same_pass", "images_other_pass",
    "images_changed", "images_new_set", "images_written", "passes", "pass_splits", "barriers",
    "dispatches", "uploads", "pool_writes", "cpu_writes",
};

namespace Detail {
extern std::array<std::atomic<u64>, static_cast<size_t>(Counter::Count)> g_counters;
extern std::atomic<bool> g_enabled;
extern std::array<std::atomic<u64>, static_cast<size_t>(Cause::Count)> g_stall_ns;
extern std::atomic<double> g_ns_per_tick;

[[nodiscard]] inline u64 Ticks() {
#if defined(__x86_64__) || defined(_M_X64)
    return __rdtsc();
#else
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
#endif
}
}

[[nodiscard]] inline bool Enabled() {
    return Detail::g_enabled.load(std::memory_order_relaxed);
}

[[nodiscard]] constexpr bool AlwaysCounted(Cause cause) {
    switch (cause) {
    case Cause::GuestAcquireWait:
    case Cause::GuestSyncWait:
    case Cause::GuestPace:
    case Cause::GuestSubmitCall:
    case Cause::GuestSnapshot:
    case Cause::PipelineCompile:
    case Cause::PoolBacking:
    case Cause::RawTableRebuild:
    case Cause::BackingWait:
    case Cause::TextureUpload:
    case Cause::ReplayExecute:
    case Cause::QueueSubmit:
    case Cause::PresentBlit:
    case Cause::PresentAcquire:
    case Cause::EncodeWait:
    case Cause::ImageCreate:
    case Cause::ImageTrim:
    case Cause::UploadBind:
    case Cause::UploadBuffers:
    case Cause::UploadFill:
    case Cause::UploadGpuWait:
    case Cause::UploadJoin:
    case Cause::ReplayCpu:
    case Cause::ReplayDraw:
    case Cause::ReplayDispatch:
    case Cause::ReplayCopy:
    case Cause::ReplaySync:
    case Cause::ReplaySubmit:
    case Cause::GuestPresentCpu:
    case Cause::JitCompile:
    case Cause::JitWait:
    case Cause::FileRead:
    case Cause::VramAllocate:
    case Cause::VramFree:
    case Cause::GuestIdle0:
    case Cause::GuestIdle1:
    case Cause::GuestIdle2:
    case Cause::GuestIdle3:
    case Cause::GuestIdle4:
    case Cause::GuestIdle5:
        return true;
    default:
        return false;
    }
}

inline void AddStall(Cause cause, u64 ns) {
    if (Enabled() || AlwaysCounted(cause)) {
        Detail::g_stall_ns[static_cast<size_t>(cause)].fetch_add(ns, std::memory_order_relaxed);
    }
}

inline void Count(Counter counter, u64 amount) {
    if (Enabled()) {
        Detail::g_counters[static_cast<size_t>(counter)].fetch_add(amount,
                                                                   std::memory_order_relaxed);
    }
}

[[nodiscard]] constexpr u64 CounterForCsv(Counter counter, u64 amount) {
    switch (counter) {
    case Counter::GpuBusy:
    case Counter::GpuSpan:
    case Counter::PageArm:
        return amount / 1000;
    default:
        return amount;
    }
}

class CountedTime {
public:
    explicit CountedTime(Counter counter_) : counter{counter_} {
        if (active) {
            start = std::chrono::steady_clock::now();
        }
    }
    ~CountedTime() {
        if (active) {
            Count(counter, static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                std::chrono::steady_clock::now() - start)
                                                .count()));
        }
    }
    CountedTime(const CountedTime&) = delete;
    CountedTime& operator=(const CountedTime&) = delete;

private:
    Counter counter;
    bool active{Enabled()};
    std::chrono::steady_clock::time_point start{};
};

class BusyClock {
public:
    static constexpr size_t MaxIntervals = 1024;

    [[nodiscard]] u64 Add(u64 begin_ns, u64 end_ns) {
        begin_ns = (std::max)(begin_ns, settled_to);
        if (end_ns <= begin_ns) {
            return 0;
        }
        auto it = intervals.upper_bound(begin_ns);
        if (it != intervals.begin() && std::prev(it)->second >= begin_ns) {
            --it;
        }
        u64 from = begin_ns;
        u64 to = end_ns;
        u64 known = 0;
        while (it != intervals.end() && it->first <= end_ns) {
            known += (std::min)(it->second, end_ns) - (std::max)(it->first, begin_ns);
            from = (std::min)(from, it->first);
            to = (std::max)(to, it->second);
            it = intervals.erase(it);
        }
        intervals.emplace_hint(it, from, to);
        if (intervals.size() > MaxIntervals) {
            settled_to = intervals.begin()->second;
            intervals.erase(intervals.begin());
        }
        return end_ns - begin_ns - known;
    }

private:
    std::map<u64, u64> intervals;
    u64 settled_to{};
};

class Scope {
public:
    explicit Scope(Cause cause_)
        : cause{cause_}, ticks{Enabled()}, active{ticks || AlwaysCounted(cause_)} {
        if (active) {
            start = Now();
        }
    }
    ~Scope() {
        if (active) {
            const double scale =
                ticks ? Detail::g_ns_per_tick.load(std::memory_order_relaxed) : 1.0;
            AddStall(cause, static_cast<u64>(static_cast<double>(Now() - start) * scale));
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    [[nodiscard]] u64 Now() const {
        return ticks
                   ? Detail::Ticks()
                   : static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
    }

    Cause cause;
    bool ticks;
    bool active;
    u64 start{};
};

class AlwaysOnStall {
public:
    explicit AlwaysOnStall(Cause cause_) : cause{cause_} {}
    ~AlwaysOnStall() {
        if (!Enabled()) {
            AddStall(cause, static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                 std::chrono::steady_clock::now() - start)
                                                 .count()));
        }
    }
    AlwaysOnStall(const AlwaysOnStall&) = delete;
    AlwaysOnStall& operator=(const AlwaysOnStall&) = delete;

private:
    Cause cause;
    std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
};

class CpuScope {
public:
    explicit CpuScope(Cause cause_) : cause{cause_}, before{ReadThreadClock()} {}
    ~CpuScope() {
        const auto after = ReadThreadClock();
        if (before && after) {
            AddStall(cause,
                     CpuNanoseconds(*before, *after,
                                    static_cast<u64>(
                                        std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::steady_clock::now() - start)
                                            .count())));
        }
    }
    CpuScope(const CpuScope&) = delete;
    CpuScope& operator=(const CpuScope&) = delete;

private:
    Cause cause;
    std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
    std::optional<ThreadClock> before;
};

class IdleClock {
public:
    void Begin(u64 now_ns) {
        since.store(now_ns, std::memory_order_relaxed);
    }
    [[nodiscard]] u64 End(u64 now_ns) {
        return Elapsed(since.exchange(0, std::memory_order_relaxed), now_ns);
    }
    [[nodiscard]] u64 Sample(u64 now_ns) {
        u64 begin = since.load(std::memory_order_relaxed);
        if (begin == 0 || begin >= now_ns ||
            !since.compare_exchange_strong(begin, now_ns, std::memory_order_relaxed)) {
            return 0;
        }
        return now_ns - begin;
    }

private:
    [[nodiscard]] static u64 Elapsed(u64 begin, u64 now_ns) {
        return begin != 0 && now_ns > begin ? now_ns - begin : 0;
    }

    std::atomic<u64> since{};
};

constexpr size_t GuestCores = 6;

class GuestIdleScope {
public:
    explicit GuestIdleScope(size_t core_);
    ~GuestIdleScope();
    GuestIdleScope(const GuestIdleScope&) = delete;
    GuestIdleScope& operator=(const GuestIdleScope&) = delete;

private:
    size_t core;
};

class SlowFrameTracker {
public:
    struct Slow {
        u32 median_us;
        u32 unlogged;
    };

    [[nodiscard]] std::optional<Slow> Note(u32 frame_us, u64 now_us);

private:
    static constexpr size_t HISTORY = 128;
    static constexpr size_t MIN_HISTORY = 32;
    static constexpr u32 MIN_SLOW_US = 8'000;
    static constexpr u32 LINES_PER_SECOND = 6;

    std::array<u32, HISTORY> history{};
    size_t count{};
    u64 second_start{};
    u32 lines{};
    u32 unlogged{};
};

void NotePresentCrop(u32 width, u32 height);
void OnPresent(std::chrono::steady_clock::time_point now);
u64 NoteGuestPresent(std::chrono::steady_clock::time_point now);
[[nodiscard]] u64 PresentCount();

[[nodiscard]] u32 GpuGaugeValue(GpuGauge gauge) noexcept;
void NoteOverlayGpu(double percent, std::string_view source);
[[nodiscard]] u64 LastPresentNs() noexcept;

void DumpNow(const std::filesystem::path& directory);

}
