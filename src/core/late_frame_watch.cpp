// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#if defined(__x86_64__) || defined(_M_X64)
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#endif
#elif defined(__linux__)
#include <pthread.h>
#include <time.h>
#endif

#include <fmt/format.h>

#include "common/frame_stats.h"
#include "common/logging.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/hle/kernel/k_scheduler.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/late_frame_watch.h"

namespace Core {

LateFrame::Step LateFrame::Next(u64 present, u64 last_present_ns, u64 now_ns) {
    if (present != watched_present) {
        const bool report = samples > 1 && !reported;
        if (report) {
            reported = true;
            return Step::Report;
        }
        watched_present = present;
        present_ns = last_present_ns;
        samples = 0;
        reported = false;
        for (auto& core : seen) {
            core.clear();
        }
    }
    if (present == 0 || reported || now_ns < present_ns + LateNs) {
        return Step::Wait;
    }
    if (samples < MaxSamples) {
        return Step::Sample;
    }
    reported = true;
    return Step::Report;
}

void LateFrame::Add(const LateFrameSample& sample) {
    if (samples++ == 0) {
        first = sample;
    }
    last = sample;
    for (std::size_t core = 0; core < seen.size(); ++core) {
        const auto& now = sample.cores[core];
        const auto it = std::ranges::find_if(seen[core], [&](const Seen& entry) {
            return entry.idle == now.idle &&
                   (now.idle || (entry.thread_id == now.thread_id && entry.svc == now.svc));
        });
        if (it != seen[core].end()) {
            ++it->samples;
        } else {
            seen[core].push_back({now.thread_id, now.priority, now.svc, now.idle, 1});
        }
    }
}

std::string LateFrame::Take() {
    const u64 span_ns = last.now_ns - first.now_ns;
    std::string text = fmt::format("no present for {} ms after present {}, {} samples over {} ms;",
                                   (last.now_ns - present_ns) / 1'000'000, watched_present, samples,
                                   span_ns / 1'000'000);
    for (std::size_t core = 0; core < seen.size(); ++core) {
        text += fmt::format(" core {}:", core);
        const auto& before = first.cores[core].clock;
        const auto& after = last.cores[core].clock;
        if (before && after) {
            text += fmt::format(" cpu {} ms", Common::CpuNanoseconds(*before, *after, span_ns) /
                                                  1'000'000);
        }
        std::ranges::stable_sort(seen[core], std::ranges::greater{}, &Seen::samples);
        for (const Seen& entry : seen[core]) {
            if (entry.idle) {
                text += fmt::format(" idle x{}", entry.samples);
            } else if (entry.svc) {
                text += fmt::format(" thread {} priority {} in svc {:#x} x{}", entry.thread_id,
                                    entry.priority, *entry.svc, entry.samples);
            } else {
                text += fmt::format(" thread {} priority {} x{}", entry.thread_id, entry.priority,
                                    entry.samples);
            }
        }
        text += ';';
    }
    return text;
}

struct LateFrameWatch::CoreThreads {
#ifdef _WIN32
    using Handle = HANDLE;
#elif defined(__linux__)
    using Handle = clockid_t;
#else
    using Handle = int;
#endif

    ~CoreThreads() {
#ifdef _WIN32
        for (const auto& handle : handles) {
            if (handle) {
                CloseHandle(*handle);
            }
        }
#endif
    }

    void Register(std::size_t core) {
        std::scoped_lock lock{mutex};
#ifdef _WIN32
        if (const HANDLE handle =
                OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId())) {
            handles[core] = handle;
        }
#elif defined(__linux__)
        clockid_t clock{};
        if (pthread_getcpuclockid(pthread_self(), &clock) == 0) {
            handles[core] = clock;
        }
#endif
    }

    std::optional<Common::ThreadClock> Read(std::size_t core) const {
        std::scoped_lock lock{mutex};
        if (!handles[core]) {
            return std::nullopt;
        }
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
        ULONG64 cycles{};
        if (!QueryThreadCycleTime(*handles[core], &cycles)) {
            return std::nullopt;
        }
        return Common::ThreadClock{.cpu = cycles, .reference = __rdtsc()};
#elif defined(__linux__)
        const auto ns = [](const timespec& time) {
            return static_cast<u64>(time.tv_sec) * 1'000'000'000 + static_cast<u64>(time.tv_nsec);
        };
        timespec cpu{};
        timespec wall{};
        if (clock_gettime(*handles[core], &cpu) != 0 ||
            clock_gettime(CLOCK_MONOTONIC, &wall) != 0) {
            return std::nullopt;
        }
        return Common::ThreadClock{.cpu = ns(cpu), .reference = ns(wall)};
#else
        return std::nullopt;
#endif
    }

    mutable std::mutex mutex;
    std::array<std::optional<Handle>, Hardware::NUM_CPU_CORES> handles{};
};

namespace {

u64 NowNs() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

}

LateFrameWatch::LateFrameWatch(System& system_)
    : system{system_}, threads{std::make_unique<CoreThreads>()},
      worker{[this](std::stop_token stop) { Run(stop); }} {}

LateFrameWatch::~LateFrameWatch() = default;

void LateFrameWatch::RegisterCurrentThread(std::size_t core) {
    threads->Register(core);
}

LateFrameSample LateFrameWatch::Read() const {
    LateFrameSample sample;
    auto& kernel = system.Kernel();
    Kernel::KScopedSchedulerLock lock{kernel};
    sample.now_ns = NowNs();
    for (std::size_t core = 0; core < sample.cores.size(); ++core) {
        auto& entry = sample.cores[core];
        entry.clock = threads->Read(core);
        const auto& scheduler = kernel.Scheduler(core);
        const auto* const thread = scheduler.GetSchedulerCurrentThread();
        entry.idle = thread == nullptr || scheduler.IsIdle();
        if (entry.idle) {
            continue;
        }
        entry.thread_id = thread->GetThreadId();
        entry.priority = thread->GetPriority();
        if (const auto& svc = thread->GetSvcEntrySnapshot(); svc.valid) {
            entry.svc = svc.svc_number;
        }
    }
    return sample;
}

void LateFrameWatch::Run(std::stop_token stop) {
    Common::SetCurrentThreadName("LateFrameWatch");
    LateFrame frame;
    const u64 started_with = Common::FrameStats::PresentCount();
    std::mutex mutex;
    std::condition_variable_any wake;
    while (true) {
        {
            std::unique_lock lock{mutex};
            wake.wait_for(lock, stop, std::chrono::nanoseconds{LateFrame::IntervalNs},
                          [] { return false; });
        }
        if (stop.stop_requested()) {
            return;
        }
        const u64 present = Common::FrameStats::PresentCount();
        if (present == started_with || system.IsPaused()) {
            continue;
        }
        switch (frame.Next(present, Common::FrameStats::LastPresentNs(), NowNs())) {
        case LateFrame::Step::Wait:
            break;
        case LateFrame::Step::Sample:
            frame.Add(Read());
            break;
        case LateFrame::Step::Report:
            LOG_INFO(Core, "[frame] {}", frame.Take());
            break;
        }
    }
}

}
