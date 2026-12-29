// SPDX-FileCopyrightText: Copyright (c) 2026 seedds (nxnative)
// SPDX-FileCopyrightText: Copyright 2026 Vortex727 (FUKKO)
// SPDX-License-Identifier: GPL-3.0-or-later AND MIT

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <span>

#include "common/boot_counter.h"
#include "common/diag_request.h"
#include "common/frame_stats.h"
#include "common/game_presets.h"
#include "common/hdr.h"
#include "common/logging.h"
#include "common/nx2_sampler.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/debugger/det_log.h"
#include "core/det_mode.h"
#include "core/hle/kernel/k_hardware_timer.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/nvn/hle_call.h"
#include "core/hle/nvn/hle_runtime.h"
#include "core/hle/nvn/present_pacing.h"
#include "core/hle/service/nx2_display_rate.h"
#include "core/hle/service/nx2_frame_interval_driver.h"
#include "core/hle/service/nx2_oot_time.h"
#include "core/perf_stats.h"
#include "video_core/nx2_spikes.h"

namespace Core::NvnHle::Hle {
namespace {

Service::Nx2OotTime::FrameDelta oot_frame_delta;
constexpr u64 WbDevice = 0x08;
constexpr u64 WbTextureCount = 0x10;
constexpr u64 WbActiveTextureCount = 0x14;
constexpr u64 WbNative = 0x18;
constexpr u64 WbInterval = 0x20;
constexpr u64 WbColorSpace = 0x24;
constexpr u64 WbTextures = 0x28;
constexpr u64 WbHdrDisplayMetadata = 0x30;
constexpr u64 WbHdrContentMetadata = 0x58;
constexpr u64 WbSize = 0x60;
constexpr u64 WindowHdrDisplayMetadata = 0x38;
constexpr u64 WindowHdrContentMetadata = 0x60;
constexpr s32 MaxWindowTextures = 4;

Common::Hdr::Encoding DecodeColorSpace(u32 color_space) {
    using Common::Hdr::Encoding;
    switch (color_space) {
    case 0:
        return Encoding::Srgb;
    case 1:
        return Encoding::Pq2020;
    case 0x40:
        return Encoding::ScRgbLinear;
    default:
        LOG_WARNING(Core, "[hdr] nvn window unknown colour space {}, using sRGB", color_space);
        return Encoding::Srgb;
    }
}

const char* EncodingName(Common::Hdr::Encoding encoding) {
    using Common::Hdr::Encoding;
    switch (encoding) {
    case Encoding::Srgb:
        return "sRGB";
    case Encoding::Pq2020:
        return "PQ2020";
    case Encoding::ScRgbLinear:
        return "scRGB-linear";
    }
    return "unknown";
}

Common::Hdr::ContentMetadata LoadMetadata(Call& c, u64 display) {
    Common::Hdr::ContentMetadata metadata;
    const std::array fields = {
        &metadata.display_primary_red[0],   &metadata.display_primary_red[1],
        &metadata.display_primary_green[0], &metadata.display_primary_green[1],
        &metadata.display_primary_blue[0],  &metadata.display_primary_blue[1],
        &metadata.white_point[0],           &metadata.white_point[1],
        &metadata.min_luminance,            &metadata.max_luminance,
    };
    for (size_t i = 0; i < fields.size(); ++i) {
        *fields[i] = c.Load<f32>(display + 4 * i);
    }
    metadata.max_content_light_level = c.Load<f32>(display + 0x28);
    metadata.max_frame_average_light_level = c.Load<f32>(display + 0x2c);
    return metadata;
}

void StoreDisplayMetadata(Call& c, u64 display, const Common::Hdr::ContentMetadata& metadata) {
    const std::array values = {
        metadata.display_primary_red[0],   metadata.display_primary_red[1],
        metadata.display_primary_green[0], metadata.display_primary_green[1],
        metadata.display_primary_blue[0],  metadata.display_primary_blue[1],
        metadata.white_point[0],           metadata.white_point[1],
        metadata.min_luminance,            metadata.max_luminance,
    };
    for (size_t i = 0; i < values.size(); ++i) {
        c.Store<f32>(display + 4 * i, values[i]);
    }
}

void StoreContentMetadata(Call& c, u64 content, const Common::Hdr::ContentMetadata& metadata) {
    c.Store<f32>(content, metadata.max_content_light_level);
    c.Store<f32>(content + 4, metadata.max_frame_average_light_level);
}

void PublishWindowRequest(Call& c, u64 window, u32 color_space, u64 display) {
    Common::Hdr::GuestRequest request;
    request.encoding = DecodeColorSpace(color_space);
    request.has_metadata = true;
    request.metadata = LoadMetadata(c, display);
    const auto previous = Common::Hdr::GetGuestRequest();
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        Common::Hdr::PublishGuestRequest(request);
        c.runtime.guest_request_producer = window;
    }
    if (!previous.has_metadata || previous.encoding != request.encoding) {
        LOG_INFO(Core, "[hdr] nvn window colour space {} -> {}", color_space,
                 EncodingName(request.encoding));
    }
    if (!previous.has_metadata || previous.metadata != request.metadata) {
        LOG_INFO(Core,
                 "[hdr] nvn window HDR metadata peak {} nits min {} nits MaxCLL {} nits MaxFALL {} nits",
                 request.metadata.max_luminance, request.metadata.min_luminance,
                 request.metadata.max_content_light_level,
                 request.metadata.max_frame_average_light_level);
    }
}

void SetDefaultHdrMetadata(Call& c, u64 builder) {
    const Common::Hdr::ContentMetadata metadata{
        .display_primary_red = {0.64f, 0.33f},
        .display_primary_green = {0.30f, 0.60f},
        .display_primary_blue = {0.15f, 0.06f},
        .white_point = {0.3127f, 0.3290f},
        .max_luminance = 1000.0f,
        .min_luminance = 0.03f,
        .max_content_light_level = 200.0f,
        .max_frame_average_light_level = 60.0f,
    };
    StoreDisplayMetadata(c, builder + WbHdrDisplayMetadata, metadata);
    StoreContentMetadata(c, builder + WbHdrContentMetadata, metadata);
}

constexpr u32 AcquireSuccess = 0;
constexpr u32 AcquireError = 1;

void nvnWindowBuilderSetDefaults(Call& c) {
    const u64 builder = c.args.NextPointer();
    const u64 device = c.Load<u64>(builder + WbDevice);
    c.Zero(builder + WbTextureCount, WbSize - WbTextureCount);
    c.Store<u64>(builder + WbDevice, device);
    SetDefaultHdrMetadata(c, builder);
}

void nvnWindowBuilderSetDevice(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<u64>(builder + WbDevice, c.args.NextPointer());
}

void nvnWindowBuilderSetNativeWindow(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<u64>(builder + WbNative, c.args.NextPointer());
}

void nvnWindowBuilderSetTextures(Call& c) {
    const u64 builder = c.args.NextPointer();
    const s32 count = c.args.NextS32();
    const u64 textures = c.args.NextPointer();
    c.Store<s32>(builder + WbTextureCount, count);
    c.Store<u64>(builder + WbTextures, textures);
}

void nvnWindowBuilderSetPresentInterval(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<s32>(builder + WbInterval, c.args.NextS32() - 1);
}

void nvnWindowBuilderSetNumActiveTextures(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<s32>(builder + WbActiveTextureCount, c.args.NextS32());
}

void nvnWindowBuilderGetDevice(Call& c) {
    c.ret.SetU64(c.Load<u64>(c.args.NextPointer() + WbDevice));
}

void nvnWindowBuilderGetNumTextures(Call& c) {
    c.ret.SetU32(c.Load<u32>(c.args.NextPointer() + WbTextureCount));
}

void nvnWindowBuilderGetTexture(Call& c) {
    const u64 builder = c.args.NextPointer();
    const s32 index = c.args.NextS32();
    const u64 textures = c.Load<u64>(builder + WbTextures);
    c.ret.SetU64(index >= 0 && index < c.Load<s32>(builder + WbTextureCount)
                     ? c.Load<u64>(textures + 8 * index)
                     : 0);
}

void nvnWindowBuilderGetNativeWindow(Call& c) {
    c.ret.SetU64(c.Load<u64>(c.args.NextPointer() + WbNative));
}

void nvnWindowBuilderGetPresentInterval(Call& c) {
    c.ret.SetU32(c.Load<u32>(c.args.NextPointer() + WbInterval) + 1);
}

void nvnWindowBuilderGetNumActiveTextures(Call& c) {
    c.ret.SetU32(c.Load<u32>(c.args.NextPointer() + WbActiveTextureCount));
}

void nvnWindowBuilderSetColorSpace(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<u32>(builder + WbColorSpace, c.args.NextU32());
}

void nvnWindowBuilderGetColorSpace(Call& c) {
    c.ret.SetU32(c.Load<u32>(c.args.NextPointer() + WbColorSpace));
}

void SetDisplayMetadataArguments(Call& c, u64 display) {
    for (u64 offset = 0; offset < 10 * sizeof(f32); offset += sizeof(f32)) {
        c.Store<f32>(display + offset, c.args.NextF32());
    }
}

void GetDisplayMetadata(Call& c, u64 display) {
    const auto metadata = LoadMetadata(c, display);
    const std::array values = {
        metadata.display_primary_red[0],   metadata.display_primary_red[1],
        metadata.display_primary_green[0], metadata.display_primary_green[1],
        metadata.display_primary_blue[0],  metadata.display_primary_blue[1],
        metadata.white_point[0],           metadata.white_point[1],
        metadata.min_luminance,            metadata.max_luminance,
    };
    for (const f32 value : values) {
        c.Store<f32>(c.args.NextPointer(), value);
    }
}

void nvnWindowBuilderSetHdrContentMetadata(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<f32>(builder + WbHdrContentMetadata, c.args.NextF32());
    c.Store<f32>(builder + WbHdrContentMetadata + 4, c.args.NextF32());
}

void nvnWindowBuilderSetHdrDisplayMetadata(Call& c) {
    SetDisplayMetadataArguments(c, c.args.NextPointer() + WbHdrDisplayMetadata);
}

void nvnWindowBuilderGetHdrContentMetadata(Call& c) {
    const u64 builder = c.args.NextPointer();
    c.Store<f32>(c.args.NextPointer(), c.Load<f32>(builder + WbHdrContentMetadata));
    c.Store<f32>(c.args.NextPointer(), c.Load<f32>(builder + WbHdrContentMetadata + 4));
}

void nvnWindowBuilderGetHdrDisplayMetadata(Call& c) {
    GetDisplayMetadata(c, c.args.NextPointer() + WbHdrDisplayMetadata);
}

void nvnWindowSetHdrContentMetadata(Call& c) {
    const u64 window = c.args.NextPointer();
    c.Store<f32>(window + WindowHdrContentMetadata, c.args.NextF32());
    c.Store<f32>(window + WindowHdrContentMetadata + 4, c.args.NextF32());
    u32 color_space = 0;
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
            color_space = it->second.color_space;
        }
    }
    PublishWindowRequest(c, window, color_space, window + WindowHdrDisplayMetadata);
}

