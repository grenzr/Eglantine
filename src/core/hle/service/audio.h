// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fmt/ranges.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <opus.h>
#include <string>
#include <string_view>
#include <vector>

#include "audio_core/audio_core.h"
#include "audio_core/audio_in_manager.h"
#include "audio_core/audio_out_manager.h"
#include "audio_core/audio_render_manager.h"
#include "audio_core/in.h"
#include "audio_core/opus.h"
#include "audio_core/out/audio_out.h"
#include "audio_core/out/audio_out_system.h"
#include "audio_core/renderer/audio_device.h"
#include "audio_core/renderer/audio_renderer.h"
#include "common/string_util.h"
#include "common/switches.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_transfer_memory.h"
#include "core/hle/service/audio_types.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/service.h"
#include "core/hle/service/set.h"
#include "core/hle/service/xspe/audio.h"
#include "core/hle/service/xspe/eglantine.h"
#include "core/memory.h"

namespace Core {
class System;
}

namespace Service::SM {
class ServiceManager;
}

namespace Service::Audio {

void LoopProcess(Core::System& system);

}

namespace Core {
class System;
}

namespace Service::Set {
class ISystemSettingsServer;
}

namespace Service::Audio {

class IAudioController final : public ServiceFramework<IAudioController> {
public:
    explicit IAudioController(Core::System& system_);
    ~IAudioController() override;

private:
    enum class ForceMutePolicy {
        Disable,
        SpeakerMuteOnHeadphoneUnplugged,
    };

    enum class HeadphoneOutputLevelMode {
        Normal,
        HighPower,
    };

    Result GetTargetVolumeMin(Out<s32> out_target_min_volume);
    Result GetTargetVolumeMax(Out<s32> out_target_max_volume);
    Result GetTargetVolume(Out<s32> out_target_volume, Set::AudioOutputModeTarget target);
    Result SetTargetVolume(Set::AudioOutputModeTarget target, s32 target_volume);
    Result IsTargetMute(Out<bool> out_is_target_muted, Set::AudioOutputModeTarget target);
    Result SetTargetMute(bool is_muted, Set::AudioOutputModeTarget target);
    Result GetActiveOutputTarget(Out<Set::AudioOutputModeTarget> out_active_target);
    Result GetAudioOutputMode(Out<Set::AudioOutputMode> out_output_mode,
                              Set::AudioOutputModeTarget target);
    Result SetAudioOutputMode(Set::AudioOutputModeTarget target, Set::AudioOutputMode output_mode);
    Result GetForceMutePolicy(Out<ForceMutePolicy> out_mute_policy);
    Result GetOutputModeSetting(Out<Set::AudioOutputMode> out_output_mode,
                                Set::AudioOutputModeTarget target);
    Result SetOutputModeSetting(Set::AudioOutputModeTarget target,
                                Set::AudioOutputMode output_mode);
    Result SetHeadphoneOutputLevelMode(HeadphoneOutputLevelMode output_level_mode);
    Result GetHeadphoneOutputLevelMode(Out<HeadphoneOutputLevelMode> out_output_level_mode);
    Result NotifyHeadphoneVolumeWarningDisplayedEvent();
    Result SetSpeakerAutoMuteEnabled(bool is_speaker_auto_mute_enabled);
    Result IsSpeakerAutoMuteEnabled(Out<bool> out_is_speaker_auto_mute_enabled);
    Result AcquireTargetNotification(OutCopyHandle<Kernel::KReadableEvent> out_notification_event);
    Result Unknown5000(Out<SharedPointer<IAudioController>> out_audio_controller);

    KernelHelpers::ServiceContext service_context;

    Kernel::KEvent* notification_event;
    std::shared_ptr<Service::Set::ISystemSettingsServer> m_set_sys;
    std::array<s32, 6> m_target_volumes{{15, 15, 15, 15, 15, 15}};
    std::array<bool, 6> m_target_muted{{false, false, false, false, false, false}};
    Set::AudioOutputModeTarget m_active_target{Set::AudioOutputModeTarget::Speaker};
};

}

namespace Kernel {
class KReadableEvent;
}

namespace Service::Audio {

using AudioCore::Renderer::AudioDevice;

class IAudioDevice final : public ServiceFramework<IAudioDevice> {

public:
    explicit IAudioDevice(Core::System& system_, u64 applet_resource_user_id, u32 revision,
                          u32 device_num);
    ~IAudioDevice() override;

    bool CaptureSaveState(SaveStateBlob& out) override;
    bool RestoreSaveState(const SaveStateBlob& blob) override;
    SameBootPolicy SaveStateSameBootPolicy() const override {
        return SameBootPolicy::Restore;
    }
    bool RestoreSaveStateSameBoot(const SaveStateBlob& blob) override {
        return RestoreSaveState(blob);
    }

private:
    Result ListAudioDeviceName(
        OutArray<AudioDevice::AudioDeviceName, BufferAttr_HipcMapAlias> out_names,
        Out<s32> out_count);
    Result SetAudioDeviceOutputVolume(
        InArray<AudioDevice::AudioDeviceName, BufferAttr_HipcMapAlias> name, f32 volume);
    Result GetAudioDeviceOutputVolume(
        Out<f32> out_volume, InArray<AudioDevice::AudioDeviceName, BufferAttr_HipcMapAlias> name);
    Result GetActiveAudioDeviceName(
        OutArray<AudioDevice::AudioDeviceName, BufferAttr_HipcMapAlias> out_name);
    Result ListAudioDeviceNameAuto(
        OutArray<AudioDevice::AudioDeviceName, BufferAttr_HipcAutoSelect> out_names,
        Out<s32> out_count);
    Result SetAudioDeviceOutputVolumeAuto(
        InArray<AudioDevice::AudioDeviceName, BufferAttr_HipcAutoSelect> name, f32 volume);
    Result GetAudioDeviceOutputVolumeAuto(
        Out<f32> out_volume, InArray<AudioDevice::AudioDeviceName, BufferAttr_HipcAutoSelect> name);
    Result GetActiveAudioDeviceNameAuto(
        OutArray<AudioDevice::AudioDeviceName, BufferAttr_HipcAutoSelect> out_name);
    Result QueryAudioDeviceSystemEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result QueryAudioDeviceInputEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result QueryAudioDeviceOutputEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetActiveChannelCount(Out<u32> out_active_channel_count);
    Result ListAudioOutputDeviceName(
        OutArray<AudioDevice::AudioDeviceName, BufferAttr_HipcMapAlias> out_names,
        Out<s32> out_count);
    Result SetAudioDeviceOutputVolumeAutoTuneEnabled(bool enabled);
    Result IsAudioDeviceOutputVolumeAutoTuneEnabled(Out<bool> out_enabled);
    Result AcquireAudioDeviceNotification(OutCopyHandle<Kernel::KReadableEvent> out_event,
                                          u64 unknown);
    Result ReleaseAudioDeviceNotification(u64 unknown);

    KernelHelpers::ServiceContext service_context;
    std::unique_ptr<AudioCore::Renderer::AudioDevice> impl;
    Kernel::KEvent* event;
    Kernel::KEvent* notification_event;
};

}

namespace Service::Audio {

class IAudioIn final : public ServiceFramework<IAudioIn> {
public:
    explicit IAudioIn(Core::System& system_, AudioCore::AudioIn::Manager& manager,
                      size_t session_id, const std::string& device_name,
                      const AudioCore::AudioIn::AudioInParameter& in_params,
                      Kernel::KProcess* handle, u64 applet_resource_user_id);
    ~IAudioIn() override;

    std::shared_ptr<AudioCore::AudioIn::In> GetImpl() {
        return impl;
    }

