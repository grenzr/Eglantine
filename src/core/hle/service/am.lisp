;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IAllSystemAppletProxiesService"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"appletAE\"}" "m_window_system{window_system}")
  (register "nn::am::service::IAllSystemAppletProxiesService"
    (100 (d "OpenSystemAppletProxy"))
    (110 (d "OpenSystemAppletProxy"))
    (200 (d "OpenLibraryAppletProxyOld"))
    (201 (d "OpenLibraryAppletProxy"))
    (300 (d "OpenOverlayAppletProxy"))
    (350 (d "OpenSystemApplicationProxy"))
    (450 (d "GetSystemProcessCommonFunctions"))
    (460 (d "GetAppletAlternativeFunctions"))))

(defconstructor "IAppletCommonFunctions"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet_")
  :initializers ("ServiceFramework{system_, \"IAppletCommonFunctions\"}" "applet{std::move(applet_)}")
  (register "nn::am::service::IAppletCommonFunctions"
    (42 (d "SetDisplayMagnification"))
    (50 (d "SetHomeButtonDoubleClickEnabled"))
    (51 (d "GetHomeButtonDoubleClickEnabled"))
    (70 (d "SetCpuBoostRequestPriority"))
    (300 (d "GetCurrentApplicationId"))
    (320 (d "SetGpuTimeSliceBoost"))
    (350 (d "Unknown350"))))

(defconstructor "IApplicationAccessor"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"IApplicationAccessor\"}" "m_window_system(window_system)" "m_applet(std::move(applet))")
  (register "nn::am::service::IApplicationAccessor"
    (0 (d "GetAppletStateChangedEvent"))
    (10 (d "Start"))
    (20 (d "RequestExit"))
    (25 (d "Terminate"))
    (30 (d "GetResult"))
    (101 (d "RequestForApplicationToGetForeground"))
    (112 (d "GetCurrentLibraryApplet"))
    (121 (d "PushLaunchParameter"))
    (122 (d "GetApplicationControlProperty"))
    (130 (d "SetUsers"))
    (131 (d "CheckRightsEnvironmentAvailable"))
    (132 (d "GetNsRightsEnvironmentHandle"))
    (150 (d "ReportApplicationExitTimeout"))))

(defconstructor "IApplicationCreator"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"IApplicationCreator\"}" "m_window_system{window_system}")
  (register "nn::am::service::IApplicationCreator"
    (0 (d "CreateApplication"))
    (10 (d "CreateSystemApplication"))))