void nvnWindowSetHdrDisplayMetadata(Call& c) {
    const u64 window = c.args.NextPointer();
    SetDisplayMetadataArguments(c, window + WindowHdrDisplayMetadata);
    u32 color_space = 0;
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
            color_space = it->second.color_space;
        }
    }
    PublishWindowRequest(c, window, color_space, window + WindowHdrDisplayMetadata);
}

void nvnWindowGetHdrContentMetadata(Call& c) {
    const u64 window = c.args.NextPointer();
    c.Store<f32>(c.args.NextPointer(), c.Load<f32>(window + WindowHdrContentMetadata));
    c.Store<f32>(c.args.NextPointer(), c.Load<f32>(window + WindowHdrContentMetadata + 4));
}

void nvnWindowGetHdrDisplayMetadata(Call& c) {
    GetDisplayMetadata(c, c.args.NextPointer() + WindowHdrDisplayMetadata);
}

void nvnWindowInitialize(Call& c) {
    const u64 window = c.args.NextPointer();
    const u64 builder = c.args.NextPointer();
    const s32 count = c.Load<s32>(builder + WbTextureCount);
    const u32 used = std::min(static_cast<u32>(count), static_cast<u32>(MaxWindowTextures));
    const s32 interval = c.Load<s32>(builder + WbInterval) + 1;
    const u64 texture_array = c.Load<u64>(builder + WbTextures);
    std::array<u64, MaxWindowTextures> textures{};
    for (u32 i = 0; i < used; ++i) {
        textures[i] = c.Load<u64>(texture_array + 8 * i);
    }
    if (!c.rec.WindowInitialize(window, std::span<const u64>{textures.data(), used},
                                static_cast<u32>(interval))) {
        LOG_ERROR(Core, "[nvn] WindowInitialize failed ({} textures)", count);
        c.ret.SetBool(false);
        return;
    }
    const auto metadata = LoadMetadata(c, builder + WbHdrDisplayMetadata);
    StoreDisplayMetadata(c, window + WindowHdrDisplayMetadata, metadata);
    StoreContentMetadata(c, window + WindowHdrContentMetadata, metadata);
    Runtime::WindowState state;
    state.count = used;
    const u32 active = c.Load<u32>(builder + WbActiveTextureCount);
    state.active_count = active > 0 && active <= used ? active : used;
    state.native_window = c.Load<u64>(builder + WbNative);
    state.color_space = c.Load<u32>(builder + WbColorSpace);
    state.present_interval = interval;
    if (used != 0) {
        if (const auto texture = c.rec.GetTexture(textures[0])) {
            state.first_width = texture->width;
            state.first_height = texture->height;
        }
    }
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        c.runtime.windows[window] = state;
    }
    PublishWindowRequest(c, window, state.color_space, window + WindowHdrDisplayMetadata);
    LOG_INFO(Core, "[nvn] WindowInitialize swap chain {} textures, interval {}, first {}x{}", used,
             interval, state.first_width, state.first_height);
    c.ret.SetBool(true);
}