    Result GetAudioInState(Out<u32> out_state);
    Result Start();
    Result Stop();
    Result AppendAudioInBuffer(
        InArray<AudioCore::AudioIn::AudioInBuffer, BufferAttr_HipcMapAlias> buffer,
        u64 buffer_client_ptr);
    Result AppendAudioInBufferAuto(
        InArray<AudioCore::AudioIn::AudioInBuffer, BufferAttr_HipcAutoSelect> buffer,
        u64 buffer_client_ptr);
    Result RegisterBufferEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetReleasedAudioInBuffers(OutArray<u64, BufferAttr_HipcMapAlias> out_audio_buffer,
                                     Out<u32> out_count);
    Result GetReleasedAudioInBuffersAuto(OutArray<u64, BufferAttr_HipcAutoSelect> out_audio_buffer,
                                         Out<u32> out_count);
    Result ContainsAudioInBuffer(Out<bool> out_contains_buffer, u64 buffer_client_ptr);
    Result GetAudioInBufferCount(Out<u32> out_buffer_count);
    Result SetDeviceGain(f32 device_gain);
    Result GetDeviceGain(Out<f32> out_device_gain);
    Result FlushAudioInBuffers(Out<bool> out_flushed);

private:
    Kernel::KProcess* process;
    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* event;
    std::shared_ptr<AudioCore::AudioIn::In> impl;
    Common::ScratchBuffer<u64> released_buffer;
};

}

namespace Service::Audio {

using AudioDeviceName = AudioCore::Renderer::AudioDevice::AudioDeviceName;
using Protocol = std::array<u32, 2>;

class IAudioIn;

class IAudioInManager final : public ServiceFramework<IAudioInManager> {
public:
    explicit IAudioInManager(Core::System& system_);
    ~IAudioInManager() override;

private:
    Result ListAudioIns(OutArray<AudioDeviceName, BufferAttr_HipcMapAlias> out_audio_ins,
                        Out<u32> out_count);
    Result OpenAudioIn(Out<AudioCore::AudioIn::AudioInParameterInternal> out_parameter_internal,
                       Out<SharedPointer<IAudioIn>> out_audio_in,
                       OutArray<AudioDeviceName, BufferAttr_HipcMapAlias> out_name,
                       InArray<AudioDeviceName, BufferAttr_HipcMapAlias> name,
                       AudioCore::AudioIn::AudioInParameter parameter,
                       InCopyHandle<Kernel::KProcess> process_handle,
                       ClientAppletResourceUserId aruid);

    Result ListAudioInsAuto(OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_audio_ins,
                            Out<u32> out_count);
    Result OpenAudioInAuto(Out<AudioCore::AudioIn::AudioInParameterInternal> out_parameter_internal,
                           Out<SharedPointer<IAudioIn>> out_audio_in,
                           OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_name,
                           InArray<AudioDeviceName, BufferAttr_HipcAutoSelect> name,
                           AudioCore::AudioIn::AudioInParameter parameter,
                           InCopyHandle<Kernel::KProcess> process_handle,
                           ClientAppletResourceUserId aruid);

    Result ListAudioInsAutoFiltered(
        OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_audio_ins, Out<u32> out_count);
    Result OpenAudioInProtocolSpecified(
        Out<AudioCore::AudioIn::AudioInParameterInternal> out_parameter_internal,
        Out<SharedPointer<IAudioIn>> out_audio_in,
        OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_name,
        InArray<AudioDeviceName, BufferAttr_HipcAutoSelect> name, Protocol protocol,
        AudioCore::AudioIn::AudioInParameter parameter,
        InCopyHandle<Kernel::KProcess> process_handle, ClientAppletResourceUserId aruid);

    std::shared_ptr<AudioCore::AudioIn::Manager> impl;
};

}

namespace Kernel {
class KReadableEvent;
}

namespace Service::Audio {

class IAudioOut : public ServiceFramework<IAudioOut> {
public:
    explicit IAudioOut(Core::System& system_, AudioCore::AudioOut::Manager& manager,
                       size_t session_id, const std::string& device_name,
                       const AudioCore::AudioOut::AudioOutParameter& in_params,
                       Kernel::KProcess* handle, u64 applet_resource_user_id);
    ~IAudioOut() override;

    std::shared_ptr<AudioCore::AudioOut::Out> GetImpl() {
        return impl;
    }

    Result GetAudioOutState(Out<u32> out_state);
    Result Start();
    Result Stop();
    Result AppendAudioOutBuffer(
        InArray<AudioCore::AudioOut::AudioOutBuffer, BufferAttr_HipcMapAlias> audio_out_buffer,
        u64 buffer_client_ptr);
    Result AppendAudioOutBufferAuto(
        InArray<AudioCore::AudioOut::AudioOutBuffer, BufferAttr_HipcAutoSelect> audio_out_buffer,
        u64 buffer_client_ptr);
    Result RegisterBufferEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetReleasedAudioOutBuffers(OutArray<u64, BufferAttr_HipcMapAlias> out_audio_buffer,
                                      Out<u32> out_count);
    Result GetReleasedAudioOutBuffersAuto(OutArray<u64, BufferAttr_HipcAutoSelect> out_audio_buffer,
                                          Out<u32> out_count);
    Result ContainsAudioOutBuffer(Out<bool> out_contains_buffer, u64 buffer_client_ptr);
    Result GetAudioOutBufferCount(Out<u32> out_buffer_count);
    Result GetAudioOutPlayedSampleCount(Out<u64> out_played_sample_count);
    Result FlushAudioOutBuffers(Out<bool> out_flushed);
    Result SetAudioOutVolume(f32 volume);
    Result GetAudioOutVolume(Out<f32> out_volume);

    bool CaptureSaveState(SaveStateBlob& out) override;
    bool RestoreSaveState(const SaveStateBlob& blob) override;
    SameBootPolicy SaveStateSameBootPolicy() const override {
        static const bool keep = Common::Switch::Get("EDEN_NX2_SS_AUDIOOUT_KEEP") != nullptr;
        return keep ? SameBootPolicy::KeepCurrent : SameBootPolicy::Restore;
    }
    bool RestoreSaveStateSameBoot(const SaveStateBlob& blob) override;

private:
    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* event;
    Kernel::KProcess* process;
    std::shared_ptr<AudioCore::AudioOut::Out> impl;
};

}

namespace Service::Audio {

using AudioDeviceName = AudioCore::Renderer::AudioDevice::AudioDeviceName;
class IAudioOut;

class IAudioOutManager final : public ServiceFramework<IAudioOutManager> {
public:
    explicit IAudioOutManager(Core::System& system_);
    ~IAudioOutManager() override;

    Result SetAllAudioOutVolume(f32 volume);

private:
    Result ListAudioOuts(OutArray<AudioDeviceName, BufferAttr_HipcMapAlias> out_audio_outs,
                         Out<u32> out_count);
    Result OpenAudioOut(Out<AudioCore::AudioOut::AudioOutParameterInternal> out_parameter_internal,
                        Out<SharedPointer<IAudioOut>> out_audio_out,
                        OutArray<AudioDeviceName, BufferAttr_HipcMapAlias> out_name,
                        InArray<AudioDeviceName, BufferAttr_HipcMapAlias> name,
                        AudioCore::AudioOut::AudioOutParameter parameter,
                        InCopyHandle<Kernel::KProcess> process_handle,
                        ClientAppletResourceUserId aruid);
    Result ListAudioOutsAuto(OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_audio_outs,
                             Out<u32> out_count);
    Result OpenAudioOutAuto(
        Out<AudioCore::AudioOut::AudioOutParameterInternal> out_parameter_internal,
        Out<SharedPointer<IAudioOut>> out_audio_out,
        OutArray<AudioDeviceName, BufferAttr_HipcAutoSelect> out_name,
        InArray<AudioDeviceName, BufferAttr_HipcAutoSelect> name,
        AudioCore::AudioOut::AudioOutParameter parameter,
        InCopyHandle<Kernel::KProcess> process_handle, ClientAppletResourceUserId aruid);

    std::shared_ptr<AudioCore::AudioOut::Manager> impl;
};

}

namespace Kernel {
class KReadableEvent;
}

namespace Service::Audio {

class IAudioRenderer final : public ServiceFramework<IAudioRenderer> {
public:
    explicit IAudioRenderer(Core::System& system_, std::shared_ptr<AudioCore::Renderer::Manager> manager_,
                            AudioCore::AudioRendererParameterInternal& params,
                            Kernel::KTransferMemory* transfer_memory, u64 transfer_memory_size,
                            Kernel::KProcess* process_handle_, u64 applet_resource_user_id,
                            s32 session_id);
    ~IAudioRenderer() override;