(defconstructor "IApplicationFunctions"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"IApplicationFunctions\"}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IApplicationFunctions"
    (0 "StubReplyZeroed")
    (1 (d "PopLaunchParameter"))
    (10 "StubReplyZeroed")
    (11 "StubReplyZeroed")
    (12 (d "CreateApplicationAndRequestToStart"))
    (13 "StubReplyZeroed")
    (14 "StubReplyZeroed")
    (15 "StubReplyZeroed")
    (20 (d "EnsureSaveData"))
    (21 (d "GetDesiredLanguage"))
    (22 (d "SetTerminateResult"))
    (23 (d "GetDisplayVersion"))
    (24 "StubReplyZeroed")
    (25 (d "ExtendSaveData"))
    (26 (d "GetSaveDataSize"))
    (27 (d "CreateCacheStorage"))
    (28 (d "GetSaveDataSizeMax"))
    (29 (d "GetCacheStorageMax"))
    (30 (d "BeginBlockingHomeButtonShortAndLongPressed"))
    (31 (d "EndBlockingHomeButtonShortAndLongPressed"))
    (32 (d "BeginBlockingHomeButton"))
    (33 (d "EndBlockingHomeButton"))
    (35 "StubReplyZeroed")
    (36 "StubReplyZeroed")
    (37 "StubReplyEvent")
    (40 (d "NotifyRunning"))
    (50 (d "GetPseudoDeviceId"))
    (60 (d "SetMediaPlaybackStateForApplication"))
    (65 (d "IsGamePlayRecordingSupported"))
    (66 (d "InitializeGamePlayRecording"))
    (67 (d "SetGamePlayRecordingState"))
    (68 "StubReplyZeroed")
    (70 "StubReplyZeroed")
    (71 "StubReplyZeroed")
    (72 "StubReplyZeroed")
    (80 "StubReplyZeroed")
    (90 (d "EnableApplicationCrashReport"))
    (100 (d "InitializeApplicationCopyrightFrameBuffer"))
    (101 (d "SetApplicationCopyrightImage"))
    (102 (d "SetApplicationCopyrightVisibility"))
    (110 (d "QueryApplicationPlayStatistics"))
    (111 (d "QueryApplicationPlayStatisticsByUid"))
    (112 "StubReplyZeroed")
    (113 "StubReplyZeroed")
    (120 (d "ExecuteProgram"))
    (121 (d "ClearUserChannel"))
    (122 (d "UnpopToUserChannel"))
    (123 (d "GetPreviousProgramIndex"))
    (124 "StubReplyZeroed")
    (130 (d "GetGpuErrorDetectedSystemEvent"))
    (131 "StubReplyZeroed")
    (140 (d "GetFriendInvitationStorageChannelEvent"))
    (141 (d "TryPopFromFriendInvitationStorageChannel"))
    (150 (d "GetNotificationStorageChannelEvent"))
    (151 "StubReplyInterface")
    (160 (d "GetHealthWarningDisappearedSystemEvent"))
    (170 "StubReplyZeroed")
    (180 "StubReplyZeroed")
    (181 "StubReplyZeroed")
    (190 "StubReplyZeroed")
    (200 "StubReplyZeroed")
    (210 (d "GetOperationModeRefreshEvent"))
    (220 "StubReplyZeroed")
    (230 (d "IsTensorRtSupported"))
    (300 "StubReplyInterface")
    (310 "StubReplyZeroed")
    (320 (d "Unknown320"))
    (321 (d "Unknown321"))
    (330 (d "Unknown330"))
    (500 "StubReplyEvent")
    (1000 "StubReplyInterface")
    (1001 (d "PrepareForJit"))
    (2000 "StubReplyZeroed")))

(defconstructor "IApplicationProxy"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "Kernel::KProcess* process" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"IApplicationProxy\"}" "m_window_system{window_system}" "m_process{process}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IApplicationProxy"
    (0 (d "GetCommonStateGetter"))
    (1 (d "GetSelfController"))
    (2 (d "GetWindowController"))
    (3 (d "GetAudioController"))
    (4 (d "GetDisplayController"))
    (10 (d "GetProcessWindingController"))
    (11 (d "GetLibraryAppletCreator"))
    (20 (d "GetApplicationFunctions"))
    (40 (d "GetPerformanceFunctions"))
    (50 "GetNx2Interface")
    (60 (d "GetGraphicsScalingParametersFunctions"))
    (70 "GetNx2Interface")
    (80 "GetNx2Interface")
    (90 "GetNx2Interface")
    (1000 (d "GetDebugFunctions"))))

(defconstructor "IApplicationProxyService"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"appletOE\"}" "m_window_system{window_system}")
  (register "nn::am::service::IApplicationProxyService"
    (0 (d "OpenApplicationProxy"))
    (10 (d "OpenApplicationProxy"))
    (2000 "StubReplyInterface")))

(defconstructor "IAudioController"
  :namespace "Service::AM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IAudioController\"}")
  (register "nn::am::service::IAudioController"
    (0 (d "SetExpectedMasterVolume"))
    (1 (d "GetMainAppletExpectedMasterVolume"))
    (2 (d "GetLibraryAppletExpectedMasterVolume"))
    (3 (d "ChangeMainAppletMasterVolume"))
    (4 (d "SetTransparentVolumeRate"))
    (5 "StubReplyZeroed")))

