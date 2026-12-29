// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/adsp/apps/audio_renderer/command_list_processor.h"
#include "audio_core/common/feature_support.h"
#include "audio_core/renderer/behavior/behavior_info.h"
#include "audio_core/renderer/behavior/info_updater.h"
#include "audio_core/renderer/command/effect/delay.h"
#include "audio_core/renderer/command/effect/i3dl2_reverb.h"
#include "audio_core/renderer/command/effect/light_limiter.h"
#include "audio_core/renderer/command/effect/reverb.h"
#include "audio_core/renderer/effect/effect_context.h"
#include "audio_core/renderer/effect/effect_info_base.h"
#include "audio_core/renderer/effect/effect_result_state.h"
#include "audio_core/renderer/effect/light_limiter.h"

namespace {

using namespace AudioCore;
using namespace AudioCore::Renderer;

constexpr u32 SampleCount = 240;
constexpr s32 InputSample = 8192;

template <typename Info, typename Command>
std::vector<s32> ProcessWithEmptyState(Command& command) {
    using State = typename Info::State;
    auto state = std::make_unique<State>();
    std::vector<s32> buffers(SampleCount * 2, InputSample);
    std::fill(buffers.begin() + SampleCount, buffers.end(), 0);

    ADSP::AudioRenderer::CommandListProcessor processor;
    processor.sample_count = SampleCount;
    processor.mix_buffers = buffers;

    command.inputs[0] = 0;
    command.outputs[0] = 1;
    command.parameter.channel_count = 1;
    command.parameter.channel_count_max = 1;
    command.parameter.state = EffectInfoBase::ParameterState::Updated;
    command.state = reinterpret_cast<CpuAddr>(state.get());
    command.effect_enabled = true;
    command.Process(processor);
    command.Process(processor);
    return {buffers.begin() + SampleCount, buffers.end()};
}

bool HasSound(const std::vector<s32>& samples) {
    return std::ranges::any_of(samples, [](s32 sample) { return sample != 0; });
}

}

TEST_CASE("Audio effects without state initialize on their first command", "[audio_core]") {
    SECTION("light limiter") {
        LightLimiterVersion1Command command{};
        command.parameter.look_ahead_samples_min = 64;
        command.parameter.look_ahead_samples_max = 64;
        command.parameter.threshold = 1.0f;
        command.parameter.input_gain = 1.0f;
        command.parameter.output_gain = 1.0f;
        command.parameter.attack_coeff = 0.1f;
        command.parameter.release_coeff = 0.1f;
        CHECK(HasSound(ProcessWithEmptyState<LightLimiterInfo>(command)));
    }
    SECTION("delay") {
        DelayCommand command{};
        command.parameter.delay_time_max = 10;
        command.parameter.delay_time = 1;
        command.parameter.sample_rate = Common::FixedPoint<18, 14>{48.0};
        command.parameter.dry_gain = 1.0f;
        CHECK(HasSound(ProcessWithEmptyState<DelayInfo>(command)));
    }
    SECTION("reverb") {
        ReverbCommand command{};
        command.parameter.sample_rate = 48000;
        command.parameter.dry_gain = 1 << 14;
        command.parameter.decay_time = 1 << 14;
        CHECK(HasSound(ProcessWithEmptyState<ReverbInfo>(command)));
    }
    SECTION("I3DL2 reverb") {
        I3dl2ReverbCommand command{};
        command.parameter.sample_rate = 48000;
        command.parameter.dry_gain = 1.0f;
        command.parameter.late_reverb_decay_time = 1.0f;
        command.parameter.late_reverb_HF_decay_ratio = 0.5f;
        command.parameter.reference_HF = 5000.0f;
        CHECK(HasSound(ProcessWithEmptyState<I3dl2ReverbInfo>(command)));
    }
}

TEST_CASE("The first audio update after a save state load renews every effect", "[audio_core]") {
    constexpr std::size_t HeaderSize = 0x40;
    constexpr std::size_t InputSize = HeaderSize + sizeof(EffectInfoBase::InParameterVersion2);
    alignas(16) std::array<u8, InputSize> input{};
    alignas(16) std::array<u8, HeaderSize + sizeof(EffectInfoBase::OutStatusVersion2)> output{};

    const u32 effects_size = sizeof(EffectInfoBase::InParameterVersion2);
    std::memcpy(input.data() + 0x14, &effects_size, sizeof(effects_size));

    EffectInfoBase::InParameterVersion2 in_param{};
    in_param.type = EffectInfoBase::Type::LightLimiter;
    in_param.enabled = true;
    LightLimiterInfo::ParameterVersion2 specific{};
    specific.state = EffectInfoBase::ParameterState::Updated;
    std::memcpy(in_param.specific.data(), &specific, sizeof(specific));
    std::memcpy(input.data() + HeaderSize, &in_param, sizeof(in_param));

    BehaviorInfo behavior;
    behavior.SetUserLibRevision(behavior.GetProcessRevision());
    REQUIRE(behavior.IsEffectInfoVersion2Supported());

    const auto update = [&](bool after_load) {
        auto info = std::make_unique<EffectInfoBase>();
        std::array<EffectResultState, 1> cpu_results{};
        std::array<EffectResultState, 1> dsp_results{};
        EffectContext context;
        context.Initialize({info.get(), 1}, 1, cpu_results, dsp_results, dsp_results.size());
        InfoUpdater updater{input, output, nullptr, behavior};
        updater.renew_effects = after_load;
        REQUIRE(updater.UpdateEffects(context, true, {}, 0).IsSuccess());
        const auto* parameter =
            reinterpret_cast<const LightLimiterInfo::ParameterVersion2*>(info->GetParameter());
        return parameter->state;
    };

    CHECK(update(true) == EffectInfoBase::ParameterState::Initialized);
    CHECK(update(false) == EffectInfoBase::ParameterState::Updated);
}

TEST_CASE("The voice time limit only applies where the cost tables are known", "[audio_core]") {
    BehaviorInfo behavior;
    behavior.SetUserLibRevision(EncodeRevision(CurrentRevision, false));
    CHECK(behavior.IsProcessingTimeEstimateKnown());
    behavior.SetUserLibRevision(EncodeRevision(NativeCurrentRevision, true));
    CHECK_FALSE(behavior.IsProcessingTimeEstimateKnown());
}
