// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "audio_core/renderer/command/mix.h"

#include <algorithm>
#include <limits>

#include "audio_core/adsp/apps/audio_renderer.h"
#include "audio_core/common.h"
#include "audio_core/renderer/voice/voice_state.h"
#include "common/logging.h"

namespace AudioCore::Renderer {

void ClearMixBufferCommand::Dump(
    [[maybe_unused]] const AudioRenderer::CommandListProcessor& processor, std::string& string) {
    string += fmt::format("ClearMixBufferCommand\n");
}

void ClearMixBufferCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    memset(processor.mix_buffers.data(), 0, processor.mix_buffers.size_bytes());
}

bool ClearMixBufferCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {

void CopyMixBufferCommand::Dump(
    [[maybe_unused]] const AudioRenderer::CommandListProcessor& processor, std::string& string) {
    string += fmt::format("CopyMixBufferCommand\n\tinput {:02X} output {:02X}\n", input_index,
                          output_index);
}

void CopyMixBufferCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto output{processor.mix_buffers.subspan(output_index * processor.sample_count,
                                              processor.sample_count)};
    auto input{processor.mix_buffers.subspan(input_index * processor.sample_count,
                                             processor.sample_count)};
    std::memcpy(output.data(), input.data(), processor.sample_count * sizeof(s32));
}

bool CopyMixBufferCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {
static s32 ApplyDepopMix(std::span<s32> output, const s32 depop_sample,
                         Common::FixedPoint<49, 15>& decay_, const u32 sample_count) {
    auto sample{std::abs(depop_sample)};
    auto decay{decay_.to_raw()};

    if (depop_sample <= 0) {
        for (u32 i = 0; i < sample_count; i++) {
            sample = static_cast<s32>((static_cast<s64>(sample) * decay) >> 15);
            output[i] -= sample;
        }
        return -sample;
    } else {
        for (u32 i = 0; i < sample_count; i++) {
            sample = static_cast<s32>((static_cast<s64>(sample) * decay) >> 15);
            output[i] += sample;
        }
        return sample;
    }
}

void DepopForMixBuffersCommand::Dump(
    [[maybe_unused]] const AudioRenderer::CommandListProcessor& processor, std::string& string) {
    string += fmt::format("DepopForMixBuffersCommand\n\tinput {:02X} count {} decay {}\n", input,
                          count, decay.to_float());
}

void DepopForMixBuffersCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto end_index{(std::min)(processor.buffer_count, input + count)};
    std::span<s32> depop_buff{reinterpret_cast<s32*>(depop_buffer), end_index};

    for (u32 index = input; index < end_index; index++) {
        const auto depop_sample{depop_buff[index]};
        if (depop_sample != 0) {
            auto input_buffer{processor.mix_buffers.subspan(index * processor.sample_count,
                                                            processor.sample_count)};
            depop_buff[index] =
                ApplyDepopMix(input_buffer, depop_sample, decay, processor.sample_count);
        }
    }
}

bool DepopForMixBuffersCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {

void DepopPrepareCommand::Dump(
    [[maybe_unused]] const AudioRenderer::CommandListProcessor& processor, std::string& string) {
    string += fmt::format("DepopPrepareCommand\n\tinputs: ");
    for (u32 i = 0; i < buffer_count; i++) {
        string += fmt::format("{:02X}, ", inputs[i]);
    }
    string += "\n";
}

void DepopPrepareCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto samples{reinterpret_cast<s32*>(previous_samples)};
    auto buffer{reinterpret_cast<s32*>(depop_buffer)};

    for (u32 i = 0; i < buffer_count; i++) {
        if (samples[i]) {
            buffer[inputs[i]] += samples[i];
            samples[i] = 0;
        }
    }
}

bool DepopPrepareCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {
template <size_t Q>
static void ApplyMix(std::span<s32> output, std::span<const s32> input, const f32 volume_,
                     const u32 sample_count) {
    const Common::FixedPoint<64 - Q, Q> volume{volume_};
    for (u32 i = 0; i < sample_count; i++) {
        output[i] = (output[i] + input[i] * volume).to_int();
    }
}

void MixCommand::Dump([[maybe_unused]] const AudioRenderer::CommandListProcessor& processor,
                      std::string& string) {
    string += fmt::format("MixCommand");
    string += fmt::format("\n\tinput {:02X}", input_index);
    string += fmt::format("\n\toutput {:02X}", output_index);
    string += fmt::format("\n\tvolume {:.8f}", volume);
    string += "\n";
}

void MixCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto output{processor.mix_buffers.subspan(output_index * processor.sample_count,
                                              processor.sample_count)};
    auto input{processor.mix_buffers.subspan(input_index * processor.sample_count,
                                             processor.sample_count)};

    if (volume == 0.0f) {
        return;
    }

    switch (precision) {
    case 15:
        ApplyMix<15>(output, input, volume, processor.sample_count);
        break;

    case 23:
        ApplyMix<23>(output, input, volume, processor.sample_count);
        break;

    default:
        LOG_ERROR(Service_Audio, "Invalid precision {}", precision);
        break;
    }
}

