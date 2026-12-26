// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <memory>
#include <vector>

#include "audio_core/renderer/sink/circular_buffer_sink_info.h"
#include "audio_core/renderer/sink/sink_context.h"
#include "common/savestate/archive.h"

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
