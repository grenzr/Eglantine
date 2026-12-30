;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IParentalControlService"
  :namespace "Service::PCTL"
  :parameters ("Core::System& system_" "Capability capability_" "u64 program_id_")
  :initializers ("ServiceFramework{system_, \"IParentalControlService\"}" "capability{capability_}" "program_id{program_id_}" "service_context{system_, \"IParentalControlService\"}" "synchronization_event{service_context}" "unlinked_event{service_context}" "request_suspension_event{service_context}")
  (register "nn::pctl::detail::ipc::IParentalControlService"
    (1 (d "Initialize"))
    (1001 (d "CheckFreeCommunicationPermission"))
    (1002 (d "ConfirmLaunchApplicationPermission"))
    (1003 (d "ConfirmResumeApplicationPermission"))
    (1004 (d "ConfirmSnsPostPermission"))
    (1005 (d "ConfirmSystemSettingsPermission"))
    (1006 (d "IsRestrictionTemporaryUnlocked"))
    (1010 (d "IsRestrictedSystemSettingsEntered"))
    (1013 (d "ConfirmStereoVisionPermission"))
    (1017 (d "EndFreeCommunication"))
    (1018 (d "IsFreeCommunicationAvailable"))
    (1019 (d "ConfirmLaunchApplicationPermission"))
    (1031 (d "IsRestrictionEnabled"))
    (1032 (d "GetSafetyLevel"))
    (1035 (d "GetCurrentSettings"))
    (1039 (d "GetFreeCommunicationApplicationListCount"))
    (1061 (d "ConfirmStereoVisionRestrictionConfigurable"))
    (1062 (d "GetStereoVisionRestriction"))
    (1063 (d "SetStereoVisionRestriction"))
    (1064 (d "ResetConfirmedStereoVisionPermission"))
    (1065 (d "IsStereoVisionPermitted"))
    (1206 (d "GetPinCodeLength"))
    (1403 (d "IsPairingActive"))
    (1432 (d "GetSynchronizationEvent"))
    (1451 (d "StartPlayTimer"))
    (1452 (d "StopPlayTimer"))
    (1453 (d "IsPlayTimerEnabled"))
    (1454 (d "GetPlayTimerRemainingTime"))
    (1455 (d "IsRestrictedByPlayTimer"))
    (1456 (d "GetPlayTimerSettingsOld"))
    (1457 (d "GetPlayTimerEventToRequestSuspension"))
    (1458 (d "IsPlayTimerAlarmDisabled"))
    (1459 (d "GetPlayTimerRemainingTimeDisplayInfo"))
    (1460 (d "Unknown1460"))
    (1473 (d "GetUnlinkedEvent"))
    (145601 (d "GetPlayTimerSettings"))
    (195101 (d "SetPlayTimerSettings"))))

(defconstructor "IParentalControlServiceFactory"
  :namespace "Service::PCTL"
  :parameters ("Core::System& system_" "const char* name_" "Capability capability_")
  :initializers ("ServiceFramework{system_, name_}" "capability{capability_}")
  (register "nn::pctl::detail::ipc::IParentalControlServiceFactory"
    (0 (d "CreateService"))
    (1 (d "CreateServiceWithoutInitialize"))))