bool MixCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {

template <size_t Q>
s32 ApplyMixRamp(std::span<s32> output, std::span<const s32> input, const f32 volume_,
                 const f32 ramp_, const u32 sample_count) {
    Common::FixedPoint<64 - Q, Q> volume{volume_};
    Common::FixedPoint<64 - Q, Q> sample{0};

    if (ramp_ == 0.0f) {
        for (u32 i = 0; i < sample_count; i++) {
            sample = input[i] * volume;
            output[i] = (output[i] + sample).to_int();
        }
    } else {
        Common::FixedPoint<64 - Q, Q> ramp{ramp_};
        for (u32 i = 0; i < sample_count; i++) {
            sample = input[i] * volume;
            output[i] = (output[i] + sample).to_int();
            volume += ramp;
        }
    }
    return sample.to_int();
}

template s32 ApplyMixRamp<15>(std::span<s32>, std::span<const s32>, f32, f32, u32);
template s32 ApplyMixRamp<23>(std::span<s32>, std::span<const s32>, f32, f32, u32);

void MixRampCommand::Dump(const AudioRenderer::CommandListProcessor& processor,
                          std::string& string) {
    const auto ramp{(volume - prev_volume) / static_cast<f32>(processor.sample_count)};
    string += fmt::format("MixRampCommand");
    string += fmt::format("\n\tinput {:02X}", input_index);
    string += fmt::format("\n\toutput {:02X}", output_index);
    string += fmt::format("\n\tvolume {:.8f}", volume);
    string += fmt::format("\n\tprev_volume {:.8f}", prev_volume);
    string += fmt::format("\n\tramp {:.8f}", ramp);
    string += "\n";
}

void MixRampCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto output{processor.mix_buffers.subspan(output_index * processor.sample_count,
                                              processor.sample_count)};
    auto input{processor.mix_buffers.subspan(input_index * processor.sample_count,
                                             processor.sample_count)};
    const auto ramp{(volume - prev_volume) / static_cast<f32>(processor.sample_count)};
    auto prev_sample_ptr{reinterpret_cast<s32*>(previous_sample)};

    if (prev_volume == 0.0f && ramp == 0.0f) {
        *prev_sample_ptr = 0;
        return;
    }

    switch (precision) {
    case 15:
        *prev_sample_ptr =
            ApplyMixRamp<15>(output, input, prev_volume, ramp, processor.sample_count);
        break;

    case 23:
        *prev_sample_ptr =
            ApplyMixRamp<23>(output, input, prev_volume, ramp, processor.sample_count);
        break;

    default:
        LOG_ERROR(Service_Audio, "Invalid precision {}", precision);
        break;
    }
}

bool MixRampCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {

void MixRampGroupedCommand::Dump(const AudioRenderer::CommandListProcessor& processor,
                                 std::string& string) {
    string += "MixRampGroupedCommand";
    for (u32 i = 0; i < buffer_count; i++) {
        string += fmt::format("\n\t{}", i);
        const auto ramp{(volumes[i] - prev_volumes[i]) / static_cast<f32>(processor.sample_count)};
        string += fmt::format("\n\t\tinput {:02X}", inputs[i]);
        string += fmt::format("\n\t\toutput {:02X}", outputs[i]);
        string += fmt::format("\n\t\tvolume {:.8f}", volumes[i]);
        string += fmt::format("\n\t\tprev_volume {:.8f}", prev_volumes[i]);
        string += fmt::format("\n\t\tramp {:.8f}", ramp);
        string += "\n";
    }
}

void MixRampGroupedCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    std::span<s32> prev_samples = {reinterpret_cast<s32*>(previous_samples), MaxMixBuffers};

    for (u32 i = 0; i < buffer_count; i++) {
        auto last_sample{0};
        if (prev_volumes[i] != 0.0f || volumes[i] != 0.0f) {
            const auto output{processor.mix_buffers.subspan(outputs[i] * processor.sample_count,
                                                            processor.sample_count)};
            const auto input{processor.mix_buffers.subspan(inputs[i] * processor.sample_count,
                                                           processor.sample_count)};
            const auto ramp{(volumes[i] - prev_volumes[i]) /
                            static_cast<f32>(processor.sample_count)};

            if (prev_volumes[i] == 0.0f && ramp == 0.0f) {
                prev_samples[i] = 0;
                continue;
            }

            switch (precision) {
            case 15:
                last_sample =
                    ApplyMixRamp<15>(output, input, prev_volumes[i], ramp, processor.sample_count);
                break;
            case 23:
                last_sample =
                    ApplyMixRamp<23>(output, input, prev_volumes[i], ramp, processor.sample_count);
                break;
            default:
                LOG_ERROR(Service_Audio, "Invalid precision {}", precision);
                break;
            }
        }

        prev_samples[i] = last_sample;
    }
}

