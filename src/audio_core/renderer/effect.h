// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include "audio_core/common.h"
#include "audio_core/renderer/behavior/behavior_info.h"
#include "audio_core/renderer/memory.h"
#include "common/common_types.h"
#include "common/fixed_point.h"

namespace AudioCore::Renderer {

struct EffectResultState {
    std::array<u8, 0x80> state;
};

}

namespace AudioCore::Renderer {
class EffectInfoBase {
public:
    enum class Type : u8 {
        Invalid,
        Mix,
        Aux,
        Delay,
        Reverb,
        I3dl2Reverb,
        BiquadFilter,
        LightLimiter,
        Capture,
        Compressor,
    };

    enum class UsageState {
        Invalid,
        New,
        Enabled,
        Disabled,
    };

    enum class OutStatus : u8 {
        Invalid,
        New,
        Initialized,
        Used,
        Removed,
    };

    enum class ParameterState : u8 {
        Initialized,
        Updating,
        Updated,
    };

    struct InParameterVersion1 {
         Type type;
         bool is_new;
         bool enabled;
         u32 mix_id;
         CpuAddr workbuffer;
         CpuAddr workbuffer_size;
         u32 process_order;
         char unk1C[0x4];
         std::array<u8, 0xA0> specific;
    };
    static_assert(sizeof(InParameterVersion1) == 0xC0,
                  "EffectInfoBase::InParameterVersion1 has the wrong size!");

    struct InParameterVersion2 {
         Type type;
         bool is_new;
         bool enabled;
         u32 mix_id;
         CpuAddr workbuffer;
         CpuAddr workbuffer_size;
         u32 process_order;
         char unk1C[0x4];
         std::array<u8, 0xA0> specific;
    };
    static_assert(sizeof(InParameterVersion2) == 0xC0,
                  "EffectInfoBase::InParameterVersion2 has the wrong size!");

    struct OutStatusVersion1 {
         OutStatus state;
         char unk01[0xF];
    };
    static_assert(sizeof(OutStatusVersion1) == 0x10,
                  "EffectInfoBase::OutStatusVersion1 has the wrong size!");

    struct OutStatusVersion2 {
         OutStatus state;
         char unk01[0xF];
         EffectResultState result_state;
    };
    static_assert(sizeof(OutStatusVersion2) == 0x90,
                  "EffectInfoBase::OutStatusVersion2 has the wrong size!");

    struct State {
        std::array<u8, 0x500> buffer;
    };
    static_assert(sizeof(State) == 0x500, "EffectInfoBase::State has the wrong size!");

    EffectInfoBase() {
        Cleanup();
    }

    virtual ~EffectInfoBase() = default;

    void Cleanup() {
        type = Type::Invalid;
        enabled = false;
        mix_id = UnusedMixId;
        process_order = InvalidProcessOrder;
        buffer_unmapped = false;
        parameter = {};
        for (auto& workbuffer : workbuffers) {
            workbuffer.Setup(CpuAddr(0), 0);
        }
    }

    void ForceUnmapBuffers(const PoolMapper& pool_mapper) {
        for (auto& workbuffer : workbuffers) {
            if (workbuffer.GetReference(false) != 0) {
                pool_mapper.ForceUnmapPointer(workbuffer);
            }
        }
    }

    bool IsEnabled() const {
        return enabled;
    }

    bool ShouldSkip() const {
        return buffer_unmapped;
    }

    Type GetType() const {
        return type;
    }

    void SetType(const Type type_) {
        type = type_;
    }

    s32 GetMixId() const {
        return mix_id;
    }

    s32 GetProcessingOrder() const {
        return process_order;
    }

    u8* GetParameter() {
        return parameter.data();
    }

    u8* GetStateBuffer() {
        return state.data();
    }

    void SetUsage(const UsageState usage) {
        usage_state = usage;
    }

    bool ShouldUpdateWorkBufferInfo(const InParameterVersion1& params) const {
        return buffer_unmapped || params.is_new;
    }

    bool ShouldUpdateWorkBufferInfo(const InParameterVersion2& params) const {
        return buffer_unmapped || params.is_new;
    }

    UsageState GetUsage() const {
        return usage_state;
    }

    void StoreStatus(OutStatusVersion1& out_status, const bool renderer_active) const {
        if (renderer_active) {
            if (usage_state != UsageState::Disabled) {
                out_status.state = OutStatus::Used;
            } else {
                out_status.state = OutStatus::Removed;
            }
        } else if (usage_state == UsageState::New) {
            out_status.state = OutStatus::Used;
        } else {
            out_status.state = OutStatus::Removed;
        }
    }