    bool CaptureSaveState(SaveStateBlob& out) override;
    bool RestoreSaveState(const SaveStateBlob& blob) override;
    SameBootPolicy SaveStateSameBootPolicy() const override {
        return SameBootPolicy::Restore;
    }
    bool CanRestoreSaveStateSameBoot(const SaveStateBlob& blob, std::string& why) override;
    bool RestoreSaveStateSameBoot(const SaveStateBlob& blob) override;
    bool HoldForSaveState(std::string& why) override;
    void ReleaseSaveStateHold() override;

private:
    Result GetSampleRate(Out<u32> out_sample_rate);
    Result GetSampleCount(Out<u32> out_sample_count);
    Result GetState(Out<u32> out_state);
    Result GetMixBufferCount(Out<u32> out_mix_buffer_count);
    Result RequestUpdate(OutBuffer<BufferAttr_HipcMapAlias> out_buffer,
                         OutBuffer<BufferAttr_HipcMapAlias> out_performance_buffer,
                         InBuffer<BufferAttr_HipcMapAlias> input);
    Result RequestUpdateAuto(OutBuffer<BufferAttr_HipcAutoSelect> out_buffer,
                             OutBuffer<BufferAttr_HipcAutoSelect> out_performance_buffer,
                             InBuffer<BufferAttr_HipcAutoSelect> input);
    Result Start();
    Result Stop();
    Result QuerySystemEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result SetRenderingTimeLimit(u32 rendering_time_limit);
    Result GetRenderingTimeLimit(Out<u32> out_rendering_time_limit);
    Result SetVoiceDropParameter(f32 voice_drop_parameter);
    Result GetVoiceDropParameter(Out<f32> out_voice_drop_parameter);

    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* rendered_event;
    std::shared_ptr<AudioCore::Renderer::Manager> manager;
    std::unique_ptr<AudioCore::Renderer::Renderer> impl;
    Kernel::KProcess* process_handle;
    Common::ScratchBuffer<u8> output_buffer;
    Common::ScratchBuffer<u8> performance_buffer;
};

}

namespace Service::Audio {

class IAudioDevice;
class IAudioRenderer;

class IAudioRendererManager final : public ServiceFramework<IAudioRendererManager> {
public:
    explicit IAudioRendererManager(Core::System& system_);
    ~IAudioRendererManager() override;

private:
    Result OpenAudioRenderer(Out<SharedPointer<IAudioRenderer>> out_audio_renderer,
                             AudioCore::AudioRendererParameterInternal parameter,
                             InCopyHandle<Kernel::KTransferMemory> tmem_handle, u64 tmem_size,
                             InCopyHandle<Kernel::KProcess> process_handle,
                             ClientAppletResourceUserId aruid);
    Result GetWorkBufferSize(Out<u64> out_size,
                             AudioCore::AudioRendererParameterInternal parameter);
    Result GetAudioDeviceService(Out<SharedPointer<IAudioDevice>> out_audio_device,
                                 ClientAppletResourceUserId aruid);
    Result GetAudioDeviceServiceWithRevisionInfo(Out<SharedPointer<IAudioDevice>> out_audio_device,
                                                 u32 revision, ClientAppletResourceUserId aruid);

    std::shared_ptr<AudioCore::Renderer::Manager> impl;
    u32 num_audio_devices{0};
};

}

namespace Core {
class System;
}

namespace Service::Audio {

class IFinalOutputRecorderManager final : public ServiceFramework<IFinalOutputRecorderManager> {
public:
    explicit IFinalOutputRecorderManager(Core::System& system_);
    ~IFinalOutputRecorderManager() override;
};

}

namespace Core {
class System;
}

namespace Service::Audio {

class IFinalOutputRecorderManagerForApplet final
    : public ServiceFramework<IFinalOutputRecorderManagerForApplet> {
public:
    explicit IFinalOutputRecorderManagerForApplet(Core::System& system_);
    ~IFinalOutputRecorderManagerForApplet() override;
};

}

namespace Service::Audio {

class IHardwareOpusDecoder final : public ServiceFramework<IHardwareOpusDecoder> {
public:
    explicit IHardwareOpusDecoder(Core::System& system_,
                                  AudioCore::OpusDecoder::HardwareOpus& hardware_opus);
    ~IHardwareOpusDecoder() override;

    Result Initialize(const AudioCore::OpusDecoder::OpusParametersEx& params,
                      Kernel::KTransferMemory* transfer_memory, u64 transfer_memory_size);
    Result Initialize(const AudioCore::OpusDecoder::OpusMultiStreamParametersEx& params,
                      Kernel::KTransferMemory* transfer_memory, u64 transfer_memory_size);

private:
    Result DecodeInterleavedOld(OutBuffer<BufferAttr_HipcMapAlias> out_pcm_data,
                                Out<u32> out_data_size, Out<u32> out_sample_count,
                                InBuffer<BufferAttr_HipcMapAlias> opus_data);
    Result SetContext(InBuffer<BufferAttr_HipcMapAlias> decoder_context);
    Result DecodeInterleavedForMultiStreamOld(OutBuffer<BufferAttr_HipcMapAlias> out_pcm_data,
                                              Out<u32> out_data_size, Out<u32> out_sample_count,
                                              InBuffer<BufferAttr_HipcMapAlias> opus_data);
    Result SetContextForMultiStream(InBuffer<BufferAttr_HipcMapAlias> decoder_context);
    Result DecodeInterleavedWithPerfOld(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias> opus_data);
    Result DecodeInterleavedForMultiStreamWithPerfOld(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias> opus_data);
    Result DecodeInterleavedWithPerfAndResetOld(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias> opus_data, bool reset);
    Result DecodeInterleavedForMultiStreamWithPerfAndResetOld(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias> opus_data, bool reset);
    Result DecodeInterleaved(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> opus_data,
        bool reset);
    Result DecodeInterleavedForMultiStream(
        OutBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> out_pcm_data,
        Out<u32> out_data_size, Out<u32> out_sample_count, Out<u64> out_time_taken,
        InBuffer<BufferAttr_HipcMapAlias | BufferAttr_HipcMapTransferAllowsNonSecure> opus_data,
        bool reset);

    std::unique_ptr<AudioCore::OpusDecoder::OpusDecoder> impl;
    Common::ScratchBuffer<u8> output_data;
};

}

namespace Service::Audio {

class IHardwareOpusDecoder;

using AudioCore::OpusDecoder::OpusMultiStreamParameters;
using AudioCore::OpusDecoder::OpusMultiStreamParametersEx;
using AudioCore::OpusDecoder::OpusParameters;
using AudioCore::OpusDecoder::OpusParametersEx;

class IHardwareOpusDecoderManager final : public ServiceFramework<IHardwareOpusDecoderManager> {
public:
    explicit IHardwareOpusDecoderManager(Core::System& system_);
    ~IHardwareOpusDecoderManager() override;

private:
    void OpenHwacodClient(HLERequestContext& ctx);
    Result OpenHardwareOpusDecoder(Out<SharedPointer<IHardwareOpusDecoder>> out_decoder,
                                   OpusParameters params, u32 tmem_size,
                                   InCopyHandle<Kernel::KTransferMemory> tmem_handle);
    Result GetWorkBufferSize(Out<u32> out_size, OpusParameters params);
    Result OpenHardwareOpusDecoderForMultiStream(
        Out<SharedPointer<IHardwareOpusDecoder>> out_decoder,
        InLargeData<OpusMultiStreamParameters, BufferAttr_HipcPointer> params, u32 tmem_size,
        InCopyHandle<Kernel::KTransferMemory> tmem_handle);
    Result GetWorkBufferSizeForMultiStream(
        Out<u32> out_size, InLargeData<OpusMultiStreamParameters, BufferAttr_HipcPointer> params);
    Result OpenHardwareOpusDecoderEx(Out<SharedPointer<IHardwareOpusDecoder>> out_decoder,
                                     OpusParametersEx params, u32 tmem_size,
                                     InCopyHandle<Kernel::KTransferMemory> tmem_handle);
    Result GetWorkBufferSizeEx(Out<u32> out_size, OpusParametersEx params);
    Result OpenHardwareOpusDecoderForMultiStreamEx(
        Out<SharedPointer<IHardwareOpusDecoder>> out_decoder,
        InLargeData<OpusMultiStreamParametersEx, BufferAttr_HipcPointer> params, u32 tmem_size,
        InCopyHandle<Kernel::KTransferMemory> tmem_handle);
    Result GetWorkBufferSizeForMultiStreamEx(
        Out<u32> out_size, InLargeData<OpusMultiStreamParametersEx, BufferAttr_HipcPointer> params);
    Result GetWorkBufferSizeExEx(Out<u32> out_size, OpusParametersEx params);
    Result GetWorkBufferSizeForMultiStreamExEx(
        Out<u32> out_size, InLargeData<OpusMultiStreamParametersEx, BufferAttr_HipcPointer> params);

