// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "audio_core/renderer/command/resample.h"

#include <algorithm>
#include <array>
#include <iterator>

#include "audio_core/adsp/apps/audio_renderer.h"
#include "audio_core/renderer/dsp/xspe_dsp.h"
#include "audio_core/renderer/upsampler.h"
#include "common/assert.h"

namespace AudioCore::Renderer {

void DownMix6chTo2chCommand::Dump(
    [[maybe_unused]] const AudioRenderer::CommandListProcessor& processor, std::string& string) {
    string += fmt::format("DownMix6chTo2chCommand\n\tinputs:  ");
    for (u32 i = 0; i < MaxChannels; i++) {
        string += fmt::format("{:02X}, ", inputs[i]);
    }
    string += "\n\toutputs: ";
    for (u32 i = 0; i < MaxChannels; i++) {
        string += fmt::format("{:02X}, ", outputs[i]);
    }
    string += "\n";
}

void DownMix6chTo2chCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto in_front_left{
        processor.mix_buffers.subspan(inputs[0] * processor.sample_count, processor.sample_count)};
    auto in_front_right{
        processor.mix_buffers.subspan(inputs[1] * processor.sample_count, processor.sample_count)};
    auto in_center{
        processor.mix_buffers.subspan(inputs[2] * processor.sample_count, processor.sample_count)};
    auto in_lfe{
        processor.mix_buffers.subspan(inputs[3] * processor.sample_count, processor.sample_count)};
    auto in_back_left{
        processor.mix_buffers.subspan(inputs[4] * processor.sample_count, processor.sample_count)};
    auto in_back_right{
        processor.mix_buffers.subspan(inputs[5] * processor.sample_count, processor.sample_count)};

    auto out_front_left{
        processor.mix_buffers.subspan(outputs[0] * processor.sample_count, processor.sample_count)};
    auto out_front_right{
        processor.mix_buffers.subspan(outputs[1] * processor.sample_count, processor.sample_count)};
    auto out_center{
        processor.mix_buffers.subspan(outputs[2] * processor.sample_count, processor.sample_count)};
    auto out_lfe{
        processor.mix_buffers.subspan(outputs[3] * processor.sample_count, processor.sample_count)};
    auto out_back_left{
        processor.mix_buffers.subspan(outputs[4] * processor.sample_count, processor.sample_count)};
    auto out_back_right{
        processor.mix_buffers.subspan(outputs[5] * processor.sample_count, processor.sample_count)};

    for (u32 i = 0; i < processor.sample_count; i++) {
        const auto left_sample{(in_front_left[i] * down_mix_coeff[0] +
                                in_center[i] * down_mix_coeff[1] + in_lfe[i] * down_mix_coeff[2] +
                                in_back_left[i] * down_mix_coeff[3])
                                   .to_int()};

        const auto right_sample{(in_front_right[i] * down_mix_coeff[0] +
                                 in_center[i] * down_mix_coeff[1] + in_lfe[i] * down_mix_coeff[2] +
                                 in_back_right[i] * down_mix_coeff[3])
                                    .to_int()};

        out_front_left[i] = left_sample;
        out_front_right[i] = right_sample;
    }

    std::memset(out_center.data(), 0, out_center.size_bytes());
    std::memset(out_lfe.data(), 0, out_lfe.size_bytes());
    std::memset(out_back_left.data(), 0, out_back_left.size_bytes());
    std::memset(out_back_right.data(), 0, out_back_right.size_bytes());
}

bool DownMix6chTo2chCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {

void Resample(std::span<s32> output, std::span<const s16> input,
              const Common::FixedPoint<49, 15>& sample_rate_ratio,
              Common::FixedPoint<49, 15>& fraction, const u32 samples_to_write,
              const SrcQuality src_quality) {
    constexpr s64 MaxTaps{8};
    const s64 ratio{sample_rate_ratio.to_raw()};
    const s64 consumed{(fraction.to_raw() + samples_to_write * ratio) >> 15};
    ASSERT(samples_to_write <= std::size(xspe_audio_output));
    ASSERT(consumed + MaxTaps <= static_cast<s64>(std::size(xspe_audio_samples)));

    const auto input_count{(std::min)(static_cast<size_t>(consumed + MaxTaps), input.size())};
    std::copy_n(input.data(), input_count, xspe_audio_samples);
    std::fill_n(xspe_audio_samples + input_count, consumed + MaxTaps - input_count, s16{0});

    const u32 quality{src_quality == SrcQuality::Low    ? 2U
                      : src_quality == SrcQuality::High ? 1U
                                                        : 0U};
    xspe_audio_fraction[0] = fraction.to_raw();
    xspe_audio_resample(ratio, samples_to_write, quality);
    fraction = Common::FixedPoint<49, 15>::from_base(xspe_audio_fraction[0]);

    for (u32 i = 0; i < samples_to_write; i++) {
        output[i] = static_cast<s32>(xspe_audio_output[i]);
    }
}

}