(defconstructor "ICommonStateGetter"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"ICommonStateGetter\"}" "m_applet{std::move(applet)}")
  (register "nn::am::service::ICommonStateGetter"
    (0 (d "GetEventHandle"))
    (1 (d "ReceiveMessage"))
    (2 "StubReplyZeroed")
    (3 "StubReplyZeroed")
    (4 "StubReplyZeroed")
    (5 (d "GetOperationMode"))
    (6 (d "GetPerformanceMode"))
    (7 "StubReplyZeroed")
    (8 (d "GetBootMode"))
    (9 (d "GetCurrentFocusState"))
    (10 (d "RequestToAcquireSleepLock"))
    (11 (d "ReleaseSleepLock"))
    (12 (d "ReleaseSleepLockTransiently"))
    (13 (d "GetAcquiredSleepLockEvent"))
    (14 "StubReplyZeroed")
    (15 "StubReplyEvent")
    (20 (d "PushToGeneralChannel"))
    (30 (d "GetHomeButtonReaderLockAccessor"))
    (31 (d "GetReaderLockAccessorEx"))
    (32 (d "GetWriterLockAccessorEx"))
    (40 "StubReplyZeroed")
    (50 (d "IsVrModeEnabled"))
    (51 (d "SetVrModeEnabled"))
    (52 (d "SetLcdBacklighOffEnabled"))
    (53 (d "BeginVrModeEx"))
    (54 (d "EndVrModeEx"))
    (55 (d "IsInControllerFirmwareUpdateSection"))
    (59 "StubReplyZeroed")
    (60 (d "GetDefaultDisplayResolution"))
    (61 (d "GetDefaultDisplayResolutionChangeEvent"))
    (62 (d "GetHdcpAuthenticationState"))
    (63 (d "GetHdcpAuthenticationStateChangeEvent"))
    (64 "StubReplyZeroed")
    (65 "StubReplyZeroed")
    (66 "SetCpuBoostMode")
    (67 "StubReplyZeroed")
    (68 (d "GetBuiltInDisplayType"))
    (80 (d "PerformSystemButtonPressingIfInFocus"))
    (90 "StubReplyZeroed")
    (91 "StubReplyZeroed")
    (100 (d "SetHandlingHomeButtonShortPressedEnabled"))
    (110 "StubReplyInterface")
    (120 (d "GetAppletLaunchedHistory"))
    (130 (d "EnableStartupLogoDisappearedMessage"))
    (200 (d "GetOperationModeSystemInfo"))
    (300 (d "GetSettingsPlatformRegion"))
    (310 "StubReplyZeroed")
    (320 "StubReplyZeroed")
    (400 "StubReplyZeroed")
    (401 "StubReplyZeroed")
    (500 "StubReplyZeroed")
    (501 "StubReplyZeroed")
    (502 "StubReplyZeroed")
    (503 "StubReplyZeroed")
    (600 "StubReplyZeroed")
    (610 (d "Unknown610"))
    (611 (d "Unknown611"))
    (650 "StubReplyZeroed")
    (651 "StubReplyZeroed")
    (900 (d "SetRequestExitToLibraryAppletAtExecuteNextProgramEnabled"))
    (910 "StubReplyZeroed")
    (1000 (d "BeginVrMode3d"))
    (1001 (d "EndVrMode3d"))
    (1002 (d "IsVrModeEnabled3d"))
    (1003 (d "GetVrLaboGoggleViewport"))
    (1004 (d "GetPanelPhysicalSizeForSpecificTitle"))
    (1005 (d "GetPanelResolutionForSpecificTitle"))
    (2000 "StubReplyZeroed")
    (2010 "StubReplyZeroed")))

(defconstructor "ICradleFirmwareUpdater"
  :namespace "Service::AM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ICradleFirmwareUpdater\"}" "m_context{system, \"ICradleFirmwareUpdater\"}" "m_cradle_device_info_event{m_context}")
  (register "nn::am::service::ICradleFirmwareUpdater"
    (0 (d "StartUpdate"))
    (1 (d "FinishUpdate"))
    (2 (d "GetCradleDeviceInfo"))
    (3 (d "GetCradleDeviceInfoChangeEvent"))))

(defconstructor "IDebugFunctions"
  :namespace "Service::AM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IDebugFunctions\"}")
  (register "nn::am::service::IDebugFunctions"))

