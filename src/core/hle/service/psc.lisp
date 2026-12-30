;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IReceiverService"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ovln:rcv\"}")
  (register "nn::ovln::IReceiverService"
    (0 (d "OpenReceiver"))))

(defconstructor "ISender"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISender\"}")
  (register "nn::ovln::ISender"
    (0 (d "Send"))))

(defconstructor "ISenderService"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ovln:snd\"}")
  (register "nn::ovln::ISenderService"
    (0 (d "OpenSender"))))

(defconstructor "IPmControl"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"psc:c\"}")
  (register "nn::psc::sf::IPmControl"))

(defconstructor "IPmModule"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IPmModule\"}")
  (register "nn::psc::sf::IPmModule"))

(defconstructor "IPmService"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"psc:m\"}")
  (register "nn::psc::sf::IPmService"
    (0 (d "GetPmModule"))))

(defconstructor "PSC_L"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"psc:l\"}")
  (register "nn::psc::sf::IPmStateLock"))

(defconstructor "INS_R"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ins:r\"}")
  (register "nn::ins::IReceiverManager"))

(defconstructor "INS_S"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ins:s\"}")
  (register "nn::ins::ISenderManager"))

(defconstructor "HSHL_SYS"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"hshl:sys\"}")
  (register "nn::hshl::IManager"))

(defconstructor "HSHL_SET"
  :namespace "Service::PSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"hshl:set\"}")
  (register "nn::hshl::ISetterManager"))

(defconstructor "IAlarmService"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "std::shared_ptr<TimeManager> manager")
  :initializers ("ServiceFramework{system_, \"time:al\"}" "m_alarms{manager->m_alarms}")
  (register "nn::timesrv::detail::service::IAlarmService"
    (0 "CreateWakeupAlarm")
    (1 "CreateBackgroundTaskAlarm")))

(defconstructor "ISteadyClockAlarm"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "Alarms& alarms" "AlarmType type")
  :initializers ("ServiceFramework{system_, \"ISteadyClockAlarm\"}" "m_ctx{system, \"Psc:ISteadyClockAlarm\"}" "m_alarms{alarms}" "m_alarm{system, m_ctx, type}")
  (register "nn::timesrv::detail::service::ISteadyClockAlarm"
    (0 "GetAlarmEvent")
    (1 "Enable")
    (2 "Disable")
    (3 "IsEnabled")))

(defconstructor "IPowerStateRequestHandler"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "PowerStateRequestManager& power_state_request_manager")
  :initializers ("ServiceFramework{system_, \"time:p\"}" "m_power_state_request_manager{power_state_request_manager}")
  (register "nn::timesrv::detail::service::IPowerStateRequestHandler"
    (0 (d "GetPowerStateRequestEventReadableHandle"))
    (1 (d "GetAndClearPowerStateRequest"))))

(defconstructor "StaticService"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "StaticServiceSetupInfo setup_info" "std::shared_ptr<TimeManager> time" "const char* name")
  :initializers ("ServiceFramework{system_, name}" "m_setup_info{setup_info}" "m_time{time}" "m_local_system_clock{m_time->m_standard_local_system_clock}" "m_user_system_clock{m_time->m_standard_user_system_clock}" "m_network_system_clock{m_time->m_standard_network_system_clock}" "m_time_zone{m_time->m_time_zone}" "m_ephemeral_network_clock{m_time->m_ephemeral_network_clock}" "m_shared_memory{ m_time->m_shared_memory}")
  (register "nn::timesrv::detail::service::IStaticService"
    (0 (d "GetStandardUserSystemClock"))
    (1 (d "GetStandardNetworkSystemClock"))
    (2 (d "GetStandardSteadyClock"))
    (3 (d "GetTimeZoneService"))
    (4 (d "GetStandardLocalSystemClock"))
    (5 (d "GetEphemeralNetworkSystemClock"))
    (20 (d "GetSharedMemoryNativeHandle"))
    (50 (d "SetStandardSteadyClockInternalOffset"))
    (51 (d "GetStandardSteadyClockRtcValue"))
    (100 (d "IsStandardUserSystemClockAutomaticCorrectionEnabled"))
    (101 (d "SetStandardUserSystemClockAutomaticCorrectionEnabled"))
    (102 (d "GetStandardUserSystemClockInitialYear"))
    (200 (d "IsStandardNetworkSystemClockAccuracySufficient"))
    (201 (d "GetStandardUserSystemClockAutomaticCorrectionUpdatedTime"))
    (300 (d "CalculateMonotonicSystemClockBaseTimePoint"))
    (400 (d "GetClockSnapshot"))
    (401 (d "GetClockSnapshotFromSystemClockContext"))
    (500 (d "CalculateStandardUserSystemClockDifferenceByUser"))
    (501 (d "CalculateSpanBetween"))))

(defconstructor "SteadyClock"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "std::shared_ptr<TimeManager> manager" "bool can_write_steady_clock" "bool can_write_uninitialized_clock")
  :initializers ("ServiceFramework{system_, \"ISteadyClock\"}" "m_clock_core{manager->m_standard_steady_clock}" "m_can_write_steady_clock{can_write_steady_clock}" "m_can_write_uninitialized_clock{can_write_uninitialized_clock}")
  (register "nn::timesrv::detail::service::ISteadyClock"
    (0 (d "GetCurrentTimePoint"))
    (2 (d "GetTestOffset"))
    (3 (d "SetTestOffset"))
    (100 (d "GetRtcValue"))
    (101 (d "IsRtcResetDetected"))
    (102 (d "GetSetupResultValue"))
    (200 (d "GetInternalOffset"))))

(defconstructor "SystemClock"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "SystemClockCore& clock_core" "bool can_write_clock" "bool can_write_uninitialized_clock")
  :initializers ("ServiceFramework{system_, \"ISystemClock\"}" "m_clock_core{clock_core}" "m_can_write_clock{can_write_clock}" "m_can_write_uninitialized_clock{can_write_uninitialized_clock}")
  (register "nn::timesrv::detail::service::ISystemClock"
    (0 (d "GetCurrentTime"))
    (1 (d "SetCurrentTime"))
    (2 (d "GetSystemClockContext"))
    (3 (d "SetSystemClockContext"))
    (4 (d "GetOperationEventReadableHandle"))))

(defconstructor "TimeZoneService"
  :namespace "Service::PSC::Time"
  :parameters ("Core::System& system_" "StandardSteadyClockCore& clock_core" "TimeZone& time_zone" "bool can_write_timezone_device_location")
  :initializers ("ServiceFramework{system_, \"ITimeZoneService\"}" "m_clock_core{clock_core}" "m_time_zone{time_zone}" "m_can_write_timezone_device_location{can_write_timezone_device_location}")
  (register "nn::timesrv::detail::service::ITimeZoneService"
    (0 (d "GetDeviceLocationName"))
    (1 (d "SetDeviceLocationName"))
    (2 (d "GetTotalLocationNameCount"))
    (3 (d "LoadLocationNameList"))
    (4 (d "LoadTimeZoneRule"))
    (5 (d "GetTimeZoneRuleVersion"))
    (6 (d "GetDeviceLocationNameAndUpdatedTime"))
    (7 (d "SetDeviceLocationNameWithTimeZoneRule"))
    (8 (d "ParseTimeZoneBinary"))
    (20 (d "GetDeviceLocationNameOperationEventReadableHandle"))
    (100 (d "ToCalendarTime"))
    (101 (d "ToCalendarTimeWithMyRule"))
    (201 (d "ToPosixTime"))
    (202 (d "ToPosixTimeWithMyRule"))))
