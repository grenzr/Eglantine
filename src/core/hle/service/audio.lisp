;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IAudioOutManagerForApplet"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audout:a\"}")
  (register "nn::audio::detail::IAudioOutManagerForApplet"))

(defconstructor "IAudioSnoopManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"auddev\"}")
  (register "nn::audio::detail::IAudioSnoopManager"))

(defconstructor "IAudioInManagerForApplet"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audin:a\"}")
  (register "nn::audio::detail::IAudioInManagerForApplet"))

(defconstructor "IAudioRendererManagerForApplet"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audren:a\"}")
  (register "nn::audio::detail::IAudioRendererManagerForApplet"))

(defconstructor "IAudioOutManagerForDebugger"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audout:d\"}")
  (register "nn::audio::detail::IAudioOutManagerForDebugger"))

(defconstructor "IAudioInManagerForDebugger"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audin:d\"}")
  (register "eglantine::audio::IAudioInManagerForDebugger"))

(defconstructor "IFinalOutputRecorderManagerForDebugger"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audrec:d\"}")
  (register "eglantine::audio::IFinalOutputRecorderManagerForDebugger"))

(defconstructor "IAudioRendererManagerForDebugger"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audren:d\"}")
  (register "eglantine::audio::IAudioRendererManagerForDebugger"))

(defconstructor "IAudioSystemManagerForApplet"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"aud:a\"}")
  (register "nn::audio::detail::IAudioSystemManagerForApplet"))

(defconstructor "IAudioSystemManagerForDebugger"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"aud:d\"}")
  (register "nn::audio::detail::IAudioSystemManagerForDebugger"))

(defconstructor "IAudioInManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audin:u\"}" "impl{std::make_shared<AudioCore::AudioIn::Manager>( system_)}")
  (register "nn::audio::detail::IAudioInManager"
    (0 (d "ListAudioIns"))
    (1 (d "OpenAudioIn"))
    (2 (d "ListAudioIns"))
    (3 (d "OpenAudioIn"))
    (4 (d "ListAudioInsAutoFiltered"))
    (5 (d "OpenAudioInProtocolSpecified"))))

(defconstructor "IAudioOutManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audout:u\"}" "impl(std::make_shared<AudioCore::AudioOut::Manager>(system_))")
  (register "nn::audio::detail::IAudioOutManager"
    (0 (d "ListAudioOuts"))
    (1 (d "OpenAudioOut"))
    (2 (d "ListAudioOutsAuto"))
    (3 (d "OpenAudioOutAuto"))))

(defconstructor "IAudioRendererManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audren:u\"}" "impl(std::make_shared<AudioCore::Renderer::Manager>(system_))")
  (register "nn::audio::detail::IAudioRendererManager"
    (0 (d "OpenAudioRenderer"))
    (1 (d "GetWorkBufferSize"))
    (2 (d "GetAudioDeviceService"))
    (3 "StubReplyInterface")
    (4 (d "GetAudioDeviceServiceWithRevisionInfo"))))

(defconstructor "IFinalOutputRecorder"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IFinalOutputRecorder\"}")
  (register "nn::audio::detail::IFinalOutputRecorder"))

(defconstructor "IFinalOutputRecorderManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audrec:u\"}")
  (register "nn::audio::detail::IFinalOutputRecorderManager"))

(defconstructor "IFinalOutputRecorderManagerForApplet"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"audrec:a\"}")
  (register "nn::audio::detail::IFinalOutputRecorderManagerForApplet"))

(defconstructor "IHardwareOpusDecoder"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_" "HardwareOpus& hardware_opus")
  :initializers ("ServiceFramework{system_, \"IHardwareOpusDecoder\"}" "impl{std::make_unique<AudioCore::OpusDecoder::OpusDecoder>(system_, hardware_opus)}")
  (register "nn::codec::detail::IHardwareOpusDecoder"
    (0 (d "DecodeInterleavedOld"))
    (1 (d "SetContext"))
    (2 (d "DecodeInterleavedForMultiStreamOld"))
    (3 (d "SetContextForMultiStream"))
    (4 (d "DecodeInterleavedWithPerfOld"))
    (5 (d "DecodeInterleavedForMultiStreamWithPerfOld"))
    (6 (d "DecodeInterleavedWithPerfAndResetOld"))
    (7 (d "DecodeInterleavedForMultiStreamWithPerfAndResetOld"))
    (8 (d "DecodeInterleaved"))
    (9 (d "DecodeInterleavedForMultiStream"))))

(defconstructor "IHardwareOpusDecoderManager"
  :namespace "Service::Audio"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"hwopus\"}" "system{system_}" "impl{system}")
  (register "nn::codec::detail::IHardwareOpusDecoderManager"
    (0 (d "OpenHardwareOpusDecoder"))
    (1 (d "GetWorkBufferSize"))
    (2 (d "OpenHardwareOpusDecoderForMultiStream"))
    (3 (d "GetWorkBufferSizeForMultiStream"))
    (4 (d "OpenHardwareOpusDecoderEx"))
    (5 (d "GetWorkBufferSizeEx"))
    (6 (d "OpenHardwareOpusDecoderForMultiStreamEx"))
    (7 (d "GetWorkBufferSizeForMultiStreamEx"))
    (8 (d "GetWorkBufferSizeExEx"))
    (9 (d "GetWorkBufferSizeForMultiStreamExEx"))
    (100 "OpenHwacodClient")))