    Core::System& system;
    AudioCore::OpusDecoder::OpusDecoderManager impl;
};

}

namespace Service::Audio {

struct Nx2SysmixStream {
    u32 id{};
    u32 owner{};
    u32 kind{};
    u64 buffer{};
    u64 size{};
    u32 sample_type{};
    u32 channels{};
    u32 sample_rate{};
    u32 frames{};
    bool open{};
    bool engaged{};
    double owed_frames{};
    u32 output_prefill_ticks{};
    u32 data_mode{};
    s32 data_threshold{};
    Kernel::KEvent* state_event{};
    Kernel::KEvent* data_event{};
    AudioCore::Sink::SinkStream* sink{};
    u64 data_offset{0x1040};
    f32 gain{1.0f};
    bool reported_samples{};
    std::string source;
    double report_seconds{};
    s32 report_peak{};
};

inline bool LoopbackUsesOutputMix() {
    static const bool on = Common::Switch::Get("EDEN_NX2_MIC_LOOPBACK_OUTPUT") != nullptr;
    return on;
}

inline bool LogAudioInput() {
    static const bool on = Common::Switch::Get("EDEN_NX2_AUDIO_IN_LEVEL") != nullptr;
    return on;
}

constexpr std::string_view RawInputDevice = "TrueRawAudioIn";

inline AudioCore::Sink::Sink& SinkFor(Core::System& system, const Nx2SysmixStream& stream) {
    return stream.kind ? system.AudioCore().GetInputSink() : system.AudioCore().GetOutputSink();
}

inline void SetSysmixEngaged(Core::System& system, Nx2SysmixStream& stream, bool engaged) {
    stream.engaged = engaged;
    stream.owed_frames = 0;
    if (!engaged && stream.sink && (!stream.sink->IsPaused() || stream.output_prefill_ticks != 0)) {
        stream.sink->Stop();
        stream.sink->ClearQueue();
        stream.output_prefill_ticks = 0;
    }
    if (stream.state_event) {
        stream.state_event->Signal(system.Kernel());
    }
}

struct Nx2SysmixStreams {
    std::mutex mutex;
    std::map<u32, std::shared_ptr<Nx2SysmixStream>> streams;
    u32 next_id{1};
    std::deque<s16> loopback;
    std::deque<s16> mic_tail;
};

constexpr std::size_t MaxLoopbackFrames = 48'000;

inline std::shared_ptr<Nx2SysmixStreams> Nx2SysmixStreamList() {
    static const auto list = std::make_shared<Nx2SysmixStreams>();
    return list;
}

namespace Devmgr {

class IUserSession final : public ServiceFramework<IUserSession> {
public:
    explicit IUserSession(Core::System& system_)
        : ServiceFramework{system_, "nx2:auddmg:u:manager"},
          service_context{system_, "nx2:auddmg:u:manager"},
          state_event{service_context.CreateEvent("nx2:auddmg:u:StateEvent")} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, &IUserSession::ListVirtualOutputDevices},
            {100, &IUserSession::GetDefaultVirtualOutputDevice},
            {300, &IUserSession::IsStreamFormatSupported},
            {401, &IUserSession::GetVirtualOutputDeviceProperties},
            {500, &IUserSession::AcquireStateChangeEvent},
            {700, &IUserSession::AttachStream},
            {800, &IUserSession::DetachStream},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::devmgr::IUserSession, functions);
    }

    ~IUserSession() override {
        service_context.CloseEvent(state_event);
    }

private:
    static constexpr std::size_t NameSize = 0x100;
    static constexpr std::string_view DeviceName = "AudioVirtualOutput0";
    static constexpr std::string_view PhysicalDeviceName = "AudioTvOutput";

    static void CopyName(u8* out, std::string_view name) {
        std::memcpy(out, name.data(), std::min(name.size(), NameSize - 1));
    }

    void ListVirtualOutputDevices(HLERequestContext& ctx) {
        std::array<u8, NameSize> names{};
        CopyName(names.data(), DeviceName);
        const u32 count = ctx.GetWriteBufferSize() >= NameSize ? 1 : 0;
        if (count) {
            ctx.WriteBuffer(names);
        }
        LOG_DEBUG(Service_Audio, "called, {} device", count);
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(count);
    }

    void GetDefaultVirtualOutputDevice(HLERequestContext& ctx) {
        std::array<u8, NameSize> name{};
        CopyName(name.data(), DeviceName);
        ctx.WriteBuffer(name);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void IsStreamFormatSupported(HLERequestContext& ctx) {
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void GetVirtualOutputDeviceProperties(HLERequestContext& ctx) {
        std::array<u8, 0x228> block{};
        const auto name = ctx.ReadBuffer(0);
        std::memcpy(block.data(), name.data(), std::min(name.size(), NameSize - 1));
        const auto put32 = [&](std::size_t offset, u32 value) {
            std::memcpy(block.data() + offset, &value, sizeof(value));
        };
        put32(0x100, 3);
        put32(0x104, 2);
        put32(0x108, 2);
        put32(0x10c, 48000);
        CopyName(block.data() + 0x110, PhysicalDeviceName);
        const u64 latency_ns = 10'000'000;
        std::memcpy(block.data() + 0x218, &latency_ns, sizeof(latency_ns));
        put32(0x220, 1);
        ctx.WriteBuffer(block);
        LOG_DEBUG(Service_Audio, "called for {}", Common::StringFromBuffer(name));
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void AcquireStateChangeEvent(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, state_event->GetReadableEvent());
    }

    void AttachStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto stream_id = rp.Pop<u32>();
        const auto functionality = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "attach stream {} to {} (functionality {})", stream_id,
                 Common::StringFromBuffer(ctx.ReadBuffer(0)), functionality);
        SetStreamEngaged(stream_id, true);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void DetachStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto stream_id = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "detach stream {}", stream_id);
        SetStreamEngaged(stream_id, false);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void SetStreamEngaged(u32 stream_id, bool engaged) {
        const auto list = Nx2SysmixStreamList();
        std::scoped_lock lk{list->mutex};
        if (const auto it = list->streams.find(stream_id); it != list->streams.end()) {
            SetSysmixEngaged(system, *it->second, engaged);
        }
    }

    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* state_event;
};

class IUserSessionManager final : public ServiceFramework<IUserSessionManager> {
public:
    explicit IUserSessionManager(Core::System& system_)
        : ServiceFramework{system_, "nx2:auddmg:u"} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, &IUserSessionManager::OpenUserSession},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::devmgr::IUserSessionManager, functions);
    }

private:
    void OpenUserSession(HLERequestContext& ctx) {
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IUserSession>(ctx, system);
    }
};

}