void nvnWindowFinalize(Call& c) {
    const u64 window = c.args.NextPointer();
    c.rec.WindowFinalize(window);
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        c.runtime.windows.erase(window);
        if (c.runtime.guest_request_producer == window) {
            Common::Hdr::PublishGuestRequest({});
            c.runtime.guest_request_producer = 0;
        }
    }
    c.runtime.WakeWaiters();
}

void nvnWindowSetDebugLabel(Call& c) {
    static_cast<void>(c);
}

void nvnWindowGetNativeWindow(Call& c) {
    const u64 window = c.args.NextPointer();
    std::scoped_lock lock{c.runtime.window_mutex};
    const auto it = c.runtime.windows.find(window);
    c.ret.SetU64(it != c.runtime.windows.end() ? it->second.native_window : 0);
}

void nvnWindowGetPresentInterval(Call& c) {
    const u64 window = c.args.NextPointer();
    std::scoped_lock lock{c.runtime.window_mutex};
    const auto it = c.runtime.windows.find(window);
    c.ret.SetU32(static_cast<u32>(it != c.runtime.windows.end() ? it->second.present_interval : 1));
}

void nvnWindowSetPresentInterval(Call& c) {
    const u64 window = c.args.NextPointer();
    const s32 interval = c.args.NextS32();
    c.rec.WindowSetPresentInterval(window, static_cast<u32>(interval));
    std::scoped_lock lock{c.runtime.window_mutex};
    if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
        if (it->second.present_interval != interval) {
            static Common::BootCounter logged;
            if (logged.Next() < 32) {
                LOG_INFO(Core, "[nvn] the game sets present interval {} -> {} at present {}",
                         it->second.present_interval, interval, it->second.presents);
            }
        }
        it->second.present_interval = interval;
    }
}