(defconstructor "IDisplayController"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet_")
  :initializers ("ServiceFramework{system_, \"IDisplayController\"}" "applet(std::move(applet_))")
  (register "nn::am::service::IDisplayController"
    (0 "StubReplyZeroed")
    (1 "StubReplyZeroed")
    (2 "StubReplyZeroed")
    (3 "StubReplyZeroed")
    (4 "StubReplyZeroed")
    (5 (d "GetLastForegroundCaptureImageEx"))
    (6 "StubReplyZeroed")
    (7 (d "GetCallerAppletCaptureImageEx"))
    (8 (d "TakeScreenShotOfOwnLayer"))
    (9 "StubReplyZeroed")
    (10 "StubReplyEvent")
    (11 "StubReplyZeroed")
    (12 "StubReplyEvent")
    (13 "StubReplyZeroed")
    (14 "StubReplyEvent")
    (15 "StubReplyZeroed")
    (16 "StubReplyEvent")
    (17 "StubReplyEvent")
    (18 "StubReplyEvent")
    (19 "StubReplyZeroed")
    (20 (d "ClearCaptureBuffer"))
    (21 "StubReplyZeroed")
    (22 (d "AcquireLastApplicationCaptureSharedBuffer"))
    (23 (d "ReleaseLastApplicationCaptureSharedBuffer"))
    (24 (d "AcquireLastForegroundCaptureSharedBuffer"))
    (25 (d "ReleaseLastForegroundCaptureSharedBuffer"))
    (26 (d "AcquireCallerAppletCaptureSharedBuffer"))
    (27 (d "ReleaseCallerAppletCaptureSharedBuffer"))
    (28 "StubReplyZeroed")))

(defconstructor "IGlobalStateController"
  :namespace "Service::AM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IGlobalStateController\"}" "m_context{system_, \"IGlobalStateController\"}" "m_hdcp_authentication_failed_event{m_context}")
  (register "nn::am::service::IGlobalStateController"
    (3 (d "StartShutdownSequence"))
    (4 (d "StartRebootSequence"))
    (10 (d "LoadAndApplyIdlePolicySettings"))
    (14 (d "ShouldSleepOnBoot"))
    (15 (d "GetHdcpAuthenticationFailedEvent"))
    (30 (d "OpenCradleFirmwareUpdater"))))

(defconstructor "IHomeMenuFunctions"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"IHomeMenuFunctions\"}" "m_window_system{window_system}" "m_applet{std::move(applet)}" "m_context{system, \"IHomeMenuFunctions\"}")
  (register "nn::am::service::IHomeMenuFunctions"
    (10 (d "RequestToGetForeground"))
    (11 (d "LockForeground"))
    (12 (d "UnlockForeground"))
    (20 (d "PopFromGeneralChannel"))
    (21 (d "GetPopFromGeneralChannelEvent"))
    (40 (d "IsSleepEnabled"))
    (41 (d "IsRebootEnabled"))
    (110 (d "IsForceTerminateApplicationDisabledForDebug"))))

(defconstructor "ILibraryAppletAccessor"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<AppletDataBroker> broker" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"ILibraryAppletAccessor\"}" "m_broker{std::move(broker)}" "m_applet{std::move(applet)}")
  (register "nn::am::service::ILibraryAppletAccessor"
    (0 (d "GetAppletStateChangedEvent"))
    (1 (d "IsCompleted"))
    (10 (d "Start"))
    (20 (d "RequestExit"))
    (25 (d "Terminate"))
    (30 (d "GetResult"))
    (50 "StubReplyZeroed")
    (60 (d "PresetLibraryAppletGpuTimeSliceZero"))
    (70 "StubReplyZeroed")
    (80 "StubReplyZeroed")
    (81 "StubReplyInterface")
    (90 (d "Unknown90"))
    (100 (d "PushInData"))
    (101 (d "PopOutData"))
    (102 "StubReplyZeroed")
    (103 (d "PushInteractiveInData"))
    (104 (d "PopInteractiveOutData"))
    (105 (d "GetPopOutDataEvent"))
    (106 (d "GetPopInteractiveOutDataEvent"))
    (110 "StubReplyZeroed")
    (120 (d "GetLibraryAppletInfo"))
    (150 "StubReplyZeroed")
    (160 (d "GetIndirectLayerConsumerHandle"))
    (170 (d "Unknown170"))))