namespace Sysmix {

class IExternalStreamSession final : public ServiceFramework<IExternalStreamSession> {
public:
    explicit IExternalStreamSession(Core::System& system_,
                                     std::shared_ptr<Nx2SysmixStreams> streams_,
                                     std::shared_ptr<Nx2SysmixStream> stream_)
        : ServiceFramework{system_, "nx2:audsmx:u:stream"},
          service_context{system_, "nx2:audsmx:u:stream"}, streams{std::move(streams_)},
          stream{std::move(stream_)} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, &IExternalStreamSession::OpenStream},
            {1, &IExternalStreamSession::CloseStream},
            {2, &IExternalStreamSession::GetStreamState},
            {3, &IExternalStreamSession::GetStreamGain},
            {4, &IExternalStreamSession::SetStreamGain},
            {5, &IExternalStreamSession::AcquireStateChangeEvent},
            {6, &IExternalStreamSession::Succeed},
            {7, &IExternalStreamSession::AcquireDataEvent},
            {8, &IExternalStreamSession::Succeed},
            {9, &IExternalStreamSession::ClockStream},
            {10, &IExternalStreamSession::EchoFrames},
            {11, &IExternalStreamSession::EchoFrames},
            {12, &IExternalStreamSession::Succeed},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::sysmix::IExternalStreamSession, functions);
        std::scoped_lock lk{streams->mutex};
        stream->state_event = service_context.CreateEvent("nx2:audsmx:u:StreamStateEvent");
        stream->data_event = service_context.CreateEvent("nx2:audsmx:u:StreamDataEvent");
    }

    ~IExternalStreamSession() override {
        {
            std::scoped_lock lk{streams->mutex};
            streams->streams.erase(stream->id);
            if (stream->sink) {
                SinkFor(system, *stream).CloseStream(stream->sink);
                stream->sink = nullptr;
            }
            service_context.CloseEvent(stream->state_event);
            service_context.CloseEvent(stream->data_event);
            stream->state_event = nullptr;
            stream->data_event = nullptr;
        }
    }

private:
    void OpenStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto sample_type = rp.Pop<u32>();
        const auto channels = rp.Pop<u32>();
        const auto sample_rate = rp.Pop<u32>();
        const auto frames = rp.Pop<u32>();
        const auto prefill = rp.Pop<u32>();
        const auto flags = rp.Pop<u32>();
        LOG_INFO(Service_Audio,
                 "stream {} open: sample type {}, {} channels, {} Hz, {} frames, prefill {}, flags "
                 "{:#x}",
                 stream->id, sample_type, channels, sample_rate, frames, prefill, flags);
        const u32 sample_bytes = sample_type == 5 ? 4 : sample_type == 2 ? 2 : 0;
        const u64 data_offset = 0x1040 + ((flags & 1) ? 0x80 : 0);
        if (!frames || frames > 48000 || !channels || channels > 8 ||
            (sample_bytes &&
             data_offset + u64{frames + 1} * channels * sample_bytes > stream->size)) {
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidArgument);
            return;
        }
        {
            std::scoped_lock lk{streams->mutex};
            if (stream->sink) {
                SinkFor(system, *stream).CloseStream(stream->sink);
                stream->sink = nullptr;
            }
            stream->sample_type = sample_type;
            stream->channels = channels;
            stream->sample_rate = sample_rate;
            stream->frames = frames;
            stream->data_offset = data_offset;
            const bool input = stream->kind == 1;
            const bool from_microphone = stream->source.empty() || stream->source == RawInputDevice;
            if (sample_bytes && sample_rate == 48000 &&
                (channels == 1 || channels == 2 || (channels == 6 && !input))) {
                if (!input || from_microphone) {
                    stream->sink = SinkFor(system, *stream).AcquireSinkStream(
                        system, input || channels != 1 ? channels : 2,
                        input ? "NX2 Sysmix In" : "NX2 Sysmix",
                        input ? AudioCore::Sink::StreamType::In : AudioCore::Sink::StreamType::Out);
                    stream->sink->SetSystemVolume(stream->gain);
                }
            } else {
                LOG_WARNING(Service_Audio,
                            "Unsupported sysmix {} format: type {} channels {} rate {}",
                            input ? "input" : "output", sample_type, channels, sample_rate);
            }
            stream->owed_frames = 0;
            stream->output_prefill_ticks = 0;
            stream->open = true;
            stream->state_event->Signal(system.Kernel());
        }
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void CloseStream(HLERequestContext& ctx) {
        {
            std::scoped_lock lk{streams->mutex};
            stream->open = false;
            if (stream->sink) {
                SinkFor(system, *stream).CloseStream(stream->sink);
                stream->sink = nullptr;
            }
            stream->state_event->Signal(system.Kernel());
        }
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void GetStreamState(HLERequestContext& ctx) {
        u32 state{};
        {
            std::scoped_lock lk{streams->mutex};
            state = stream->open ? (stream->engaged ? 2 : 1) : 0;
        }
        LOG_DEBUG(Service_Audio, "stream {} state {}", stream->id, state);
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(state);
    }

    void GetStreamGain(HLERequestContext& ctx) {
        std::scoped_lock lk{streams->mutex};
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(stream->gain);
    }

    void SetStreamGain(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const f32 gain = rp.Pop<f32>();
        std::scoped_lock lk{streams->mutex};
        stream->gain = std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 0.0f;
        if (stream->sink)
            stream->sink->SetSystemVolume(stream->gain);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void AcquireStateChangeEvent(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, stream->state_event->GetReadableEvent());
    }

    void AcquireDataEvent(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto mode = rp.Pop<u32>();
        const auto threshold = rp.Pop<s32>();
        LOG_INFO(Service_Audio, "stream {} data event: mode {}, threshold {}", stream->id, mode,
                 threshold);
        {
            std::scoped_lock lk{streams->mutex};
            stream->data_mode = mode;
            stream->data_threshold = threshold;
            if (mode != 0 && stream->open && stream->kind == 0 &&
                static_cast<s64>(stream->frames) >= threshold) {
                stream->data_event->Signal(system.Kernel());
            }
        }
        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, stream->data_event->GetReadableEvent());
    }

    void EchoFrames(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto frames = rp.Pop<s32>();
        LOG_DEBUG(Service_Audio, "stream {} command {} frames {}", stream->id, ctx.GetCommand(),
                  frames);
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push<u32>(static_cast<u32>((std::max)(frames, 0)));
    }

    void ClockStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto ns = rp.Pop<s64>();
        LOG_DEBUG(Service_Audio, "stream {} clock {} ns", stream->id, ns);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void Succeed(HLERequestContext& ctx) {
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    KernelHelpers::ServiceContext service_context;
    std::shared_ptr<Nx2SysmixStreams> streams;
    std::shared_ptr<Nx2SysmixStream> stream;
};

class IUserSession final : public ServiceFramework<IUserSession> {
public:
    explicit IUserSession(Core::System& system_)
        : ServiceFramework{system_, "nx2:audsmx:u:session"} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {1, &IUserSession::CreateStream},
            {2, &IUserSession::EngageStreams},
            {3, &IUserSession::DisengageStreams},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::sysmix::IUserSession, functions);
        drain_timer = Core::Timing::CreateEvent(
            "nx2:audsmx:u drain",
            [state = streams, &system = system, owner = session_id](
                s64, std::chrono::nanoseconds) -> std::optional<std::chrono::nanoseconds> {
                Drain(system, *state, owner);
                return std::nullopt;
            });
        system.CoreTiming().ScheduleLoopingEvent(DrainInterval, DrainInterval, drain_timer);
    }

    ~IUserSession() override {
        system.CoreTiming().UnscheduleEvent(drain_timer);
    }