void nvnWindowSetCrop(Call& c) {
    const u64 window = c.args.NextPointer();
    const s32 x = c.args.NextS32();
    const s32 y = c.args.NextS32();
    const s32 width = c.args.NextS32();
    const s32 height = c.args.NextS32();
    c.rec.WindowSetCrop(window, VideoCommon::Nvn::PresentCrop{x, y, width, height});
    Common::FrameStats::NotePresentCrop(static_cast<u32>(width), static_cast<u32>(height));
    std::scoped_lock lock{c.runtime.window_mutex};
    if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
        it->second.crop[0] = x;
        it->second.crop[1] = y;
        it->second.crop[2] = width;
        it->second.crop[3] = height;
    }
}

void nvnWindowGetCrop(Call& c) {
    const u64 window = c.args.NextPointer();
    const u64 out = c.args.NextPointer();
    s32 rect[4]{};
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
            if (it->second.crop[2] > 0 && it->second.crop[3] > 0) {
                std::copy(std::begin(it->second.crop), std::end(it->second.crop), rect);
            } else {
                rect[2] = static_cast<s32>(it->second.first_width);
                rect[3] = static_cast<s32>(it->second.first_height);
            }
        }
    }
    c.Store(out, rect);
}

void nvnWindowGetNumTextures(Call& c) {
    const u64 window = c.args.NextPointer();
    std::scoped_lock lock{c.runtime.window_mutex};
    const auto it = c.runtime.windows.find(window);
    c.ret.SetU32(it != c.runtime.windows.end() ? it->second.count : 0);
}

void nvnWindowSetNumActiveTextures(Call& c) {
    const u64 window = c.args.NextPointer();
    const u32 active = c.args.NextU32();
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        if (const auto it = c.runtime.windows.find(window);
            it != c.runtime.windows.end() && active > 0 && active <= it->second.count) {
            Runtime::WindowState& state = it->second;
            if (active != state.active_count) {
                if (active > state.active_count &&
                    (state.extra_lead_ns != 0 || state.limited_presents != 0)) {
                    state.limited_presents = active;
                }
                state.extra_lead_ns =
                    ExtraLeadAfterSwitch(state.last_lead_ns, state.last_display_period_ns,
                                         state.active_count, active);
            }
            state.active_count = active;
        }
    }
    c.runtime.WakeWaiters();
}

void nvnWindowGetNumActiveTextures(Call& c) {
    const u64 window = c.args.NextPointer();
    std::scoped_lock lock{c.runtime.window_mutex};
    const auto it = c.runtime.windows.find(window);
    c.ret.SetU32(it != c.runtime.windows.end() ? it->second.active_count : 0);
}

