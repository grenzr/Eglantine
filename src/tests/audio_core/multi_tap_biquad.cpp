// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "audio_core/adsp/apps/audio_renderer/command_list_processor.h"
#include "audio_core/renderer/command/effect/biquad_filter.h"
#include "audio_core/renderer/command/effect/multi_tap_biquad_filter.h"
#include "audio_core/renderer/voice/voice_state.h"

namespace {

using namespace AudioCore;
using namespace AudioCore::Renderer;

constexpr u32 SampleCount = 240;
constexpr s16 InputBuffer = 0;
constexpr s16 OutputBuffer = 1;

using FilterStates = std::array<VoiceState::BiquadFilterState, MaxBiquadFilters>;

MultiTapBiquadFilterCommand MakeCommand(FilterStates& states, bool use_float_coefficients) {
    MultiTapBiquadFilterCommand command{};
    command.biquads[0].b = {8192, 4096, 0};
    command.biquads[0].a = {4096, 0};
    command.biquads[1].b = {4096, 0, 8192};
    command.biquads[1].a = {0, 2048};
    command.biquads_float[0].numerator = {0.5f, 0.25f, 0.0f};
    command.biquads_float[0].denominator = {0.25f, 0.0f};
    command.biquads_float[1].numerator = {0.25f, 0.0f, 0.5f};
    command.biquads_float[1].denominator = {0.0f, 0.125f};
    for (u32 i = 0; i < MaxBiquadFilters; i++) {
        command.states[i] = reinterpret_cast<CpuAddr>(&states[i]);
        command.needs_init[i] = true;
    }
    command.filter_tap_count = MaxBiquadFilters;
    command.use_float_coefficients = use_float_coefficients;
    return command;
}

std::vector<s32> MakeBuffers() {
    std::vector<s32> buffers(SampleCount * 2);
    for (u32 i = 0; i < SampleCount; i++) {
        buffers[i] = static_cast<s32>((i * 7919) % 65536) - 32768;
    }
    return buffers;
}

std::vector<s32> Run(MultiTapBiquadFilterCommand& command, std::vector<s32>& buffers, s16 output) {
    ADSP::AudioRenderer::CommandListProcessor processor;
    processor.sample_count = SampleCount;
    processor.mix_buffers = buffers;
    command.input = InputBuffer;
    command.output = output;
    command.Process(processor);
    const auto begin = buffers.begin() + output * SampleCount;
    return {begin, begin + SampleCount};
}

std::vector<s32> RunSingleFilters(MultiTapBiquadFilterCommand& command, u32 tap_count) {
    std::vector<s32> samples = MakeBuffers();
    samples.resize(SampleCount);
    for (u32 i = 0; i < tap_count; i++) {
        VoiceState::BiquadFilterState state{};
        if (command.use_float_coefficients) {
            ApplyBiquadFilterFloat2(samples, samples, command.biquads_float[i].numerator,
                                    command.biquads_float[i].denominator, state, SampleCount);
        } else {
            ApplyBiquadFilterFloat(samples, samples, command.biquads[i].b, command.biquads[i].a,
                                   state, SampleCount);
        }
    }
    return samples;
}

void CheckTapsAreChained(bool use_float_coefficients) {
    FilterStates states{};
    auto command = MakeCommand(states, use_float_coefficients);
    const auto expected = RunSingleFilters(command, MaxBiquadFilters);

    auto separate_buffers = MakeBuffers();
    CHECK(Run(command, separate_buffers, OutputBuffer) == expected);
    const auto original = MakeBuffers();
    CHECK(std::equal(original.begin(), original.begin() + SampleCount, separate_buffers.begin()));

    auto shared_buffers = MakeBuffers();
    CHECK(Run(command, shared_buffers, InputBuffer) == expected);
}

}

TEST_CASE("Multi-tap biquad filter feeds each tap from the previous one", "[audio_core]") {
    SECTION("fixed-point coefficients") {
        CheckTapsAreChained(false);
    }
    SECTION("float coefficients") {
        CheckTapsAreChained(true);
    }
}

TEST_CASE("Multi-tap biquad filter with one tap applies only the first filter", "[audio_core]") {
    FilterStates states{};
    auto command = MakeCommand(states, false);
    command.filter_tap_count = 1;
    const auto expected = RunSingleFilters(command, 1);
    auto buffers = MakeBuffers();
    CHECK(Run(command, buffers, OutputBuffer) == expected);
}
