;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IAccountProxyInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IAccountProxyInterface\"}")
  (register "nn::ns::detail::IAccountProxyInterface"))

(defconstructor "IApplicationVersionInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IApplicationVersionInterface\"}")
  (register "nn::ns::detail::IApplicationVersionInterface"))

(defconstructor "IAsyncResult"
  :namespace "Service::NS"
  :parameters ("Core::System& system_" "Service::Event* event_")
  :initializers ("ServiceFramework{system_, \"nn::ns::detail::IAsyncResult\"}" "event{event_}")
  (register "nn::nim::detail::IAsyncResult"
    (1 (d "Cancel"))))

(defconstructor "IContentManagementInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IContentManagementInterface\"}")
  (register "nn::ns::detail::IContentManagementInterface"
    (11 (d "CalculateApplicationOccupiedSize"))
    (43 (d "CheckSdCardMountStatus"))
    (47 (d "GetTotalSpaceSize"))
    (48 (d "GetFreeSpaceSize"))
    (71 (d "GetUnknown71"))))

(defconstructor "IDevelopInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ns:dev\"}")
  (register "eglantine::ns::IDevelopInterface"))

(defconstructor "IDocumentInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IDocumentInterface\"}")
  (register "nn::ns::detail::IDocumentInterface"
    (23 (d "ResolveApplicationContentPath"))
    (92 (d "GetRunningApplicationProgramId"))))

(defconstructor "IDownloadTaskInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IDownloadTaskInterface\"}")
  (register "nn::ns::detail::IDownloadTaskInterface"
    (707 (d "EnableAutoCommit"))
    (708 (d "DisableAutoCommit"))))

(defconstructor "IDynamicRightsInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"DynamicRightsInterface\"}")
  (register "nn::ns::detail::IDynamicRightsInterface"
    (5 (d "VerifyActivatedRightsOwners"))
    (13 (d "GetRunningApplicationStatus"))
    (18 (d "NotifyApplicationRightsCheckStart"))
    (26 (d "HasAccountRestrictedRightsInRunningApplications"))))

(defconstructor "IECommerceInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IECommerceInterface\"}")
  (register "nn::ns::detail::IECommerceInterface"))

(defconstructor "IFactoryResetInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IFactoryResetInterface\"}")
  (register "nn::ns::detail::IFactoryResetInterface"))

(defconstructor "INotifyService"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pdm:ntfy\"}")
  (register "nn::pdm::detail::INotifyService"))

(defconstructor "IVulnerabilityManagerInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ns:vm\"}")
  (register "nn::ns::detail::IVulnerabilityManagerInterface"
    (1200 (d "NeedsUpdateVulnerability"))
    (3100 (d "GetSafeSystemVersionCheckInfo"))
    (3102 (d "ResetSafeSystemVersionCheckInfo"))))

(defconstructor "IQueryService"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pdm:qry\"}" "play_time_manager{std::make_unique<PlayTime::PlayTimeManager>()}")
  (register "nn::pdm::detail::IQueryService"
    (5 (d "QueryPlayStatisticsByApplicationIdAndUserAccountId"))
    (17 (d "QueryLastPlayTime"))
    (18 (d "QueryApplicationPlayStatisticsForSystem"))
    (19 (d "QueryApplicationPlayStatisticsByUserAccountIdForSystem"))))

(defconstructor "IReadOnlyApplicationControlDataInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IReadOnlyApplicationControlDataInterface\"}")
  (register "nn::ns::detail::IReadOnlyApplicationControlDataInterface"
    (0 (d "GetApplicationControlData"))
    (1 (d "GetApplicationDesiredLanguage"))
    (2 (d "ConvertApplicationLanguageToLanguageCode"))
    (5 (d "GetApplicationControlData2"))
    (10 "ListApplicationIcon")
    (13 "ListApplicationTitle")
    (19 (d "GetApplicationControlData3"))
    (23 (d "GetApplicationControlData3"))))

(defconstructor "IReadOnlyApplicationRecordInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IReadOnlyApplicationRecordInterface\"}")
  (register "nn::ns::detail::IReadOnlyApplicationRecordInterface"
    (0 (d "HasApplicationRecord"))
    (2 (d "IsDataCorruptedResult"))
    (3 (d "ListApplicationRecord"))))

(defconstructor "IServiceGetterInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_" "const char* name")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::ns::detail::IServiceGetterInterface"
    (7988 (d "GetDynamicRightsInterface"))
    (7989 (d "GetReadOnlyApplicationControlDataInterface"))
    (7991 (d "GetReadOnlyApplicationRecordInterface"))
    (7992 (d "GetECommerceInterface"))
    (7993 (d "GetApplicationVersionInterface"))
    (7994 (d "GetFactoryResetInterface"))
    (7995 (d "GetAccountProxyInterface"))
    (7996 (d "GetApplicationManagerInterface"))
    (7997 (d "GetDownloadTaskInterface"))
    (7998 (d "GetContentManagementInterface"))
    (7999 (d "GetDocumentInterface"))))

(defconstructor "ISystemUpdateControl"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISystemUpdateControl\"}")
  (register "nn::ns::detail::ISystemUpdateControl"))

(defconstructor "ISystemUpdateInterface"
  :namespace "Service::NS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ns:su\"}" "service_context{system_, \"ns:su\"}" "update_notification_event{service_context}")
  (register "nn::ns::detail::ISystemUpdateInterface"
    (0 (d "GetBackgroundNetworkUpdateState"))
    (1 (d "OpenSystemUpdateControl"))
    (9 (d "GetSystemUpdateNotificationEventForContentDelivery"))))