u64 HostNanoseconds(const Call& c) {
    if (c.system != nullptr && Core::Det::ModeActive()) {
        return static_cast<u64>(c.system->CoreTiming().GetGlobalTimeNs().count());
    }
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

WindowSlotRelease SlotRelease(Call& c, u64 window, const Runtime::WindowState& state, u32 slot) {
    const bool acquired = ((state.acquired_mask >> slot) & 1) != 0;
    u64 release = state.avail_ns[slot];
    if (release == SlotOnDisplay && (acquired || state.active_count == 1)) {
        release = state.last_display_ns + state.last_display_period_ns;
    }
    if (release != SlotOnDisplay) {
        release = ReleaseWithExtraLead(release, state.last_display_ns,
                                       state.last_display_period_ns, state.active_count,
                                       state.extra_lead_ns);
        if (state.limited_presents != 0 && state.extra_lead_ns == 0) {
            release = ReleaseWithinLead(release, state.last_display_ns,
                                        state.last_display_period_ns, state.active_count);
        }
    }
    return {
        .acquired = acquired,
        .seq = c.rec.WindowSlotSeq(window, slot),
        .release_ns = release,
    };
}

int TryAcquireSlot(Call& c, u64 window, u64 sync, u64* wait_ns) {
    const u64 completed = c.rec.CompletedSeq();
    const u64 now = HostNanoseconds(c);
    std::scoped_lock lock{c.runtime.window_mutex};
    const auto it = c.runtime.windows.find(window);
    if (it == c.runtime.windows.end()) {
        return -2;
    }
    Runtime::WindowState& state = it->second;
    std::array<WindowSlotRelease, MaxWindowTextures> slots;
    const u32 count = std::min<u32>(state.active_count, MaxWindowTextures);
    for (u32 slot = 0; slot < count; ++slot) {
        slots[slot] = SlotRelease(c, window, state, slot);
    }
    const WindowSlotChoice choice =
        ChooseWindowSlot(std::span{slots}.first(count), completed, now, sync != 0);
    *wait_ns = choice.wait_ns;
    if (choice.slot >= 0) {
        state.acquired_mask |= 1u << choice.slot;
        state.acquire_sync[choice.slot] = sync;
    }
    return choice.slot;
}

template <typename Match>
std::optional<WindowSlotRelease> FindPendingRelease(Call& c, const Match& match) {
    std::scoped_lock lock{c.runtime.window_mutex};
    for (const auto& [window, state] : c.runtime.windows) {
        for (u32 slot = 0; slot < static_cast<u32>(MaxWindowTextures); ++slot) {
            if (((state.acquired_mask >> slot) & 1) != 0 && state.acquire_sync[slot] != 0 &&
                match(window, slot, state.acquire_sync[slot])) {
                return SlotRelease(c, window, state, slot);
            }
        }
    }
    return std::nullopt;
}

template <typename Match>
WindowSyncWait WaitAcquireTextureRelease(Call& c, const Match& match,
                                         std::chrono::nanoseconds timeout) {
    using Clock = std::chrono::steady_clock;
    const auto released = [&] {
        const auto pending = FindPendingRelease(c, match);
        return !pending ||
               WindowSlotReleased(*pending, c.rec.CompletedSeq(), HostNanoseconds(c));
    };
    if (released()) {
        return WindowSyncWait::Ready;
    }
    const bool infinite = timeout.count() < 0;
    const auto deadline = Clock::now() + (infinite ? std::chrono::nanoseconds{0} : timeout);
    while (true) {
        std::chrono::nanoseconds wait{-1};
        bool time_known = false;
        if (const auto pending = FindPendingRelease(c, match);
            pending && pending->seq <= c.rec.CompletedSeq()) {
            const u64 now = HostNanoseconds(c);
            time_known = true;
            wait = std::chrono::nanoseconds{
                pending->release_ns > now ? static_cast<s64>(pending->release_ns - now) : 0};
        }
        if (!infinite) {
            const auto left =
                std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now());
            if (left.count() <= 0) {
                return WindowSyncWait::Expired;
            }
            wait = time_known ? std::min(wait, left) : left;
        }
        const bool woken = c.WaitUntil(
            [&] {
                if (released()) {
                    return true;
                }
                const auto pending = FindPendingRelease(c, match);
                return !time_known && pending && pending->seq <= c.rec.CompletedSeq();
            },
            wait);
        if (released()) {
            return WindowSyncWait::Released;
        }
        if (!woken && !time_known && infinite) {
            return WindowSyncWait::Expired;
        }
        if (c.runtime.HasFailed()) {
            return WindowSyncWait::Expired;
        }
    }
}

bool AcquireTexture(Call& c, u64 window, u64 sync, u64 index_out) {
    int slot = -1;
    while (true) {
        u64 wait_ns = ~u64{0};
        slot = TryAcquireSlot(c, window, sync, &wait_ns);
        if (slot != -1) {
            break;
        }
        u64 next_wait_ns = ~u64{0};
        bool ready;
        {
            ready = c.WaitUntil(
                [&] {
                    next_wait_ns = ~u64{0};
                    slot = TryAcquireSlot(c, window, sync, &next_wait_ns);
                    return slot != -1 || (wait_ns == ~u64{0} && next_wait_ns != ~u64{0});
                },
                wait_ns == ~u64{0} ? std::chrono::nanoseconds{-1}
                                   : std::chrono::nanoseconds{static_cast<s64>(wait_ns)});
        }
        if (ready) {
            if (slot == -1) {
                continue;
            }
            break;
        }
        if (wait_ns == ~u64{0}) {
            return false;
        }
    }
    if (slot < 0) {
        return false;
    }
    if (!c.Store<s32>(index_out, slot)) {
        {
            std::scoped_lock lock{c.runtime.window_mutex};
            if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
                it->second.acquired_mask &= ~(1u << slot);
            }
        }
        c.runtime.WakeWaiters();
        return false;
    }
    return true;
}