namespace AudioCore::Renderer {
static void SrcProcessFrame(std::span<s32> output, std::span<const s32> input,
                            const u32 target_sample_count, const u32 source_sample_count,
                            UpsamplerState* state) {
    static constexpr u32 WindowSize = 10;
    static constexpr std::array<Common::FixedPoint<17, 15>, WindowSize> WindowedSinc1{
        0.95376587f,   -0.12872314f, 0.060028076f,  -0.032470703f, 0.017669678f,
        -0.009124756f, 0.004272461f, -0.001739502f, 0.000579834f,  -0.000091552734f,
    };
    static constexpr std::array<Common::FixedPoint<17, 15>, WindowSize> WindowedSinc2{
        0.8230896f,    -0.19161987f,  0.093444824f,  -0.05090332f,   0.027557373f,
        -0.014038086f, 0.0064697266f, -0.002532959f, 0.00079345703f, -0.00012207031f,
    };
    static constexpr std::array<Common::FixedPoint<17, 15>, WindowSize> WindowedSinc3{
        0.6298828f,    -0.19274902f, 0.09725952f,    -0.05319214f,  0.028625488f,
        -0.014373779f, 0.006500244f, -0.0024719238f, 0.0007324219f, -0.000091552734f,
    };
    static constexpr std::array<Common::FixedPoint<17, 15>, WindowSize> WindowedSinc4{
        0.4057312f,    -0.1468811f,  0.07601929f,    -0.041656494f,  0.022216797f,
        -0.011016846f, 0.004852295f, -0.0017700195f, 0.00048828125f, -0.000030517578f,
    };
    static constexpr std::array<Common::FixedPoint<17, 15>, WindowSize> WindowedSinc5{
        0.1854248f,    -0.075164795f, 0.03967285f,    -0.021728516f,  0.011474609f,
        -0.005584717f, 0.0024108887f, -0.0008239746f, 0.00021362305f, 0.0f,
    };

    if (!state->initialized) {
        switch (source_sample_count) {
        case 40:
            state->window_size = WindowSize;
            state->ratio = 6.0f;
            state->history.fill(0);
            break;

        case 80:
            state->window_size = WindowSize;
            state->ratio = 3.0f;
            state->history.fill(0);
            break;

        case 160:
            state->window_size = WindowSize;
            state->ratio = 1.5f;
            state->history.fill(0);
            break;

        default:
            LOG_ERROR(Service_Audio, "Invalid upsampling source count {}!", source_sample_count);
            state->window_size = WindowSize;
            state->ratio = 1.5f;
            state->history.fill(0);
            break;
        }

        state->history_input_index = 0;
        state->history_output_index = 9;
        state->history_start_index = 0;
        state->history_end_index = UpsamplerState::HistorySize - 1;
        state->initialized = true;
    }

    if (target_sample_count == 0) {
        return;
    }

    u32 read_index{0};

    auto increment = [&]() -> void {
        state->history[state->history_input_index] = input[read_index++];
        state->history_input_index =
            static_cast<u16>((state->history_input_index + 1) % UpsamplerState::HistorySize);
        state->history_output_index =
            static_cast<u16>((state->history_output_index + 1) % UpsamplerState::HistorySize);
    };

    auto calculate_sample = [&state](std::span<const Common::FixedPoint<17, 15>> coeffs1,
                                     std::span<const Common::FixedPoint<17, 15>> coeffs2) -> s32 {
        auto output_index{state->history_output_index};
        u64 result{0};

        for (u32 coeff_index = 0; coeff_index < 10; coeff_index++) {
            result += static_cast<u64>(state->history[output_index].to_raw()) *
                      coeffs1[coeff_index].to_raw();

            output_index = output_index == state->history_start_index ? state->history_end_index
                                                                      : output_index - 1;
        }

        output_index =
            static_cast<u16>((state->history_output_index + 1) % UpsamplerState::HistorySize);

        for (u32 coeff_index = 0; coeff_index < 10; coeff_index++) {
            result += static_cast<u64>(state->history[output_index].to_raw()) *
                      coeffs2[coeff_index].to_raw();

            output_index = output_index == state->history_end_index ? state->history_start_index
                                                                    : output_index + 1;
        }

        return static_cast<s32>(result >> (8 + 15));
    };

    switch (state->ratio.to_int_floor()) {
    case 6:
        for (u32 write_index = 0; write_index < target_sample_count; write_index++) {
            switch (state->sample_index) {
            case 0:
                increment();
                output[write_index] = state->history[state->history_output_index].to_int_floor();
                break;

            case 1:
                output[write_index] = calculate_sample(WindowedSinc1, WindowedSinc5);
                break;

            case 2:
                output[write_index] = calculate_sample(WindowedSinc2, WindowedSinc4);
                break;

            case 3:
                output[write_index] = calculate_sample(WindowedSinc3, WindowedSinc3);
                break;

            case 4:
                output[write_index] = calculate_sample(WindowedSinc4, WindowedSinc2);
                break;

            case 5:
                output[write_index] = calculate_sample(WindowedSinc5, WindowedSinc1);
                break;
            }
            state->sample_index = static_cast<u8>((state->sample_index + 1) % 6);
        }
        break;

    case 3:
        for (u32 write_index = 0; write_index < target_sample_count; write_index++) {
            switch (state->sample_index) {
            case 0:
                increment();
                output[write_index] = state->history[state->history_output_index].to_int_floor();
                break;

            case 1:
                output[write_index] = calculate_sample(WindowedSinc2, WindowedSinc4);
                break;

            case 2:
                output[write_index] = calculate_sample(WindowedSinc4, WindowedSinc2);
                break;
            }
            state->sample_index = static_cast<u8>((state->sample_index + 1) % 3);
        }
        break;

    default:
        for (u32 write_index = 0; write_index < target_sample_count; write_index++) {
            switch (state->sample_index) {
            case 0:
                increment();
                output[write_index] = state->history[state->history_output_index].to_int_floor();
                break;

            case 1:
                output[write_index] = calculate_sample(WindowedSinc4, WindowedSinc2);
                break;

            case 2:
                increment();
                output[write_index] = calculate_sample(WindowedSinc2, WindowedSinc4);
                break;
            }
            state->sample_index = static_cast<u8>((state->sample_index + 1) % 3);
        }

        break;
    }
}

auto UpsampleCommand::Dump([[maybe_unused]] const AudioRenderer::CommandListProcessor& processor,
                           std::string& string) -> void {
    string += fmt::format("UpsampleCommand\n\tsource_sample_count {} source_sample_rate {}",
                          source_sample_count, source_sample_rate);
    const auto upsampler{reinterpret_cast<UpsamplerInfo*>(upsampler_info)};
    if (upsampler != nullptr) {
        string += fmt::format("\n\tUpsampler\n\t\tenabled {} sample count {}\n\tinputs: ",
                              upsampler->enabled, upsampler->sample_count);
        for (u32 i = 0; i < upsampler->input_count; i++) {
            string += fmt::format("{:02X}, ", upsampler->inputs[i]);
        }
    }
    string += "\n";
}

void UpsampleCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    const auto info{reinterpret_cast<UpsamplerInfo*>(upsampler_info)};
    const auto input_count{(std::min)(info->input_count, buffer_count)};
    const std::span<const s16> inputs_{reinterpret_cast<const s16*>(inputs), input_count};

    for (u32 i = 0; i < input_count; i++) {
        const auto channel{inputs_[i]};

        if (channel >= 0 && channel < static_cast<s16>(processor.buffer_count)) {
            auto state{&info->states[i]};
            std::span<s32> output{
                reinterpret_cast<s32*>(samples_buffer + info->sample_count * channel * sizeof(s32)),
                info->sample_count};
            auto input{processor.mix_buffers.subspan(channel * processor.sample_count,
                                                     processor.sample_count)};

            SrcProcessFrame(output, input, info->sample_count, source_sample_count, state);
        }
    }
}

bool UpsampleCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}
