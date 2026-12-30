// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "audio_core/renderer/sink.h"

#include <memory>
#include <vector>

#include "common/savestate/archive.h"
#include "audio_core/renderer/memory.h"
#include "audio_core/renderer/upsampler.h"

namespace AudioCore::Renderer {

CircularBufferSinkInfo::CircularBufferSinkInfo() {
    state.fill(0);
    parameter.fill(0);
    type = Type::CircularBufferSink;

    auto state_{reinterpret_cast<CircularBufferState*>(state.data())};
    state_->address_info.Setup(0, 0);
}

void CircularBufferSinkInfo::CleanUp() {
    parameter.fill(0);
    type = Type::Invalid;
}

void CircularBufferSinkInfo::Update(BehaviorInfo::ErrorInfo& error_info, OutStatus& out_status,
                                    const InParameter& in_params, const PoolMapper& pool_mapper) {
    const auto& buffer_params{in_params.circular_buffer};
    auto current_params{reinterpret_cast<CircularBufferInParameter*>(parameter.data())};
    auto current_state{reinterpret_cast<CircularBufferState*>(state.data())};

    if (in_use == in_params.in_use && !buffer_unmapped) {
        error_info.error_code = ResultSuccess;
        error_info.address = CpuAddr(0);
        out_status.writeOffset = current_state->last_pos2;
        return;
    }

    node_id = in_params.node_id;
    in_use = in_params.in_use;

    if (in_use) {
        buffer_unmapped =
            !pool_mapper.TryAttachBuffer(error_info, current_state->address_info,
                                         buffer_params.cpu_address, buffer_params.size);
    }
    *current_params = buffer_params;
    out_status.writeOffset = current_state->last_pos2;
}

void CircularBufferSinkInfo::UpdateForCommandGeneration() {
    if (in_use) {
        auto params{reinterpret_cast<CircularBufferInParameter*>(parameter.data())};
        auto state_{reinterpret_cast<CircularBufferState*>(state.data())};

        const auto pos{state_->current_pos};
        state_->last_pos2 = state_->last_pos;
        state_->last_pos = pos;

        state_->current_pos += static_cast<s32>(params->input_count * params->sample_count *
                                                GetSampleFormatByteSize(SampleFormat::PcmInt16));
        if (params->size > 0) {
            state_->current_pos %= params->size;
        }
    }
}

}

namespace AudioCore::Renderer {

DeviceSinkInfo::DeviceSinkInfo() {
    state.fill(0);
    parameter.fill(0);
    type = Type::DeviceSink;
}

void DeviceSinkInfo::CleanUp() {
    auto state_{reinterpret_cast<DeviceState*>(state.data())};

    if (state_->upsampler_info) {
        state_->upsampler_info->manager->Free(state_->upsampler_info);
        state_->upsampler_info = nullptr;
    }

    parameter.fill(0);
    type = Type::Invalid;
}

void DeviceSinkInfo::Update(BehaviorInfo::ErrorInfo& error_info, OutStatus& out_status,
                            const InParameter& in_params,
                            [[maybe_unused]] const PoolMapper& pool_mapper) {

    const auto device_params{reinterpret_cast<const DeviceInParameter*>(&in_params.device)};
    auto current_params{reinterpret_cast<DeviceInParameter*>(parameter.data())};

    if (in_use == in_params.in_use) {
        current_params->downmix_enabled = device_params->downmix_enabled;
        current_params->downmix_coeff = device_params->downmix_coeff;
    } else {
        type = in_params.type;
        in_use = in_params.in_use;
        node_id = in_params.node_id;
        *current_params = *device_params;
    }

    auto current_state{reinterpret_cast<DeviceState*>(state.data())};

    for (size_t i = 0; i < current_state->downmix_coeff.size(); i++) {
        current_state->downmix_coeff[i] = current_params->downmix_coeff[i];
    }

    std::memset(&out_status, 0, sizeof(OutStatus));
    error_info.error_code = ResultSuccess;
    error_info.address = CpuAddr(0);
}

void DeviceSinkInfo::UpdateForCommandGeneration() {}

}