void nvnWindowAcquireTexture(Call& c) {
    const u64 window = c.args.NextPointer();
    const u64 sync = c.args.NextPointer();
    const u64 index_out = c.args.NextPointer();
    const bool acquired = AcquireTexture(c, window, sync, index_out);
    if (acquired && sync != 0) {
        c.rec.SyncSetSignaled(sync);
    }
    c.ret.SetU32(acquired ? AcquireSuccess : AcquireError);
}

void nvnQueueAcquireTexture(Call& c) {
    static_cast<void>(c.args.NextPointer());
    const u64 window = c.args.NextPointer();
    const u64 index_out = c.args.NextPointer();
    c.ret.SetU32(AcquireTexture(c, window, 0, index_out) ? 0 : 1);
}

void LogPresentStats(std::chrono::steady_clock::time_point entered,
                     std::chrono::steady_clock::time_point paced) {
    struct Stats {
        long long frame_us{}, max_frame_us{}, hitches{}, pace_us{};
        u32 presents{};
        std::chrono::steady_clock::time_point last_present{};
    };
    static std::mutex mutex;
    static Stats stats;
    const auto to_us = [](auto d) -> long long {
        return std::chrono::duration_cast<std::chrono::microseconds>(d).count();
    };
    std::scoped_lock lock{mutex};
    static Common::BootCounter boot;
    if (boot.First()) {
        stats = {};
    }
    stats.pace_us += to_us(paced - entered);
    if (stats.last_present != std::chrono::steady_clock::time_point{}) {
        const long long frame = to_us(entered - stats.last_present);
        stats.frame_us += frame;
        stats.max_frame_us = std::max(stats.max_frame_us, frame);
        stats.hitches += frame > 100'000 ? 1 : 0;
    }
    stats.last_present = entered;
    if (++stats.presents == 600) {
        LOG_INFO(Service,
                 "nvn last 600 presents: frame {} us (max {}, {} over 100 ms), speed limiter {} us",
                 stats.frame_us / 599, stats.max_frame_us, stats.hitches, stats.pace_us / 600);
        stats = {.last_present = entered};
    }
}

PresentPaceInputs PaceInputsFor(Call& c, s32 present_interval) {
    const bool video = c.system != nullptr && c.system->GetNVDECActive();
    const Kernel::KProcess* const process = c.system ? c.system->ApplicationProcess() : nullptr;
    const bool mkw_adaptive = process &&
                              process->GetProgramId() == Settings::MarioKartWorldProgramId &&
                              process->IsMkwDynamicFpsPatchApplied() &&
                              !Settings::values.mkw_30fps.GetValue();
    const bool fixed_step =
        process == nullptr || process->GetProgramId() == Settings::MarioKartWorldProgramId;
    const auto swap = Service::Nx2DisplayRate::g_state.WindowSwap(present_interval);
    const s32 interval =
        AdaptivePresentInterval(static_cast<s32>(swap.interval), mkw_adaptive, video);
    const u32 cap = Settings::FrameRateCap();
    return {
        .present_interval = interval,
        .display_hz = EmulatedDisplayHz(cap, interval, fixed_step, video, swap.hz),
        .frame_rate_cap = cap,
        .use_speed_limit = Settings::values.use_speed_limit.GetValue(),
        .speed_limit_percent = Settings::SpeedLimit(),
        .video_framerate = Settings::values.use_video_framerate.GetValue() && video,
    };
}

void PacePresent(Call& c, const PresentPaceInputs& pace) {
    const PacePlan plan = PlanPresentPacing(pace);
    if (plan.mode == PaceMode::SpeedLimiter) {
        c.system->SpeedLimiter().DoSpeedLimiting(c.system->CoreTiming().GetGlobalTimeUs());
        return;
    }
    if (plan.mode == PaceMode::None || Core::Det::ModeActive()) {
        return;
    }
    const auto interval = plan.interval;
    thread_local std::chrono::steady_clock::time_point next_present{};
    const auto now = std::chrono::steady_clock::now();
    if (now > next_present + interval) {
        next_present = now;
    } else if (now < next_present) {
        auto& kernel = c.system->Kernel();
        const auto wait = std::chrono::duration_cast<std::chrono::nanoseconds>(next_present - now);
        static_cast<void>(Kernel::GetCurrentThread(kernel).Sleep(
            kernel, kernel.HardwareTimer().GetTick() + wait.count() + 2));
    }
    next_present += interval;
}