private:
    static constexpr std::chrono::nanoseconds DrainInterval{std::chrono::milliseconds{5}};
    static constexpr u32 OutputPrefillTicks = 4;
    static constexpr u64 ReadIndexOffset = 0x44;
    static constexpr u64 WriteIndexOffset = 0x1004;

    static void Drain(Core::System& system, Nx2SysmixStreams& state, u32 owner) {
        std::scoped_lock lk{state.mutex};
        auto& memory = system.ApplicationMemory();
        for (auto& [id, stream] : state.streams) {
            if (stream->owner != owner || !stream->open || stream->frames == 0 || !stream->buffer) {
                continue;
            }
            const u32 capacity = stream->frames + 1;
            const u32 write = memory.Read32(stream->buffer + WriteIndexOffset);
            const u32 read = memory.Read32(stream->buffer + ReadIndexOffset);
            if (write >= capacity || read >= capacity) {
                continue;
            }
            u32 filled = (write + capacity - read) % capacity;
            if (stream->engaged) {
                stream->owed_frames +=
                    stream->sample_rate * std::chrono::duration<double>(DrainInterval).count();
                const auto owed = static_cast<u32>(stream->owed_frames);
                stream->owed_frames -= owed;
                if (stream->kind == 1) {
                    filled = CaptureIntoRing(memory, state, *stream, write, filled, owed, capacity);
                    if (LogAudioInput()) {
                        stream->report_seconds +=
                            std::chrono::duration<double>(DrainInterval).count();
                    }
                    if (LogAudioInput() && stream->report_seconds >= 1.0) {
                        stream->report_seconds = 0.0;
                        const u32 read_index = memory.Read32(stream->buffer + ReadIndexOffset);
                        const u32 write_index = memory.Read32(stream->buffer + WriteIndexOffset);
                        const u64 stride = u64{stream->channels} *
                                           (stream->sample_type == 5 ? 4u : 2u);
                        std::array<s16, 4> head{};
                        if (read_index < capacity) {
                            memory.ReadBlock(stream->buffer + stream->data_offset +
                                                 u64{read_index} * stride,
                                             head.data(), head.size() * sizeof(s16));
                        }
                        LOG_INFO(Service_Audio,
                                 "sysmix stream {} in: read {} write {} at-read [{}, {}, {}, {}] "
                                 "peak {}",
                                 stream->id, read_index, write_index, head[0], head[1], head[2],
                                 head[3], stream->report_peak);
                        stream->report_peak = 0;
                    }
                } else if (stream->sink && stream->sink->GetQueueSize() < 8) {
                    const u32 remaining =
                        PlayFromRing(memory, state, *stream, read, filled, owed, capacity);
                    if (stream->output_prefill_ticks < OutputPrefillTicks &&
                        (remaining != filled || stream->output_prefill_ticks != 0)) {
                        if (++stream->output_prefill_ticks == OutputPrefillTicks) {
                            stream->sink->Start();
                        }
                    }
                    filled = remaining;
                }
            }
            const s64 available = stream->kind == 1 ? static_cast<s64>(filled)
                                                   : static_cast<s64>(capacity - 1 - filled);
            if (stream->data_event && stream->data_mode != 0 &&
                available >= stream->data_threshold) {
                stream->data_event->Signal(system.Kernel());
            }
        }
    }

    static u32 PlayFromRing(Core::Memory::Memory& memory, Nx2SysmixStreams& state,
                            Nx2SysmixStream& stream, u32 read, u32 filled, u32 owed,
                            u32 capacity) {
        const u32 taken = (std::min)(filled, owed);
        if (taken == 0) {
            return filled;
        }
        const u32 channels = stream.channels;
        const u32 output_channels = channels == 1 ? 2 : channels;
        std::vector<s16> samples(u64{taken} * output_channels);
        const u32 sample_bytes = stream.sample_type == 5 ? 4 : 2;
        std::vector<u8> input(u64{taken} * channels * sample_bytes);
        const u32 first = (std::min)(taken, capacity - read);
        const u64 data = stream.buffer + stream.data_offset;
        const u64 stride = u64{channels} * sample_bytes;
        memory.ReadBlock(data + u64{read} * stride, input.data(), first * stride);
        if (first < taken) {
            memory.ReadBlock(data, input.data() + first * stride, (taken - first) * stride);
        }
        s32 peak{};
        for (u32 frame = 0; frame < taken; ++frame) {
            for (u32 channel = 0; channel < output_channels; ++channel) {
                const u32 source = frame * channels + (channels == 1 ? 0 : channel);
                s16 sample{};
                if (sample_bytes == 4) {
                    f32 value{};
                    std::memcpy(&value, input.data() + source * 4, 4);
                    if (std::isfinite(value)) {
                        const f32 scaled = std::clamp(value, -1.0f, 1.0f) * 32768.0f;
                        sample = static_cast<s16>(std::clamp(scaled, -32768.0f, 32767.0f));
                    }
                } else {
                    std::memcpy(&sample, input.data() + source * 2, 2);
                }
                samples[u64{frame} * output_channels + channel] = sample;
                peak = (std::max)(peak, std::abs(static_cast<s32>(sample)));
            }
        }
        AudioCore::Sink::SinkBuffer buffer{taken, 0, 0, false};
        stream.sink->AppendBuffer(buffer, samples);
        for (u32 frame = 0; frame < taken; ++frame) {
            s32 sum{};
            for (u32 channel = 0; channel < output_channels; ++channel) {
                sum += samples[u64{frame} * output_channels + channel];
            }
            state.loopback.push_back(static_cast<s16>(sum / static_cast<s32>(output_channels)));
        }
        while (state.loopback.size() > MaxLoopbackFrames) {
            state.loopback.pop_front();
        }
        if (peak && !stream.reported_samples) {
            stream.reported_samples = true;
            LOG_INFO(Service_Audio, "sysmix stream {} output active: {} frames, PCM16 peak {}",
                     stream.id, taken, peak);
        }
        memory.Write32(stream.buffer + ReadIndexOffset, (read + taken) % capacity);
        return filled - taken;
    }

    static u32 CaptureIntoRing(Core::Memory::Memory& memory, Nx2SysmixStreams& state,
                               Nx2SysmixStream& stream, u32 write, u32 filled, u32 owed,
                               u32 capacity) {
        const u32 free_frames = capacity - 1 - filled;
        const u32 want = (std::min)(owed, free_frames);
        const bool microphone = stream.source.empty() || stream.source == RawInputDevice;
        if (!want || (microphone && !stream.sink)) {
            return filled;
        }
        std::vector<s16> frames(u64{want} * stream.channels, 0);
        if (microphone) {
            const u32 device_channels = (std::max)(stream.sink->GetDeviceChannels(), 1u);
            stream.sink->Start();
            const std::vector<s16> captured =
                stream.sink->PopSamples(u64{want} * device_channels);
            for (u32 frame = 0; frame < want; ++frame) {
                const u64 base = u64{frame} * device_channels;
                if (base + device_channels > captured.size()) {
                    break;
                }
                if (stream.channels == 1) {
                    s32 sum{};
                    for (u32 source = 0; source < device_channels; ++source) {
                        sum += captured[base + source];
                    }
                    frames[frame] = static_cast<s16>(sum / static_cast<s32>(device_channels));
                } else {
                    for (u32 channel = 0; channel < stream.channels; ++channel) {
                        frames[u64{frame} * stream.channels + channel] =
                            captured[base + channel % device_channels];
                    }
                }
            }
        } else {
            auto& source = LoopbackUsesOutputMix() ? state.loopback : state.mic_tail;
            for (u32 frame = 0; frame < want; ++frame) {
                s16 sample{};
                if (!source.empty()) {
                    sample = source.front();
                    source.pop_front();
                }
                for (u32 channel = 0; channel < stream.channels; ++channel) {
                    frames[u64{frame} * stream.channels + channel] = sample;
                }
            }
        }
        if (microphone) {
            for (const s16 sample : frames) {
                state.mic_tail.push_back(sample);
            }
            while (state.mic_tail.size() > MaxLoopbackFrames) {
                state.mic_tail.pop_front();
            }
        }
        const u32 sample_bytes = stream.sample_type == 5 ? 4 : 2;
        std::vector<u8> out(u64{want} * stream.channels * sample_bytes);
        s32 peak{};
        for (std::size_t i = 0; i < frames.size(); ++i) {
            const u64 offset = u64{i} * sample_bytes;
            if (sample_bytes == 4) {
                const f32 value = static_cast<f32>(frames[i]) / 32768.0f;
                std::memcpy(out.data() + offset, &value, 4);
            } else {
                std::memcpy(out.data() + offset, &frames[i], 2);
            }
            peak = (std::max)(peak, std::abs(static_cast<s32>(frames[i])));
        }
        stream.report_peak = (std::max)(stream.report_peak, peak);
        const u64 stride = u64{stream.channels} * sample_bytes;
        const u64 data = stream.buffer + stream.data_offset;
        const u32 first = (std::min)(want, capacity - write);
        memory.WriteBlock(data + u64{write} * stride, out.data(), first * stride);
        if (first < want) {
            memory.WriteBlock(data, out.data() + first * stride, (want - first) * stride);
        }
        memory.Write32(stream.buffer + WriteIndexOffset, (write + want) % capacity);
        if (peak && !stream.reported_samples) {
            stream.reported_samples = true;
            LOG_INFO(Service_Audio, "sysmix stream {} {} active: {} frames, PCM16 peak {}",
                     stream.id, microphone ? "input" : "loopback", want, peak);
        }
        return filled + want;
    }

    void CreateStream(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto kind = rp.Pop<u32>();
        const auto flags = rp.Pop<u32>();
        [[maybe_unused]] const auto pid = rp.Pop<u64>();
        const auto buffer = rp.Pop<u64>();
        const auto size = rp.Pop<u64>();
        const auto name = Common::StringFromBuffer(ctx.ReadBuffer(0));
        auto stream = std::make_shared<Nx2SysmixStream>();
        if (name.starts_with("OutputStream-")) {
            stream->kind = 0;
        } else if (name.starts_with("InputStream-")) {
            stream->kind = 1;
        } else {
            stream->kind = kind;
        }
        stream->buffer = buffer;
        stream->size = size;
        if (const auto suffix = name.rfind("<="); suffix != std::string::npos) {
            stream->source = name.substr(suffix + 2);
        }
        {
            std::scoped_lock lk{streams->mutex};
            stream->id = streams->next_id++;
            stream->owner = session_id;
            streams->streams.emplace(stream->id, stream);
        }
        LOG_INFO(Service_Audio,
                 "stream {} '{}': kind {} ({}), flags {:#x}, buffer {:#x} size {:#x}", stream->id,
                 name, kind, stream->kind ? "input" : "output", flags, buffer, size);
        IPC::ResponseBuilder rb{ctx, 3, 0, 1};
        rb.Push(ResultSuccess);
        rb.Push(stream->id);
        rb.PushIpcInterface<IExternalStreamSession>(ctx, system, streams, stream);
    }

    void SetEngaged(HLERequestContext& ctx, bool engaged) {
        const auto buffer = ctx.ReadBuffer(0);
        std::vector<u32> ids(buffer.size() / sizeof(u32));
        std::memcpy(ids.data(), buffer.data(), ids.size() * sizeof(u32));
        {
            std::scoped_lock lk{streams->mutex};
            for (const u32 id : ids) {
                if (const auto it = streams->streams.find(id); it != streams->streams.end()) {
                    SetSysmixEngaged(system, *it->second, engaged);
                }
            }
        }
        LOG_INFO(Service_Audio, "{} streams {}", engaged ? "engage" : "disengage",
                 fmt::join(ids, ","));
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void EngageStreams(HLERequestContext& ctx) {
        SetEngaged(ctx, true);
    }

    void DisengageStreams(HLERequestContext& ctx) {
        SetEngaged(ctx, false);
    }

    static inline std::atomic<u32> next_session_id{1};
    const u32 session_id = next_session_id++;
    std::shared_ptr<Nx2SysmixStreams> streams = Nx2SysmixStreamList();
    std::shared_ptr<Core::Timing::EventType> drain_timer;
};