namespace AudioCore::Renderer {

namespace {
struct SavedCircularSink {
    u32 index;
    u32 size;
    u32 current_pos;
    u32 last_pos;
    u32 last_pos2;
};
}

void SinkContext::Initialize(std::span<SinkInfoBase> sink_infos_, const u32 sink_count_) {
    sink_infos = sink_infos_;
    sink_count = sink_count_;
}

SinkInfoBase* SinkContext::GetInfo(const u32 index) {
    return &sink_infos[index];
}

u32 SinkContext::GetCount() const {
    return sink_count;
}

void SinkContext::CaptureForSaveState(Common::SaveState::Archive& ar) {
    std::vector<SavedCircularSink> saved;
    for (u32 i = 0; i < sink_count; ++i) {
        auto& sink = sink_infos[i];
        if (sink.GetType() != SinkInfoBase::Type::CircularBufferSink) {
            continue;
        }
        const auto& params =
            *reinterpret_cast<const SinkInfoBase::CircularBufferInParameter*>(sink.GetParameter());
        const auto& state =
            *reinterpret_cast<const SinkInfoBase::CircularBufferState*>(sink.GetState());
        if (params.size != 0) {
            saved.push_back({i, params.size, static_cast<u32>(state.current_pos), state.last_pos,
                             state.last_pos2});
        }
    }
    ar.Do(saved);
}

bool SinkContext::RestoreForSaveState(Common::SaveState::Archive& ar, std::string& error,
                                      bool apply) {
    std::vector<SavedCircularSink> saved;
    ar.Do(saved);
    if (!ar.Ok() || ar.Remaining() != 0) {
        error = "sink data is damaged";
        return false;
    }
    for (const auto& sink : saved) {
        if (sink.index >= sink_count) {
            error = "a saved sink is out of range";
            return false;
        }
        if (sink.current_pos >= sink.size || sink.last_pos >= sink.size ||
            sink.last_pos2 >= sink.size) {
            error = "a saved sink position is outside its buffer";
            return false;
        }
    }
    if (!apply) {
        return true;
    }
    for (const auto& sink : saved) {
        auto* info =
            std::construct_at(reinterpret_cast<CircularBufferSinkInfo*>(&sink_infos[sink.index]));
        auto& state = *reinterpret_cast<SinkInfoBase::CircularBufferState*>(info->GetState());
        auto& params =
            *reinterpret_cast<SinkInfoBase::CircularBufferInParameter*>(info->GetParameter());
        params.size = sink.size;
        state.current_pos = static_cast<s32>(sink.current_pos);
        state.last_pos = sink.last_pos;
        state.last_pos2 = sink.last_pos2;
    }
    return true;
}

}

namespace AudioCore::Renderer {

void SinkInfoBase::CleanUp() {
    type = Type::Invalid;
}

void SinkInfoBase::Update(BehaviorInfo::ErrorInfo& error_info, OutStatus& out_status,
                          [[maybe_unused]] const InParameter& in_params,
                          [[maybe_unused]] const PoolMapper& pool_mapper) {
    std::memset(&out_status, 0, sizeof(OutStatus));
    error_info.error_code = ResultSuccess;
    error_info.address = CpuAddr(0);
}

void SinkInfoBase::UpdateForCommandGeneration() {}

SinkInfoBase::DeviceState* SinkInfoBase::GetDeviceState() {
    return reinterpret_cast<DeviceState*>(state.data());
}

SinkInfoBase::Type SinkInfoBase::GetType() const {
    return type;
}

bool SinkInfoBase::IsUsed() const {
    return in_use;
}

bool SinkInfoBase::ShouldSkip() const {
    return buffer_unmapped;
}

u32 SinkInfoBase::GetNodeId() const {
    return node_id;
}

u8* SinkInfoBase::GetState() {
    return state.data();
}

u8* SinkInfoBase::GetParameter() {
    return parameter.data();
}

}