void WaitPresentDepth(Call& c, u64 seq) {
    u64 target = 0;
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        if (!c.runtime.present_depth_read) {
            c.runtime.present_depth_read = true;
            const char* value = std::getenv("EDEN_NX2_MAX_FRAMES_IN_FLIGHT");
            if (value == nullptr) {
                value = std::getenv("EDEN_NX2_TRY_MAX_FRAMES_IN_FLIGHT");
            }
            const Kernel::KProcess* const process =
                c.system ? c.system->ApplicationProcess() : nullptr;
            const bool is_mkw =
                process != nullptr && process->GetProgramId() == Settings::MarioKartWorldProgramId;
            if (value == nullptr && is_mkw) {
                c.runtime.present_depth.emplace(2);
                LOG_INFO(Core,
                         "[nvn] MAX_FRAMES_IN_FLIGHT: a present waits until at most 2 "
                         "earlier present(s) are unfinished on the GPU "
                         "(source: Mario Kart World default)");
            } else if (const auto n = ParseMaxFramesInFlight(value)) {
                c.runtime.present_depth.emplace(*n);
                LOG_INFO(Core, "[nvn] MAX_FRAMES_IN_FLIGHT: a present waits until at most {} "
                               "earlier present(s) are unfinished on the GPU (source: {})",
                         *n, value == nullptr ? "default" : "environment");
            } else if (value != nullptr) {
                LOG_INFO(Core, "[nvn] MAX_FRAMES_IN_FLIGHT: extra GPU wait disabled by "
                               "environment ('{}')",
                         value);
            }
        }
        if (!c.runtime.present_depth) {
            return;
        }
        target = c.runtime.present_depth->OnPresent(seq);
    }
    if (target == 0 || c.rec.CompletedSeq() >= target) {
        return;
    }
    if (!c.WaitUntil([&] { return c.rec.CompletedSeq() >= target; }, std::chrono::seconds{1}) &&
        !c.runtime.HasFailed()) {
        static std::atomic<bool> warned{false};
        if (!warned.exchange(true)) {
            LOG_WARNING(Core, "[nvn] MAX_FRAMES_IN_FLIGHT: seq {} not done after 1 s (completed "
                              "{}); the present returns without it",
                        target, c.rec.CompletedSeq());
        }
    }
}

void nvnQueuePresentTexture(Call& c) {
    const u64 queue = c.args.NextPointer();
    const u64 window = c.args.NextPointer();
    const s32 slot = c.args.NextS32();
    static_cast<void>(WaitAcquireTextureRelease(
        c,
        [window, slot](u64 other, u32 index, u64) {
            return other == window && static_cast<s32>(index) == slot;
        },
        std::chrono::nanoseconds{-1}));
    const u64 present_seq =
        slot < 0 ? 0 : c.rec.QueuePresentTexture(queue, window, static_cast<u32>(slot));
    if (present_seq == 0) {
        LOG_ERROR(Core, "[nvn] QueuePresentTexture failed (window {:#x}, slot {})", window, slot);
        if (slot >= 0 && slot < 4) {
            std::scoped_lock lock{c.runtime.window_mutex};
            if (const auto it = c.runtime.windows.find(window); it != c.runtime.windows.end()) {
                it->second.acquired_mask &= ~(1u << slot);
            }
        }
        c.runtime.WakeWaiters();
        return;
    }
    PresentPaceInputs pace;
    {
        std::scoped_lock lock{c.runtime.window_mutex};
        const auto it = c.runtime.windows.find(window);
        pace = PaceInputsFor(c, it != c.runtime.windows.end() ? it->second.present_interval : 1);
        if (it != c.runtime.windows.end()) {
            Runtime::WindowState& state = it->second;
            state.acquired_mask &= ~(1u << slot);
            ++state.presents;
            const u64 now = HostNanoseconds(c);
            const u64 period = ScaledDisplayPeriodNs(
                DisplayPeriodNs(pace.display_hz) *
                    static_cast<u64>(std::max(pace.present_interval, 0)),
                pace);
            const u64 display = state.last_display_ns == 0 ? now : std::max(state.last_display_ns + period, now);
            if (state.displayed_slot >= 0 && state.displayed_slot != slot &&
                state.displayed_slot < 4) {
                state.avail_ns[state.displayed_slot] = display;
            }
            state.avail_ns[slot] = SlotOnDisplay;
            state.displayed_slot = slot;
            state.last_display_ns = display;
            state.last_lead_ns = display - now;
            state.last_display_period_ns = period;
            state.extra_lead_ns = WindowLeadAfterPresent(state.extra_lead_ns, period);
            state.limited_presents -= state.limited_presents != 0 ? 1 : 0;
        }
    }
    c.runtime.WakeWaiters();
    const u64 presents = c.runtime.presents.fetch_add(1, std::memory_order_relaxed) + 1;
    if (presents <= 4 || presents % 600 == 0) {
        LOG_INFO(Core, "[nvn] present #{} (window {:#x}, slot {})", presents, window, slot);
    }
    Core::g_nx2_present_count.fetch_add(1, std::memory_order_relaxed);
    if (Core::Det::Enabled() && c.system != nullptr) {
        Core::Det::OnPresent(*c.system);
    }
    Nx2Sampler::NotePresent();
    WaitPresentDepth(c, present_seq);
    if (c.system != nullptr) {
        const auto entered = std::chrono::steady_clock::now();
        PacePresent(c, pace);
        const auto paced = std::chrono::steady_clock::now();
        if (const Kernel::KProcess* const process = c.system->ApplicationProcess();
            process != nullptr) {
            static Service::Nx2FrameInterval::Driver frame_interval;
            static Common::BootCounter boot;
            if (boot.First()) {
                frame_interval = {};
            }
            frame_interval.Update(c.system->ApplicationMemory(), *process,
                                  Core::Det::PacingNow(*c.system));
        }
        Common::FrameStats::AddStall(
            Common::FrameStats::Cause::GuestPace,
            static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(paced - entered).count()));
        Common::FrameStats::OnPresent(entered);
        VideoCommon::Nx2Spikes::OnPresent(entered, entered, entered, paced);
        Common::DiagRequest::Poll(entered);
        Core::PerfStats& perf = c.system->GetPerfStats();
        perf.EndSystemFrame();
        perf.EndGameFrame();
        perf.BeginSystemFrame();
        LogPresentStats(entered, paced);
        if (const auto* const process = c.system->ApplicationProcess(); process != nullptr) {
            if (const u64 address = process->GetOotDeltaAddress(); address != 0) {
                c.system->ApplicationMemory().Write32(
                    address,
                    std::bit_cast<u32>(oot_frame_delta.Update(Core::Det::PacingNow(*c.system))));
            }
        }
    }
}

}