    void StoreStatus(OutStatusVersion2& out_status, const bool renderer_active) const {
        if (renderer_active) {
            if (usage_state != UsageState::Disabled) {
                out_status.state = OutStatus::Used;
            } else {
                out_status.state = OutStatus::Removed;
            }
        } else if (usage_state == UsageState::New) {
            out_status.state = OutStatus::Used;
        } else {
            out_status.state = OutStatus::Removed;
        }
    }

    virtual void Update(BehaviorInfo::ErrorInfo& error_info,
                        [[maybe_unused]] const InParameterVersion1& params,
                        [[maybe_unused]] const PoolMapper& pool_mapper) {
        error_info.error_code = ResultSuccess;
        error_info.address = CpuAddr(0);
    }

    virtual void Update(BehaviorInfo::ErrorInfo& error_info,
                        [[maybe_unused]] const InParameterVersion2& params,
                        [[maybe_unused]] const PoolMapper& pool_mapper) {
        error_info.error_code = ResultSuccess;
        error_info.address = CpuAddr(0);
    }

    virtual void UpdateForCommandGeneration() {}

    virtual void InitializeResultState([[maybe_unused]] EffectResultState& result_state) {}

    virtual void UpdateResultState([[maybe_unused]] EffectResultState& cpu_state,
                                   [[maybe_unused]] EffectResultState& dsp_state) {}

    virtual CpuAddr GetWorkbuffer([[maybe_unused]] s32 index) {
        return 0;
    }

    CpuAddr GetSingleBuffer([[maybe_unused]] const s32 index) {
        if (enabled) {
            return workbuffers[0].GetReference(true);
        }

        if (usage_state != UsageState::Disabled) {
            const auto ref{workbuffers[0].GetReference(false)};
            const auto size{workbuffers[0].GetSize()};
            if (ref != 0 && size > 0) {
            }
        }
        return 0;
    }

    CpuAddr GetSendBufferInfo() const {
        return send_buffer_info;
    }

    CpuAddr GetSendBuffer() const {
        return send_buffer;
    }

    CpuAddr GetReturnBufferInfo() const {
        return return_buffer_info;
    }

    CpuAddr GetReturnBuffer() const {
        return return_buffer;
    }

protected:
    Type type{Type::Invalid};
    bool enabled{};
    bool buffer_unmapped{};
    UsageState usage_state{UsageState::Invalid};
    s32 mix_id{UnusedMixId};
    s32 process_order{InvalidProcessOrder};
    std::array<AddressInfo, 2> workbuffers{AddressInfo(CpuAddr(0), 0), AddressInfo(CpuAddr(0), 0)};
    CpuAddr send_buffer_info{};
    CpuAddr send_buffer{};
    CpuAddr return_buffer_info{};
    CpuAddr return_buffer{};
    std::array<u8, sizeof(InParameterVersion2)> parameter{};
    std::array<u8, sizeof(State)> state{};
};

}

namespace AudioCore::Renderer {
class AuxInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxMixBuffers> inputs;
         std::array<s8, MaxMixBuffers> outputs;
         u32 mix_buffer_count;
         u32 sample_rate;
         u32 count_max;
         u32 mix_buffer_count_max;
         CpuAddr send_buffer_info_address;
         CpuAddr send_buffer_address;
         CpuAddr return_buffer_info_address;
         CpuAddr return_buffer_address;
         u32 mix_buffer_sample_size;
         u32 sample_count;
         u32 mix_buffer_sample_count;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "AuxInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxMixBuffers> inputs;
         std::array<s8, MaxMixBuffers> outputs;
         u32 mix_buffer_count;
         u32 sample_rate;
         u32 count_max;
         u32 mix_buffer_count_max;
         CpuAddr send_buffer_info_address;
         CpuAddr send_buffer_address;
         CpuAddr return_buffer_info_address;
         CpuAddr return_buffer_address;
         u32 mix_buffer_sample_size;
         u32 sample_count;
         u32 mix_buffer_sample_count;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "AuxInfo::ParameterVersion2 has the wrong size!");

    struct AuxInfoDsp {
         u32 read_offset;
         u32 write_offset;
         u32 lost_sample_count;
         u32 total_sample_count;
         char unk10[0x30];
    };
    static_assert(sizeof(AuxInfoDsp) == 0x40, "AuxInfo::AuxInfoDsp has the wrong size!");

    struct AuxBufferInfo {
         AuxInfoDsp cpu_info;
         AuxInfoDsp dsp_info;
    };
    static_assert(sizeof(AuxBufferInfo) == 0x80, "AuxInfo::AuxBufferInfo has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class BiquadFilterInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         std::array<s16, 3> b;
         std::array<s16, 2> a;
         s8 channel_count;
         ParameterState state;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "BiquadFilterInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u32 padding;
         std::array<f32, 3> b;
         std::array<f32, 2> a;
         s8 channel_count;
         ParameterState state;
         u16 reserved;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "BiquadFilterInfo::ParameterVersion2 has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;
};

}