bool MixRampGroupedCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {
template <size_t Q>
static void ApplyUniformGain(std::span<s32> output, std::span<const s32> input, const f32 volume,
                             const u32 sample_count) {
    if (volume == 1.0f) {
        std::memcpy(output.data(), input.data(), input.size_bytes());
    } else {
        const Common::FixedPoint<64 - Q, Q> gain{volume};
        for (u32 i = 0; i < sample_count; i++) {
            output[i] = (input[i] * gain).to_int();
        }
    }
}

void VolumeCommand::Dump([[maybe_unused]] const AudioRenderer::CommandListProcessor& processor,
                         std::string& string) {
    string += fmt::format("VolumeCommand");
    string += fmt::format("\n\tinput {:02X}", input_index);
    string += fmt::format("\n\toutput {:02X}", output_index);
    string += fmt::format("\n\tvolume {:.8f}", volume);
    string += "\n";
}

void VolumeCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    if (input_index == output_index && volume == 1.0f) {
        return;
    }

    auto output{processor.mix_buffers.subspan(output_index * processor.sample_count,
                                              processor.sample_count)};
    auto input{processor.mix_buffers.subspan(input_index * processor.sample_count,
                                             processor.sample_count)};

    switch (precision) {
    case 15:
        ApplyUniformGain<15>(output, input, volume, processor.sample_count);
        break;

    case 23:
        ApplyUniformGain<23>(output, input, volume, processor.sample_count);
        break;

    default:
        LOG_ERROR(Service_Audio, "Invalid precision {}", precision);
        break;
    }
}

bool VolumeCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}

namespace AudioCore::Renderer {
template <size_t Q>
static void ApplyLinearEnvelopeGain(std::span<s32> output, std::span<const s32> input,
                                    const f32 volume, const f32 ramp_, const u32 sample_count) {
    if (volume == 0.0f && ramp_ == 0.0f) {
        std::memset(output.data(), 0, output.size_bytes());
    } else if (volume == 1.0f && ramp_ == 0.0f) {
        std::memcpy(output.data(), input.data(), output.size_bytes());
    } else if (ramp_ == 0.0f) {
        const Common::FixedPoint<64 - Q, Q> gain{volume};
        for (u32 i = 0; i < sample_count; i++) {
            output[i] = (input[i] * gain).to_int();
        }
    } else {
        Common::FixedPoint<64 - Q, Q> gain{volume};
        const Common::FixedPoint<64 - Q, Q> ramp{ramp_};
        for (u32 i = 0; i < sample_count; i++) {
            output[i] = (input[i] * gain).to_int();
            gain += ramp;
        }
    }
}

void VolumeRampCommand::Dump(const AudioRenderer::CommandListProcessor& processor,
                             std::string& string) {
    const auto ramp{(volume - prev_volume) / static_cast<f32>(processor.sample_count)};
    string += fmt::format("VolumeRampCommand");
    string += fmt::format("\n\tinput {:02X}", input_index);
    string += fmt::format("\n\toutput {:02X}", output_index);
    string += fmt::format("\n\tvolume {:.8f}", volume);
    string += fmt::format("\n\tprev_volume {:.8f}", prev_volume);
    string += fmt::format("\n\tramp {:.8f}", ramp);
    string += "\n";
}

void VolumeRampCommand::Process(const AudioRenderer::CommandListProcessor& processor) {
    auto output{processor.mix_buffers.subspan(output_index * processor.sample_count,
                                              processor.sample_count)};
    auto input{processor.mix_buffers.subspan(input_index * processor.sample_count,
                                             processor.sample_count)};
    const auto ramp{(volume - prev_volume) / static_cast<f32>(processor.sample_count)};

    if (input_index == output_index && prev_volume == 1.0f && ramp == 0.0f) {
        return;
    }

    switch (precision) {
    case 15:
        ApplyLinearEnvelopeGain<15>(output, input, prev_volume, ramp, processor.sample_count);
        break;

    case 23:
        ApplyLinearEnvelopeGain<23>(output, input, prev_volume, ramp, processor.sample_count);
        break;

    default:
        LOG_ERROR(Service_Audio, "Invalid precision {}", precision);
        break;
    }
}

bool VolumeRampCommand::Verify(const AudioRenderer::CommandListProcessor& processor) {
    return true;
}

}
