// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/renderer/memory/pool_mapper.h"
#include "audio_core/renderer/sink/circular_buffer_sink_info.h"
#include "audio_core/renderer/sink/sink_context.h"
#include "common/savestate/archive.h"

namespace {

using namespace AudioCore::Renderer;
using Common::SaveState::Archive;

constexpr u32 SinkCount = 3;
constexpr u32 SinkIndex = 1;
constexpr u32 FrameBytes = 2 * 240 * sizeof(s16);

struct Sinks {
    Sinks() {
        context.Initialize(infos, SinkCount);
    }

    void UseCircularSink() {
        std::construct_at(reinterpret_cast<CircularBufferSinkInfo*>(&infos[SinkIndex]));
    }

    u32 Update() {
        SinkInfoBase::InParameter params{};
        params.type = SinkInfoBase::Type::CircularBufferSink;
        params.in_use = true;
        params.circular_buffer.cpu_address = 0x10000;
        params.circular_buffer.size = FrameBytes * 4;
        params.circular_buffer.input_count = 2;
        params.circular_buffer.sample_count = 240;
        BehaviorInfo::ErrorInfo error{};
        SinkInfoBase::OutStatus status{};
        infos[SinkIndex].Update(error, status, params, PoolMapper{nullptr, true});
        return status.writeOffset;
    }

    s32 Position() {
        return reinterpret_cast<SinkInfoBase::CircularBufferState*>(infos[SinkIndex].GetState())
            ->current_pos;
    }

    std::array<SinkInfoBase, SinkCount> infos{};
    SinkContext context;
};

std::vector<u8> Capture(SinkContext& context) {
    auto ar = Archive::ForWrite();
    context.CaptureForSaveState(ar);
    return ar.TakeBuffer();
}

bool Restore(SinkContext& context, const std::vector<u8>& data, bool apply) {
    auto ar = Archive::ForRead(data);
    std::string error;
    return context.RestoreForSaveState(ar, error, apply);
}

}

TEST_CASE("A circular buffer sink continues at its saved position", "[audio_core][savestate]") {
    Sinks saved;
    saved.UseCircularSink();
    saved.Update();
    for (int frame = 0; frame < 7; ++frame) {
        saved.infos[SinkIndex].UpdateForCommandGeneration();
    }
    REQUIRE(saved.Position() == static_cast<s32>(FrameBytes * 3));
    const auto data = Capture(saved.context);

    Sinks loaded;
    REQUIRE(Restore(loaded.context, data, false));
    CHECK(loaded.infos[SinkIndex].GetType() == SinkInfoBase::Type::Invalid);
    REQUIRE(Restore(loaded.context, data, true));
    CHECK(loaded.infos[SinkIndex].GetType() == SinkInfoBase::Type::CircularBufferSink);
    CHECK_FALSE(loaded.infos[SinkIndex].IsUsed());
    CHECK(Capture(loaded.context) == data);

    CHECK(loaded.Update() == saved.Update());
    CHECK(loaded.infos[SinkIndex].IsUsed());
    CHECK(loaded.Position() == saved.Position());
    loaded.infos[SinkIndex].UpdateForCommandGeneration();
    saved.infos[SinkIndex].UpdateForCommandGeneration();
    CHECK(loaded.Position() == saved.Position());
    CHECK(loaded.Update() == saved.Update());
}

TEST_CASE("Damaged sink data is refused", "[audio_core][savestate]") {
    Sinks saved;
    saved.UseCircularSink();
    saved.Update();
    auto data = Capture(saved.context);

    Sinks loaded;
    std::vector<u8> longer = data;
    longer.push_back(0);
    CHECK_FALSE(Restore(loaded.context, longer, true));

    SinkContext smaller;
    smaller.Initialize(loaded.infos, SinkIndex);
    CHECK_FALSE(Restore(smaller, data, true));

    reinterpret_cast<SinkInfoBase::CircularBufferState*>(saved.infos[SinkIndex].GetState())
        ->current_pos = static_cast<s32>(FrameBytes * 4);
    CHECK_FALSE(Restore(loaded.context, Capture(saved.context), true));
    CHECK(loaded.infos[SinkIndex].GetType() == SinkInfoBase::Type::Invalid);
}