namespace AudioCore::Renderer {

class BufferMixerInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxMixBuffers> inputs;
         std::array<s8, MaxMixBuffers> outputs;
         std::array<f32, MaxMixBuffers> volumes;
         u32 mix_count;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "BufferMixerInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxMixBuffers> inputs;
         std::array<s8, MaxMixBuffers> outputs;
         std::array<f32, MaxMixBuffers> volumes;
         u32 mix_count;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "BufferMixerInfo::ParameterVersion2 has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;
};

}

namespace AudioCore::Renderer {

class CaptureInfo : public EffectInfoBase {
public:
    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class CompressorInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         s16 channel_count_max;
         s16 channel_count;
         s32 sample_rate;
         f32 threshold;
         f32 compressor_ratio;
         s32 attack_time;
         s32 release_time;
         f32 unk_24;
         f32 unk_28;
         f32 unk_2C;
         f32 out_gain;
         ParameterState state;
         bool makeup_gain_enabled;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "CompressorInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         s16 channel_count_max;
         s16 channel_count;
         s32 sample_rate;
         f32 threshold;
         f32 compressor_ratio;
         s32 attack_time;
         s32 release_time;
         f32 unk_24;
         f32 unk_28;
         f32 unk_2C;
         f32 out_gain;
         ParameterState state;
         bool makeup_gain_enabled;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "CompressorInfo::ParameterVersion2 has the wrong size!");

    struct State {
        f32 unk_00;
        f32 unk_04;
        f32 unk_08;
        f32 unk_0C;
        f32 unk_10;
        f32 unk_14;
        f32 unk_18;
        f32 makeup_gain;
        f32 unk_20;
        char unk_24[0x1C];
    };
    static_assert(sizeof(State) <= sizeof(EffectInfoBase::State),
                  "CompressorInfo::State has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class DelayInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         u32 delay_time_max;
         u32 delay_time;
         Common::FixedPoint<18, 14> sample_rate;
         Common::FixedPoint<18, 14> in_gain;
         Common::FixedPoint<18, 14> feedback_gain;
         Common::FixedPoint<18, 14> wet_gain;
         Common::FixedPoint<18, 14> dry_gain;
         Common::FixedPoint<18, 14> channel_spread;
         Common::FixedPoint<18, 14> lowpass_amount;
         ParameterState state;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "DelayInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         s16 channel_count_max;
         s16 channel_count;
         s32 delay_time_max;
         s32 delay_time;
         s32 sample_rate;
         s32 in_gain;
         s32 feedback_gain;
         s32 wet_gain;
         s32 dry_gain;
         s32 channel_spread;
         s32 lowpass_amount;
         ParameterState state;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "DelayInfo::ParameterVersion2 has the wrong size!");

    struct DelayLine {
        Common::FixedPoint<50, 14> Read() const {
            return buffer[buffer_pos];
        }

        void Write(const Common::FixedPoint<50, 14> value) {
            buffer[buffer_pos] = value;
            buffer_pos = static_cast<u32>((buffer_pos + 1) % buffer.size());
        }

        s32 sample_count_max{};
        s32 sample_count{};
        std::vector<Common::FixedPoint<50, 14>> buffer{};
        u32 buffer_pos{};
        Common::FixedPoint<18, 14> decay_rate{};
    };

