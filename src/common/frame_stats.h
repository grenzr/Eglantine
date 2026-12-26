// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>

#include "common/common_types.h"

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
    Count,
};

constexpr std::array<const char*, static_cast<size_t>(Cause::Count)> CauseNames{
    "guest_acquire", "guest_syncwait", "guest_pace",     "legacy_fence", "legacy_composite",
    "pipeline",      "pool_backing",   "raw_table",      "tex_upload",   "coherency",
    "held_back",     "replay_exec",    "queue_submit",   "present_blit", "present_idle",
    "present_acquire", "draw_pipeline", "descriptors", "prepare_pass", "mirror_writeback",
    "present_handover", "encode_wait", "encode_inline",
    "guest_submit_call", "guest_expand", "guest_uniform_collect", "guest_snapshot",
    "guest_snapshot_copy", "guest_submit_rest", "guest_rearm",
    "image_create", "image_trim",
};

namespace Detail {
extern const bool g_enabled;
extern std::array<std::atomic<u64>, static_cast<size_t>(Cause::Count)> g_stall_ns;
extern const double g_ns_per_tick;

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
    return Detail::g_enabled;
}

inline void AddStall(Cause cause, u64 ns) {
    if (Detail::g_enabled) {
        Detail::g_stall_ns[static_cast<size_t>(cause)].fetch_add(ns, std::memory_order_relaxed);
    }
}

class Scope {
public:
    explicit Scope(Cause cause_) : cause{cause_}, active{Detail::g_enabled} {
        if (active) {
            start = Detail::Ticks();
        }
    }
    ~Scope() {
        if (active) {
            AddStall(cause, static_cast<u64>(static_cast<double>(Detail::Ticks() - start) *
                                             Detail::g_ns_per_tick));
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    Cause cause;
    bool active;
    u64 start{};
};

void NotePresentCrop(u32 width, u32 height);
void OnPresent(std::chrono::steady_clock::time_point now);
[[nodiscard]] u64 PresentCount();

void DumpNow(const std::filesystem::path& directory);

}