(defconstructor "ILibraryAppletCreator"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"ILibraryAppletCreator\"}" "m_window_system{window_system}" "m_applet{std::move(applet)}")
  (register "nn::am::service::ILibraryAppletCreator"
    (0 (d "CreateLibraryApplet"))
    (1 "StubReplyZeroed")
    (2 "StubReplyZeroed")
    (3 (d "CreateLibraryAppletEx"))
    (10 (d "CreateStorage"))
    (11 (d "CreateTransferMemoryStorage"))
    (12 (d "CreateHandleStorage"))))

(defconstructor "ILibraryAppletProxy"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "Kernel::KProcess* process" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"ILibraryAppletProxy\"}" "m_window_system{window_system}" "m_process{process}" "m_applet{std::move(applet)}")
  (register "nn::am::service::ILibraryAppletProxy"
    (0 (d "GetCommonStateGetter"))
    (1 (d "GetSelfController"))
    (2 (d "GetWindowController"))
    (3 (d "GetAudioController"))
    (4 (d "GetDisplayController"))
    (10 (d "GetProcessWindingController"))
    (11 (d "GetLibraryAppletCreator"))
    (20 (d "OpenLibraryAppletSelfAccessor"))
    (21 (d "GetAppletCommonFunctions"))
    (22 (d "GetHomeMenuFunctions"))
    (23 (d "GetGlobalStateController"))
    (1000 (d "GetDebugFunctions"))))

(defconstructor "ILibraryAppletSelfAccessor"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"ILibraryAppletSelfAccessor\"}" "m_applet{std::move(applet)}" "m_broker{m_applet->caller_applet_broker}")
  (register "nn::am::service::ILibraryAppletSelfAccessor"
    (0 (d "PopInData"))
    (1 (d "PushOutData"))
    (2 (d "PopInteractiveInData"))
    (3 (d "PushInteractiveOutData"))
    (5 (d "GetPopInDataEvent"))
    (6 (d "GetPopInteractiveInDataEvent"))
    (10 (d "ExitProcessAndReturn"))
    (11 (d "GetLibraryAppletInfo"))
    (12 (d "GetMainAppletIdentityInfo"))
    (13 (d "CanUseApplicationCore"))
    (14 (d "GetCallerAppletIdentityInfo"))
    (15 (d "GetMainAppletApplicationControlProperty"))
    (16 (d "GetMainAppletStorageId"))
    (17 (d "GetCallerAppletIdentityInfoStack"))
    (19 (d "GetDesirableKeyboardLayout"))
    (30 (d "UnpopInData"))
    (50 (d "ReportVisibleError"))
    (51 (d "ReportVisibleErrorWithErrorContext"))
    (60 (d "GetMainAppletApplicationDesiredLanguage"))
    (70 (d "GetCurrentApplicationId"))
    (110 (d "GetMainAppletAvailableUsers"))
    (150 (d "ShouldSetGpuTimeSliceManually"))
    (160 (d "GetLibraryAppletInfoEx"))))

(defconstructor "IOverlayAppletProxy"
  :namespace "Service::AM"
  :parameters ("Core::System &system_" "std::shared_ptr<Applet> applet" "Kernel::KProcess *process" "WindowSystem &window_system")
  :initializers ("ServiceFramework{system_, \"IOverlayAppletProxy\"}" "m_window_system{window_system}" "m_process{process}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IOverlayAppletProxy"
    (0 (d "GetCommonStateGetter"))
    (1 (d "GetSelfController"))
    (2 (d "GetWindowController"))
    (3 (d "GetAudioController"))
    (4 (d "GetDisplayController"))
    (10 (d "GetProcessWindingController"))
    (11 (d "GetLibraryAppletCreator"))
    (20 (d "GetOverlayFunctions"))
    (21 (d "GetAppletCommonFunctions"))
    (23 (d "GetGlobalStateController"))
    (1000 (d "GetDebugFunctions"))))