    struct State {
         std::array<s32, 8> unk_000;
         std::array<DelayLine, MaxChannels> delay_lines;
         Common::FixedPoint<18, 14> feedback_gain;
         Common::FixedPoint<18, 14> delay_feedback_gain;
         Common::FixedPoint<18, 14> delay_feedback_cross_gain;
         Common::FixedPoint<18, 14> lowpass_gain;
         Common::FixedPoint<18, 14> lowpass_feedback_gain;
         std::array<Common::FixedPoint<50, 14>, MaxChannels> lowpass_z;
    };
    static_assert(sizeof(State) <= sizeof(EffectInfoBase::State),
                  "DelayInfo::State has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class EffectContext {
public:
    void Initialize(std::span<EffectInfoBase> effect_infos_, u32 effect_count_,
                    std::span<EffectResultState> result_states_cpu_,
                    std::span<EffectResultState> result_states_dsp_, size_t dsp_state_count);

    EffectInfoBase& GetInfo(const u32 index);

    EffectResultState& GetResultState(const u32 index);

    EffectResultState& GetDspSharedResultState(const u32 index);

    u32 GetCount() const;

    void UpdateStateByDspShared();

private:
    std::span<EffectInfoBase> effect_infos{};
    u32 effect_count{};
    std::span<EffectResultState> result_states_cpu{};
    std::span<EffectResultState> result_states_dsp{};
    size_t dsp_state_count{};
};

}