class IUserSessionManager final : public ServiceFramework<IUserSessionManager> {
public:
    explicit IUserSessionManager(Core::System& system_)
        : ServiceFramework{system_, "nx2:audsmx:u"} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, &IUserSessionManager::OpenUserSession},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::sysmix::IUserSessionManager, functions);
    }

private:
    void OpenUserSession(HLERequestContext& ctx) {
        LOG_DEBUG(Service_Audio, "called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IUserSession>(ctx, system);
    }
};

}

}

namespace Service::Audio {

class IUserClientSession final : public ServiceFramework<IUserClientSession> {
public:
    explicit IUserClientSession(Core::System& system_,
                                std::shared_ptr<IAudioOutManager> audio_out_manager_,
                                std::shared_ptr<IAudioRendererManager> audio_renderer_manager_)
        : ServiceFramework{system_, "nx2:aud:u"}, audio_out_manager{std::move(audio_out_manager_)},
          audio_renderer_manager{std::move(audio_renderer_manager_)} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {1, &IUserClientSession::GetAudioOutManager},
            {2, &IUserClientSession::GetAudioRendererManager},
        };
        // clang-format on
        RegisterHandlers(Xspe::nn::audio::detail::INativeAudioManager, functions);
    }

private:
    void GetAudioOutManager(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const u32 arg = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "Switch 2 aud:u 1 arg={}, returning IAudioOutManager", arg);
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface(ctx, audio_out_manager);
    }

    void GetAudioRendererManager(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const u32 arg = rp.Pop<u32>();
        LOG_INFO(Service_Audio, "Switch 2 aud:u 2 arg={}, returning IAudioRendererManager", arg);
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface(ctx, audio_renderer_manager);
    }

    std::shared_ptr<IAudioOutManager> audio_out_manager;
    std::shared_ptr<IAudioRendererManager> audio_renderer_manager;
};

}