WindowSyncWait WaitWindowSync(Call& c, u64 sync, std::chrono::nanoseconds timeout) {
    return WaitAcquireTextureRelease(
        c, [sync](u64, u32, u64 other) { return other == sync; }, timeout);
}

void RestoreWindowHdrRequest(Call& c, u64 window, u32 color_space) {
    PublishWindowRequest(c, window, color_space, window + WindowHdrDisplayMetadata);
}

void RegisterWindowFunctions(Registry& registry) {
    NVN_HLE(registry, nvnWindowBuilderSetDefaults);
    NVN_HLE(registry, nvnWindowBuilderSetDevice);
    NVN_HLE(registry, nvnWindowBuilderSetNativeWindow);
    NVN_HLE(registry, nvnWindowBuilderSetTextures);
    NVN_HLE(registry, nvnWindowBuilderSetPresentInterval);
    NVN_HLE(registry, nvnWindowBuilderSetNumActiveTextures);
    NVN_HLE(registry, nvnWindowBuilderGetDevice);
    NVN_HLE(registry, nvnWindowBuilderGetNumTextures);
    NVN_HLE(registry, nvnWindowBuilderGetTexture);
    NVN_HLE(registry, nvnWindowBuilderGetNativeWindow);
    NVN_HLE(registry, nvnWindowBuilderGetPresentInterval);
    NVN_HLE(registry, nvnWindowBuilderGetNumActiveTextures);
    NVN_HLE(registry, nvnWindowBuilderGetColorSpace);
    NVN_HLE(registry, nvnWindowBuilderGetHdrContentMetadata);
    NVN_HLE(registry, nvnWindowBuilderGetHdrDisplayMetadata);
    NVN_HLE(registry, nvnWindowBuilderSetColorSpace);
    NVN_HLE(registry, nvnWindowBuilderSetHdrContentMetadata);
    NVN_HLE(registry, nvnWindowBuilderSetHdrDisplayMetadata);
    NVN_HLE(registry, nvnWindowGetHdrContentMetadata);
    NVN_HLE(registry, nvnWindowGetHdrDisplayMetadata);
    NVN_HLE(registry, nvnWindowSetHdrContentMetadata);
    NVN_HLE(registry, nvnWindowSetHdrDisplayMetadata);
    NVN_HLE(registry, nvnWindowInitialize);
    NVN_HLE(registry, nvnWindowFinalize);
    NVN_HLE(registry, nvnWindowSetDebugLabel);
    NVN_HLE(registry, nvnWindowAcquireTexture);
    NVN_HLE(registry, nvnWindowGetNativeWindow);
    NVN_HLE(registry, nvnWindowGetPresentInterval);
    NVN_HLE(registry, nvnWindowSetPresentInterval);
    NVN_HLE(registry, nvnWindowSetCrop);
    NVN_HLE(registry, nvnWindowGetCrop);
    NVN_HLE(registry, nvnWindowSetNumActiveTextures);
    NVN_HLE(registry, nvnWindowGetNumActiveTextures);
    NVN_HLE(registry, nvnWindowGetNumTextures);
    NVN_HLE(registry, nvnQueueAcquireTexture);
    NVN_HLE(registry, nvnQueuePresentTexture);
}

}
