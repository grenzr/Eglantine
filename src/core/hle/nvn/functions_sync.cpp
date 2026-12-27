// SPDX-FileCopyrightText: Copyright (c) 2026 seedds (nxnative)
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT

#include <atomic>
#include <chrono>

#include <fmt/format.h>

#include "common/boot_counter.h"
#include "common/frame_stats.h"
#include "common/logging.h"
#include "core/core.h"
#include "core/hle/nvn/hle_call.h"
#include "core/hle/nvn/hle_runtime.h"
#include "video_core/vr_geometry_probe.h"

namespace Core::NvnHle::Hle {
namespace {

constexpr u32 SyncAlreadySignaled = 0;
constexpr u32 SyncConditionSatisfied = 1;
constexpr u32 SyncTimeoutExpired = 2;
constexpr u32 SyncFailed = 3;

constexpr u64 InfiniteTimeoutNs = u64{365} * 24 * 3600 * 1'000'000'000ULL;

void nvnSyncInitialize(Call& c) {
    const u64 sync = c.args.NextPointer();
    static_cast<void>(c.args.NextPointer());
    c.ret.SetBool(c.rec.SyncInitialize(sync));
}

void nvnSyncFinalize(Call& c) {
    c.rec.SyncFinalize(c.args.NextPointer());
}

void nvnSyncSetDebugLabel(Call& c) {
    static_cast<void>(c);
}

void nvnSyncWait(Call& c) {
    const u64 sync = c.args.NextPointer();
    const u64 timeout = c.args.NextU64();
    const auto state = c.rec.GetSyncState(sync);
    if (!state) {
        c.ret.SetU32(SyncFailed);
        return;
    }
    const u64 timeout_us = timeout / 1000;
    if (state->signaled) {
        u32 result = SyncAlreadySignaled;
        if (!state->fenced) {
            const std::chrono::nanoseconds wait =
                timeout >= InfiniteTimeoutNs
                    ? std::chrono::nanoseconds{-1}
                    : std::chrono::microseconds{static_cast<s64>(timeout_us)};
            switch (WaitWindowSync(c, sync, wait)) {
            case WindowSyncWait::Ready:
                break;
            case WindowSyncWait::Released:
                result = SyncConditionSatisfied;
                break;
            case WindowSyncWait::Expired:
                result = SyncTimeoutExpired;
                break;
            }
        }
        c.ret.SetU32(result);
        return;
    }
    if (!state->fenced) {
        c.ret.SetU32(SyncFailed);
        return;
    }
    if (timeout != ~u64{0} && timeout_us == 0) {
        c.ret.SetU32(SyncTimeoutExpired);
        return;
    }
    const std::chrono::nanoseconds wait =
        timeout >= InfiniteTimeoutNs ? std::chrono::nanoseconds{-1}
                                     : std::chrono::microseconds{static_cast<s64>(timeout_us)};
    VideoCommon::Nvn::Recorder& rec = c.rec;
    const u64 fence = state->fence_seq;
    const bool profile = Runtime::GpuProfileEnabled();
    const bool stats = Common::FrameStats::Enabled();
    const auto begin = std::chrono::steady_clock::now();
    const u64 last = (profile || stats) ? rec.LastSeq() : 0;
    const u64 completed = (profile || stats) ? rec.CompletedSeq() : 0;
    bool signaled;
    const bool timeline = Runtime::TimelineEnabled();
    if (timeline) {
        Runtime::TimelineNote("guest_wait_begin", fence,
                              fmt::format("completed={}", rec.CompletedSeq()));
    }
    {
        // What the replay must have recorded for an early release: this submission, or with the
        // lag experiment the one the game waited for before it.
        u64 target = fence;
        if (auto& stereo = VideoCommon::VR::nvn_stereo;
            stereo.early_fence_lag.load(std::memory_order_relaxed) != 0) {
            const u64 waited_last = stereo.fence_last.load(std::memory_order_relaxed);
            if (waited_last != fence) {
                stereo.fence_prev.store(waited_last, std::memory_order_relaxed);
                stereo.fence_last.store(fence, std::memory_order_relaxed);
            }
            const u64 prev = stereo.fence_prev.load(std::memory_order_relaxed);
            if (prev != 0 && prev < fence) {
                target = prev;
            }
        }
        signaled = c.runtime.WaitUntil(
            c.system,
            [&rec, fence, target] {
                const u64 done = rec.CompletedSeq();
                if (done >= fence) {
                    return true;
                }
                auto& stereo = VideoCommon::VR::nvn_stereo;
                const int window = stereo.early_fence.load(std::memory_order_relaxed);
                if (window == 0 || stereo.race.load(std::memory_order_relaxed) == 0 ||
                    stereo.replayed_seq.load(std::memory_order_acquire) < target ||
                    done + static_cast<u64>(window) < target) {
                    return false;
                }
                stereo.early_fence_hits.fetch_add(1, std::memory_order_relaxed);
                return true;
            },
            wait, std::source_location::current(), 0, fence);
    }
    if (timeline) {
        Runtime::TimelineNote("guest_wait_end", fence);
    }
    if (stats) {
        static Common::BootCounter logged;
        const auto waited_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - begin)
                                   .count();
        if (waited_us > 2000 && logged.Next() < 400) {
            LOG_INFO(Core,
                     "[framestats] nvnSyncWait fence {} (last submitted {}, completed {}) waited {} us, "
                     "present {}",
                     fence, last, completed, waited_us,
                     Core::g_nx2_present_count.load(std::memory_order_relaxed));
        }
    }
    if (profile) {
        c.runtime.NoteSyncWait(fence, last, completed, std::chrono::steady_clock::now() - begin);
    }
    c.ret.SetU32(signaled ? SyncConditionSatisfied : SyncTimeoutExpired);
}

constexpr s32 SyncInteropUnavailable = 4;

void nvnSyncInitializeFromFencedGLSync(Call& c) {
    static_cast<void>(c.args.NextPointer());
    static_cast<void>(c.args.NextPointer());
    static_cast<void>(c.args.NextU64());
    if (const u64 result = c.args.NextPointer()) {
        c.Store<s32>(result, SyncInteropUnavailable);
    }
    c.ret.SetBool(false);
}

void nvnSyncCreateGLSync(Call& c) {
    c.ret.SetU32(SyncInteropUnavailable);
}

}

void RegisterSyncFunctions(Registry& registry) {
    NVN_HLE(registry, nvnSyncInitialize);
    NVN_HLE(registry, nvnSyncFinalize);
    NVN_HLE(registry, nvnSyncSetDebugLabel);
    NVN_HLE(registry, nvnSyncWait);
    NVN_HLE(registry, nvnSyncInitializeFromFencedGLSync);
    NVN_HLE(registry, nvnSyncCreateGLSync);
}

}