namespace Service::Audio {
using HwacodParameter = std::array<u32, 72>;
using HwacodSharedParameter = std::array<u32, 24>;

class IHwacodManager final : public ServiceFramework<IHwacodManager> {
public:
    IHwacodManager(Core::System& system_, HwacodSharedParameter layout_,
                   Kernel::KTransferMemory* transfer_, u64 io_, u64 io_size_)
        : ServiceFramework{system_, "IHwacodManager"}, layout{layout_}, transfer{transfer_},
          memory{transfer_->GetOwner()->GetMemory()}, io{io_}, io_size{io_size_},
          context{system_, "IHwacodManager"} {
        transfer->Open(system.Kernel());
        event = context.CreateEvent("HwacodCompletion");
        static const HandlerBinding functions[] = {
            {0, &IHwacodManager::InitializeInstance},
            {1, &IHwacodManager::FinalizeInstance},
            {10, &IHwacodManager::Execute},
        };
        RegisterHandlers(Xspe::eglantine::audio::IHwacodManager, functions);
    }
    ~IHwacodManager() override {
        for (auto& [id, state] : instances)
            opus_decoder_destroy(state.decoder);
        context.CloseEvent(event);
        transfer->Close(system.Kernel());
    }
    Kernel::KReadableEvent& CompletionEvent() {
        return event->GetReadableEvent();
    }

private:
    struct Instance {
        ::OpusDecoder* decoder;
        u32 rate;
        u32 channels;
    };
    void Reply(HLERequestContext& ctx, Result result) {
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(result);
    }
    void InitializeInstance(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const u32 id = rp.Pop<u32>();
        HwacodParameter p{};
        const auto bytes = ctx.ReadBuffer();
        if (bytes.size() != sizeof(p)) {
            Reply(ctx, ResultInvalidArgument);
            return;
        }
        std::memcpy(p.data(), bytes.data(), sizeof(p));
        LOG_INFO(Service_Audio, "hwacod initialize id={} kind={} rate={} channels={}", id, p[0],
                 p[2], p[3]);
        if (id >= layout[14] || p[0] != 1 || p[1] != 0) {
            Reply(ctx, ResultNotSupported);
            return;
        }
        int error{};
        auto* decoder = opus_decoder_create(static_cast<int>(p[2]), static_cast<int>(p[3]), &error);
        if (!decoder || error != OPUS_OK) {
            Reply(ctx, ResultLibOpusBadArg);
            return;
        }
        if (auto it = instances.find(id); it != instances.end())
            opus_decoder_destroy(it->second.decoder);
        instances[id] = {decoder, p[2], p[3]};
        Reply(ctx, ResultSuccess);
    }
    void FinalizeInstance(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto id = rp.Pop<u32>();
        if (auto it = instances.find(id); it != instances.end()) {
            opus_decoder_destroy(it->second.decoder);
            instances.erase(it);
        }
        Reply(ctx, ResultSuccess);
    }
    void Execute(HLERequestContext& ctx) {
        const auto tasks = ctx.ReadBuffer();
        const u32 capacity = layout[17] + 1;
        const u64 ring_offset = layout[11];
        const u64 data_offset = layout[9];
        const u32 input_stride = layout[15], output_stride = layout[16];
        if (tasks.size() % 16 || capacity < 2 || capacity > 4096 || ring_offset > io_size ||
            128ULL + capacity * 64ULL > io_size - ring_offset) {
            Reply(ctx, ResultInvalidArgument);
            return;
        }
        const u64 ring = io + ring_offset;
        const u32 batch = static_cast<u32>(tasks.size() / 16);
        u32 write = memory.Read32(ring + 4);
        const u32 read = memory.Read32(ring + 0x44);
        if (write >= capacity || read >= capacity ||
            batch > (read + capacity - write - 1) % capacity) {
            Reply(ctx, ResultBufferCountReached);
            return;
        }
        for (size_t offset = 0; offset < tasks.size(); offset += 16) {
            u64 header{};
            u32 length{};
            std::memcpy(&header, tasks.data() + offset, 8);
            std::memcpy(&length, tasks.data() + offset + 8, 4);
            const u32 id = (header >> 16) & 0xffff, slot = (header >> 32) & 0xffff;
            Result result = ResultSuccess;
            u32 output_bytes{};
            const auto it = instances.find(id);
            const u64 slot_offset = data_offset + u64{slot} * (input_stride + u64{output_stride});
            if (it == instances.end() || slot >= layout[17] || length > input_stride ||
                slot_offset > io_size ||
                input_stride + u64{output_stride} > io_size - slot_offset) {
                result = ResultInvalidArgument;
            } else {
                auto& state = it->second;
                const u32 max_frames = std::min(5760U, output_stride / (2 * state.channels));
                if (!max_frames || length > 0x10000) {
                    result = ResultInvalidArgument;
                } else {
                    std::vector<u8> packet(length);
                    memory.ReadBlock(io + slot_offset, packet.data(), packet.size());
                    std::vector<s16> pcm(max_frames * state.channels);
                    const u8* data = packet.data();
                    u32 count = length;
                    if (length >= 8) {
                        const u32 framed = (u32{data[0]} << 24) | (u32{data[1]} << 16) |
                                           (u32{data[2]} << 8) | data[3];
                        if (framed == length - 8) {
                            data += 8;
                            count -= 8;
                        }
                    }
                    if (tasks[offset + 12])
                        opus_decoder_ctl(state.decoder, OPUS_RESET_STATE);
                    const int frames = opus_decode(state.decoder, data, static_cast<int>(count),
                                                   pcm.data(), static_cast<int>(max_frames), 0);
                    if (frames < 0)
                        result = ResultLibOpusInvalidPacket;
                    else {
                        output_bytes = static_cast<u32>(frames) * state.channels * 2;
                        WriteGuest(io + slot_offset + input_stride, pcm.data(), output_bytes);
                    }
                }
            }
            if (result != ResultSuccess) {
                LOG_ERROR(Service_Audio,
                          "hwacod task failed instance={} slot={} input_bytes={} result={:#x}", id,
                          slot, length, result.raw);
            }
            std::array<u8, 64> completion{};
            std::memcpy(completion.data(), &header, 8);
            std::memcpy(completion.data() + 16, &output_bytes, 4);
            const u32 raw = result.raw;
            std::memcpy(completion.data() + 20, &raw, 4);
            WriteGuest(ring + 128 + u64{write} * 64, completion.data(), completion.size());
            write = (write + 1) % capacity;
        }
        memory.Write32(ring + 4, write);
        event->Signal(system.Kernel());
        Reply(ctx, ResultSuccess);
    }
    void WriteGuest(u64 address, const void* data, size_t size) {
        memory.WriteBlock(address, data, size);
    }
    HwacodSharedParameter layout;
    Kernel::KTransferMemory* transfer;
    Core::Memory::Memory& memory;
    u64 io, io_size;
    KernelHelpers::ServiceContext context;
    Kernel::KEvent* event{};
    std::map<u32, Instance> instances;
};

class IHwacodClient final : public ServiceFramework<IHwacodClient> {
public:
    explicit IHwacodClient(Core::System& system_)
        : ServiceFramework{system_, "IHwacodClient"}, impl{system_} {
        static const HandlerBinding functions[] = {
            {0, &IHwacodClient::InstanceSize},
            {1, &IHwacodClient::TaskSize},
            {10, &IHwacodClient::OpenManager},
        };
        RegisterHandlers(Xspe::eglantine::audio::IHwacodClient, functions);
    }

private:
    void InstanceSize(HLERequestContext& ctx) {
        HwacodParameter p{};
        const auto bytes = ctx.ReadBuffer();
        if (bytes.size() != sizeof(p)) {
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidArgument);
            return;
        }
        std::memcpy(p.data(), bytes.data(), sizeof(p));
        u32 size{};
        Result result = ResultNotSupported;
        if (p[0] == 1 && !p[1]) {
            AudioCore::OpusDecoder::OpusParametersEx params{};
            params.sample_rate = p[2];
            params.channel_count = p[3];
            params.use_large_frame_size = true;
            result = impl.GetWorkBufferSizeEx(params, size);
        }
        LOG_INFO(Service_Audio, "hwacod instance size kind={} rate={} channels={} size={}", p[0],
                 p[2], p[3], size);
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(result);
        rb.Push(size);
    }
    void TaskSize(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const u32 count = rp.Pop<u32>();
        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(count > 0 && count < 4096 ? ResultSuccess : ResultInvalidArgument);
        rb.Push(count > 0 && count < 4096 ? 128 + (count + 1) * 16 : 0U);
    }
    void OpenManager(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const auto layout = rp.PopRaw<HwacodSharedParameter>();
        const u64 transfer_size = rp.Pop<u64>(), io = rp.Pop<u64>(), io_size = rp.Pop<u64>();
        const u32 flags = rp.Pop<u32>();
        auto transfer = ctx.GetObjectFromHandle<Kernel::KTransferMemory>(ctx.GetCopyHandle(0));
        LOG_INFO(Service_Audio,
                 "hwacod open transfer={:#x} io={:#x} size={:#x} flags={} instances={} tasks={} "
                 "ring={:#x} input={} output={}",
                 transfer_size, io, io_size, flags, layout[14], layout[17], layout[11], layout[15],
                 layout[16]);
        if (transfer.IsNull() || transfer_size > transfer->GetSize() || layout[0] != 1 ||
            !layout[14] || layout[14] > 4096 || !layout[17] || layout[17] >= 4096 || !io ||
            io_size == 0 || io_size > 0x10000000 || io + io_size < io || layout[12] > io_size) {
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidArgument);
            return;
        }
        auto& memory = transfer->GetOwner()->GetMemory();
        for (u64 offset = 0; offset < io_size; offset += 0x1000) {
            if (!memory.IsValidVirtualAddress(io + offset)) {
                IPC::ResponseBuilder rb{ctx, 2};
                rb.Push(ResultInvalidAddressInfo);
                return;
            }
        }
        if (!memory.IsValidVirtualAddress(io + io_size - 1)) {
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(ResultInvalidAddressInfo);
            return;
        }
        auto manager = std::make_shared<IHwacodManager>(system, layout, transfer.GetPointerUnsafe(),
                                                        io, io_size);
        IPC::ResponseBuilder rb{ctx, 3, 1, 1};
        rb.Push(ResultSuccess);
        rb.Push<u32>(0);
        rb.PushCopyObjects(ctx, manager->CompletionEvent());
        rb.PushIpcInterface(ctx, manager);
    }
    AudioCore::OpusDecoder::OpusDecoderManager impl;
};
}