(defconstructor "IOverlayFunctions"
  :namespace "Service::AM"
  :parameters ("Core::System &system_" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"IOverlayFunctions\"}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IOverlayFunctions"
    (0 (d "BeginToWatchShortHomeButtonMessage"))
    (1 (d "EndToWatchShortHomeButtonMessage"))
    (2 (d "GetApplicationIdForLogo"))
    (4 (d "SetAutoSleepTimeAndDimmingTimeEnabled"))
    (20 (d "SetHandlingHomeButtonShortPressedEnabled"))
    (21 (d "SetHandlingTouchScreenInputEnabled"))
    (31 (d "IsHealthWarningRequired"))
    (70 (d "Unknown70"))))

(defconstructor "IProcessWindingController"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet")
  :initializers ("ServiceFramework{system_, \"IProcessWindingController\"}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IProcessWindingController"
    (0 (d "GetLaunchReason"))
    (11 (d "OpenCallingLibraryApplet"))
    (21 (d "PushContext"))
    (22 (d "PopContext"))
    (23 (d "CancelWindingReservation"))
    (30 (d "WindAndDoReserved"))
    (40 (d "ReserveToStartAndWaitAndUnwindThis"))
    (41 (d "ReserveToStartAndWait"))))

(defconstructor "IStorage"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<LibraryAppletStorage> impl")
  :initializers ("ServiceFramework{system_, \"IStorage\"}" "m_impl{std::move(impl)}")
  (register "nn::am::service::IStorage"
    (0 (d "Open"))
    (1 (d "OpenTransferStorage"))))

(defconstructor "IStorageAccessor"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<LibraryAppletStorage> impl")
  :initializers ("ServiceFramework{system_, \"IStorageAccessor\"}" "m_impl{std::move(impl)}")
  (register "nn::am::service::IStorageAccessor"
    (0 (d "GetSize"))
    (10 (d "Write"))
    (11 (d "Read"))))

(defconstructor "ITransferStorageAccessor"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<LibraryAppletStorage> impl")
  :initializers ("ServiceFramework{system_, \"ITransferStorageAccessor\"}" "m_impl{std::move(impl)}")
  (register "nn::am::service::ITransferStorageAccessor"
    (0 (d "GetSize"))
    (1 (d "GetHandle"))))

(defconstructor "ISystemAppletProxy"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "Kernel::KProcess* process" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"ISystemAppletProxy\"}" "m_window_system{window_system}" "m_process{process}" "m_applet{std::move(applet)}")
  (register "nn::am::service::ISystemAppletProxy"
    (0 (d "GetCommonStateGetter"))
    (1 (d "GetSelfController"))
    (2 (d "GetWindowController"))
    (3 (d "GetAudioController"))
    (4 (d "GetDisplayController"))
    (10 (d "GetProcessWindingController"))
    (11 (d "GetLibraryAppletCreator"))
    (20 (d "GetHomeMenuFunctions"))
    (21 (d "GetGlobalStateController"))
    (22 (d "GetApplicationCreator"))
    (23 (d "GetAppletCommonFunctions"))
    (1000 (d "GetDebugFunctions"))))

(defconstructor "IWindowController"
  :namespace "Service::AM"
  :parameters ("Core::System& system_" "std::shared_ptr<Applet> applet" "WindowSystem& window_system")
  :initializers ("ServiceFramework{system_, \"IWindowController\"}" "m_window_system{window_system}" "m_applet{std::move(applet)}")
  (register "nn::am::service::IWindowController"
    (0 "StubReplyInterface")
    (1 (d "GetAppletResourceUserId"))
    (2 (d "GetAppletResourceUserIdOfCallerApplet"))
    (10 (d "AcquireForegroundRights"))
    (11 (d "ReleaseForegroundRights"))
    (12 (d "RejectToChangeIntoBackground"))
    (20 (d "SetAppletWindowVisibility"))
    (21 (d "SetAppletGpuTimeSlice"))))