namespace AudioCore::Renderer {

class I3dl2ReverbInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         char unk10[0x4];
         u32 sample_rate;
         f32 room_HF_gain;
         f32 reference_HF;
         f32 late_reverb_decay_time;
         f32 late_reverb_HF_decay_ratio;
         f32 room_gain;
         f32 reflection_gain;
         f32 reverb_gain;
         f32 late_reverb_diffusion;
         f32 reflection_delay;
         f32 late_reverb_delay_time;
         f32 late_reverb_density;
         f32 dry_gain;
         ParameterState state;
         char unk49[0x3];
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "I3dl2ReverbInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         char unk10[0x4];
         u32 sample_rate;
         f32 room_HF_gain;
         f32 reference_HF;
         f32 late_reverb_decay_time;
         f32 late_reverb_HF_decay_ratio;
         f32 room_gain;
         f32 reflection_gain;
         f32 reverb_gain;
         f32 late_reverb_diffusion;
         f32 reflection_delay;
         f32 late_reverb_delay_time;
         f32 late_reverb_density;
         f32 dry_gain;
         ParameterState state;
         char unk49[0x3];
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "I3dl2ReverbInfo::ParameterVersion2 has the wrong size!");

    static constexpr u32 MaxDelayLines = 4;
    static constexpr u32 MaxDelayTaps = 20;

    struct I3dl2DelayLine {
        void Initialize(const s32 delay_time) {
            max_delay = delay_time;
            buffer.resize(delay_time + 1, 0);
            buffer_end = &buffer[delay_time];
            output = &buffer[0];
            SetDelay(delay_time);
            wet_gain = 0.0f;
        }

        void SetDelay(const s32 delay_time) {
            if (max_delay < delay_time) {
                return;
            }
            delay = delay_time;
            input = &buffer[(output - buffer.data() + delay) % (max_delay + 1)];
        }

        Common::FixedPoint<50, 14> Tick(const Common::FixedPoint<50, 14> sample) {
            Write(sample);

            auto out_sample{Read()};

            output++;
            if (output >= buffer_end) {
                output = buffer.data();
            }

            return out_sample;
        }

        Common::FixedPoint<50, 14> Read() const {
            return *output;
        }

        void Write(const Common::FixedPoint<50, 14> sample) {
            *input = sample;
            input++;
            if (input >= buffer_end) {
                input = buffer.data();
            }
        }

        Common::FixedPoint<50, 14> TapOut(const s32 index) const {
            auto out{input - (index + 1)};
            if (out < buffer.data()) {
                out += max_delay + 1;
            }
            return *out;
        }

        std::vector<Common::FixedPoint<50, 14>> buffer{};
        Common::FixedPoint<50, 14>* buffer_end{};
        s32 max_delay{};
        Common::FixedPoint<50, 14>* input{};
        Common::FixedPoint<50, 14>* output{};
        s32 delay{};
        f32 wet_gain{};
    };

    struct State {
        f32 lowpass_0;
        f32 lowpass_1;
        f32 lowpass_2;
        I3dl2DelayLine early_delay_line;
        std::array<s32, MaxDelayTaps> early_tap_steps;
        f32 early_gain;
        f32 late_gain;
        s32 early_to_late_taps;
        std::array<I3dl2DelayLine, MaxDelayLines> fdn_delay_lines;
        std::array<I3dl2DelayLine, MaxDelayLines> decay_delay_lines0;
        std::array<I3dl2DelayLine, MaxDelayLines> decay_delay_lines1;
        f32 last_reverb_echo;
        I3dl2DelayLine center_delay_line;
        std::array<std::array<f32, 3>, MaxDelayLines> lowpass_coeff;
        std::array<f32, MaxDelayLines> shelf_filter;
        f32 dry_gain;
    };
    static_assert(sizeof(State) <= sizeof(EffectInfoBase::State),
                  "I3dl2ReverbInfo::State is too large!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class LightLimiterInfo : public EffectInfoBase {
public:
    enum class ProcessingMode : u8 {
        Mode0,
        Mode1,
    };

    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         u32 sample_rate;
         s32 look_ahead_time_max;
         s32 attack_time;
         s32 release_time;
         s32 look_ahead_time;
         f32 attack_coeff;
         f32 release_coeff;
         f32 threshold;
         f32 input_gain;
         f32 output_gain;
         s32 look_ahead_samples_min;
         s32 look_ahead_samples_max;
         ParameterState state;
         bool statistics_enabled;
         bool statistics_reset_required;
         ProcessingMode processing_mode;
    };
    static_assert(offsetof(ParameterVersion1, processing_mode) == 0x43);
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "LightLimiterInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         u32 sample_rate;
         s32 look_ahead_time_max;
         s32 attack_time;
         s32 release_time;
         s32 look_ahead_time;
         f32 attack_coeff;
         f32 release_coeff;
         f32 threshold;
         f32 input_gain;
         f32 output_gain;
         s32 look_ahead_samples_min;
         s32 look_ahead_samples_max;
         ParameterState state;
         bool statistics_enabled;
         bool statistics_reset_required;
         ProcessingMode processing_mode;
    };
    static_assert(offsetof(ParameterVersion2, processing_mode) == 0x43);
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "LightLimiterInfo::ParameterVersion2 has the wrong size!");

    struct State {
        std::array<Common::FixedPoint<49, 15>, MaxChannels> samples_average;
        std::array<Common::FixedPoint<49, 15>, MaxChannels> compression_gain;
        std::array<s32, MaxChannels> look_ahead_sample_offsets;
        std::array<std::vector<Common::FixedPoint<49, 15>>, MaxChannels> look_ahead_sample_buffers;
    };
    static_assert(sizeof(State) <= sizeof(EffectInfoBase::State),
                  "LightLimiterInfo::State has the wrong size!");

    struct StatisticsInternal {
         std::array<f32, MaxChannels> channel_max_sample;
         std::array<f32, MaxChannels> channel_compression_gain_min;
    };
    static_assert(sizeof(StatisticsInternal) == 0x30,
                  "LightLimiterInfo::StatisticsInternal has the wrong size!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {

class ReverbInfo : public EffectInfoBase {
public:
    struct ParameterVersion1 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         u32 sample_rate;
         u32 early_mode;
         s32 early_gain;
         s32 pre_delay;
         s32 late_mode;
         s32 late_gain;
         s32 decay_time;
         s32 high_freq_Decay_ratio;
         s32 colouration;
         s32 base_gain;
         s32 wet_gain;
         s32 dry_gain;
         ParameterState state;
    };
    static_assert(sizeof(ParameterVersion1) <= sizeof(EffectInfoBase::InParameterVersion1),
                  "ReverbInfo::ParameterVersion1 has the wrong size!");

    struct ParameterVersion2 {
         std::array<s8, MaxChannels> inputs;
         std::array<s8, MaxChannels> outputs;
         u16 channel_count_max;
         u16 channel_count;
         u32 sample_rate;
         u32 early_mode;
         s32 early_gain;
         s32 pre_delay;
         s32 late_mode;
         s32 late_gain;
         s32 decay_time;
         s32 high_freq_decay_ratio;
         s32 colouration;
         s32 base_gain;
         s32 wet_gain;
         s32 dry_gain;
         ParameterState state;
    };
    static_assert(sizeof(ParameterVersion2) <= sizeof(EffectInfoBase::InParameterVersion2),
                  "ReverbInfo::ParameterVersion2 has the wrong size!");

    static constexpr u32 MaxDelayLines = 4;
    static constexpr u32 MaxDelayTaps = 10;
    static constexpr u32 NumEarlyModes = 5;
    static constexpr u32 NumLateModes = 5;

    struct ReverbDelayLine {
        void Initialize(const s32 delay_time, const f32 decay_rate) {
            buffer.resize(delay_time + 1, 0);
            buffer_end = &buffer[delay_time];
            output = &buffer[0];
            decay = decay_rate;
            sample_count_max = delay_time;
            SetDelay(delay_time);
        }

        void SetDelay(const s32 delay_time) {
            if (sample_count_max < delay_time) {
                return;
            }
            sample_count = delay_time;
            input = &buffer[0];
        }

        Common::FixedPoint<50, 14> Tick(const Common::FixedPoint<50, 14> sample) {
            auto out_sample{Read()};

            output++;
            if (output >= buffer_end) {
                output = buffer.data();
            }

            Write(sample);
            return out_sample;
        }

        Common::FixedPoint<50, 14> Read() const {
            return *output;
        }

        void Write(const Common::FixedPoint<50, 14> sample) {
            *input = sample;
            input++;
            if (input >= buffer_end) {
                input = buffer.data();
            }
        }

        Common::FixedPoint<50, 14> TapOut(const s32 index) const {
            auto out{input - (index + 1)};
            if (out < buffer.data()) {
                out += sample_count;
            }
            return *out;
        }

        s32 sample_count{};
        s32 sample_count_max{};
        std::vector<Common::FixedPoint<50, 14>> buffer{};
        Common::FixedPoint<50, 14>* buffer_end;
        Common::FixedPoint<50, 14>* input{};
        Common::FixedPoint<50, 14>* output{};
        Common::FixedPoint<50, 14> decay{};
    };

    struct State {
        ReverbDelayLine pre_delay_line;
        ReverbDelayLine center_delay_line;
        std::array<s32, MaxDelayTaps> early_delay_times;
        std::array<Common::FixedPoint<50, 14>, MaxDelayTaps> early_gains;
        s32 pre_delay_time;
        std::array<ReverbDelayLine, MaxDelayLines> decay_delay_lines;
        std::array<ReverbDelayLine, MaxDelayLines> fdn_delay_lines;
        std::array<Common::FixedPoint<50, 14>, MaxDelayLines> hf_decay_gain;
        std::array<Common::FixedPoint<50, 14>, MaxDelayLines> hf_decay_prev_gain;
        std::array<Common::FixedPoint<50, 14>, MaxDelayLines> prev_feedback_output;
    };
    static_assert(sizeof(State) <= sizeof(EffectInfoBase::State),
                  "ReverbInfo::State is too large!");

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion1& in_params,
                const PoolMapper& pool_mapper) override;

    void Update(BehaviorInfo::ErrorInfo& error_info, const InParameterVersion2& in_params,
                const PoolMapper& pool_mapper) override;

    void UpdateForCommandGeneration() override;

    void InitializeResultState(EffectResultState& result_state) override;

    void UpdateResultState(EffectResultState& cpu_state, EffectResultState& dsp_state) override;

    CpuAddr GetWorkbuffer(s32 index) override;
};

}

