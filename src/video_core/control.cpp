// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "video_core/control.h"

#include <algorithm>

#include "common/assert.h"
#include "core/core.h"
#include "video_core/engines/puller.h"
#include "video_core/gpu.h"
#include "video_core/gpu_split.h"
#include "video_core/macro.h"
#include "video_core/memory_manager.h"
#include "video_core/nx2.h"

namespace Tegra::Control {
namespace {

constexpr u32 Nvk3DSubchannel = 0;
constexpr u32 NvkComputeSubchannel = 1;
constexpr u32 NvkM2mfSubchannel = 2;
constexpr u32 Nvk2DSubchannel = 3;
constexpr u32 NvkCopySubchannel = 4;

std::shared_ptr<NativeMacroContext> Nx2MacroContext() {
    static const auto context = [] {
        auto created = std::make_shared<NativeMacroContext>();
        created->engine.native_turing = true;
        created->compute_engine.native_turing = true;
        return created;
    }();
    return context;
}

void BindNvkDefaultSubchannels(ChannelState::Payload& payload) {
    auto& dma_pusher = payload.dma_pusher;
    dma_pusher.BindSubchannel(&payload.maxwell_3d, Nvk3DSubchannel, Engines::EngineTypes::Maxwell3D);
    dma_pusher.BindSubchannel(&payload.kepler_compute, NvkComputeSubchannel,
                              Engines::EngineTypes::KeplerCompute);
    dma_pusher.BindSubchannel(&payload.kepler_memory, NvkM2mfSubchannel,
                              Engines::EngineTypes::KeplerMemory);
    dma_pusher.BindSubchannel(&payload.fermi_2d, Nvk2DSubchannel, Engines::EngineTypes::Fermi2D);
    dma_pusher.BindSubchannel(&payload.maxwell_dma, NvkCopySubchannel,
                              Engines::EngineTypes::MaxwellDMA);
}

}

ChannelState::Payload::Payload(Core::System& system, MemoryManager& memory_manager, ChannelState& channel_state)
    : maxwell_3d(memory_manager)
    , fermi_2d(memory_manager)
    , kepler_compute(memory_manager)
    , maxwell_dma(memory_manager)
    , kepler_memory(memory_manager)
    , nv01_timer(memory_manager)
    , dma_pusher(system, memory_manager, channel_state)
{}

ChannelState::ChannelState(s32 bind_id_)
    : bind_id{bind_id_}
{}

void ChannelState::Init(Core::System& system, u64 program_id_) {
    ASSERT(memory_manager);
    program_id = program_id_;
    payload.emplace(system, *memory_manager, *this);
    BindNvkDefaultSubchannels(*payload);
    if (g_nx2_ampere) {
        memory_manager->EnableNativeTiling();
        const auto macros = Nx2MacroContext();
        payload->maxwell_3d.SetNativeMacroContext(macros);
        payload->maxwell_3d.SetNativeTuringMacroMode(true);
        payload->kepler_compute.SetNativeMacroMode(&macros->engine, macros->positions,
                                                   macros.get());
        payload->kepler_compute.SetNativeDataRam(&payload->maxwell_3d.GetNativeDataRam());
    }
    initialized = true;
}

void ChannelState::BindRasterizer(VideoCore::RasterizerInterface* rasterizer) {
    payload->dma_pusher.BindRasterizer(rasterizer);
    memory_manager->BindRasterizer(rasterizer);
    payload->maxwell_3d.BindRasterizer(rasterizer);
    payload->fermi_2d.BindRasterizer(rasterizer);
    payload->kepler_memory.BindRasterizer(rasterizer);
    payload->kepler_compute.BindRasterizer(rasterizer);
    payload->maxwell_dma.BindRasterizer(rasterizer);
}

}

#include "video_core/channel_state_cache.inc"

namespace VideoCommon {

ChannelInfo::ChannelInfo(Tegra::Control::ChannelState& channel_state)
    : maxwell3d{channel_state.payload->maxwell_3d}
    , kepler_compute{channel_state.payload->kepler_compute}
    , gpu_memory{*channel_state.memory_manager}
    , program_id{channel_state.program_id}
  {}

template class VideoCommon::ChannelSetupCaches<VideoCommon::ChannelInfo>;

}

namespace Tegra::Control {

void Scheduler::BindChannel(GPU& gpu, s32 bind_id) {
    if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
        split.Defer(
            [this, gpu_ptr = &gpu, bind_id] {
                std::scoped_lock lk{scheduling_guard};
                gpu_ptr->BindChannel(bind_id);
            },
            VideoCommon::GpuSplit::Effect::None, VideoCommon::GpuSplit::FastDrawNeutral);
        return;
    }
    std::scoped_lock lk{scheduling_guard};
    gpu.BindChannel(bind_id);
}

void Scheduler::Push(GPU& gpu, s32 channel, CommandList&& entries) {
    std::shared_ptr<ChannelState> channel_state;
    {
        std::unique_lock lk(scheduling_guard);
        auto it = channels.find(channel);
        ASSERT(it != channels.end());
        channel_state = it->second;
    }
    BindChannel(gpu, channel_state->bind_id);
    channel_state->payload->dma_pusher.Push(std::move(entries));
    channel_state->payload->dma_pusher.DispatchCalls();
    if (channel_state->payload->dma_pusher.HasPendingAcquire() &&
        std::find(pending_channels.begin(), pending_channels.end(), channel_state) ==
            pending_channels.end()) {
        pending_channels.push_back(channel_state);
        any_pending.store(true, std::memory_order_release);
    }
    if (!pending_channels.empty()) {
        ResumePending(gpu);
    }
}

bool Scheduler::ResumePending(GPU& gpu) {
    bool any_moved = false;
    for (bool progress = true; progress;) {
        progress = false;
        for (const auto& state : pending_channels) {
            auto& dma_pusher = state->payload->dma_pusher;
            if (!dma_pusher.system.IsPoweredOn()) {
                return any_moved;
            }
            if (!dma_pusher.HasPendingAcquire() || !dma_pusher.CanResumeAcquire()) {
                continue;
            }
            BindChannel(gpu, state->bind_id);
            dma_pusher.DispatchCalls();
            if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
                split.Publish();
            }
            progress = true;
            any_moved = true;
        }
    }
    if (any_moved) {
        if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
            split.Publish();
        }
    }
    std::erase_if(pending_channels, [&gpu](const auto& state) {
        if (state->payload->dma_pusher.HasPendingAcquire()) {
            return false;
        }
        if (state->closing) {
            const s32 channel = state->bind_id;
            if (auto& split = VideoCommon::GpuSplit::Get(); split.Active()) {
                split.Defer([&gpu, channel] { gpu.ReleaseDispatchedChannel(channel); },
                            VideoCommon::GpuSplit::Effect::None,
                            VideoCommon::GpuSplit::FastDrawNeutral);
            } else {
                gpu.ReleaseDispatchedChannel(channel);
            }
        }
        return true;
    });
    any_pending.store(!pending_channels.empty(), std::memory_order_release);
    return any_moved;
}

void Scheduler::DeclareChannel(std::shared_ptr<ChannelState> new_channel) {
    s32 channel = new_channel->bind_id;
    std::unique_lock lk(scheduling_guard);
    channels.emplace(channel, new_channel);
}

bool Scheduler::CloseChannel(s32 channel) {
    std::scoped_lock lk{scheduling_guard};
    const auto it = channels.find(channel);
    if (it == channels.end()) {
        return false;
    }
    it->second->closing = true;
    const bool drained = std::ranges::find(pending_channels, it->second) == pending_channels.end();
    channels.erase(it);
    return drained;
}

}