namespace AudioCore::Renderer {
inline void ResetEffect(EffectInfoBase* effect, const EffectInfoBase::Type type) {
    *effect = {};

    switch (type) {
    case EffectInfoBase::Type::Invalid:
        std::construct_at<EffectInfoBase>(effect);
        effect->SetType(EffectInfoBase::Type::Invalid);
        break;
    case EffectInfoBase::Type::Mix:
        std::construct_at<BufferMixerInfo>(reinterpret_cast<BufferMixerInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Mix);
        break;
    case EffectInfoBase::Type::Aux:
        std::construct_at<AuxInfo>(reinterpret_cast<AuxInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Aux);
        break;
    case EffectInfoBase::Type::Delay:
        std::construct_at<DelayInfo>(reinterpret_cast<DelayInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Delay);
        break;
    case EffectInfoBase::Type::Reverb:
        std::construct_at<ReverbInfo>(reinterpret_cast<ReverbInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Reverb);
        break;
    case EffectInfoBase::Type::I3dl2Reverb:
        std::construct_at<I3dl2ReverbInfo>(reinterpret_cast<I3dl2ReverbInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::I3dl2Reverb);
        break;
    case EffectInfoBase::Type::BiquadFilter:
        std::construct_at<BiquadFilterInfo>(reinterpret_cast<BiquadFilterInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::BiquadFilter);
        break;
    case EffectInfoBase::Type::LightLimiter:
        std::construct_at<LightLimiterInfo>(reinterpret_cast<LightLimiterInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::LightLimiter);
        break;
    case EffectInfoBase::Type::Capture:
        std::construct_at<CaptureInfo>(reinterpret_cast<CaptureInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Capture);
        break;
    case EffectInfoBase::Type::Compressor:
        std::construct_at<CompressorInfo>(reinterpret_cast<CompressorInfo*>(effect));
        effect->SetType(EffectInfoBase::Type::Compressor);
        break;
    }
}

}
