;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ARP_R"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_" "const ARPManager& manager_")
  :initializers ("ServiceFramework{system_, \"arp:r\"}" "manager{manager_}")
  (register "nn::arp::detail::IReader"
    (0 "GetApplicationLaunchProperty")
    (1 "GetApplicationLaunchPropertyWithApplicationId")
    (2 "GetApplicationControlProperty")
    (3 "GetApplicationControlPropertyWithApplicationId")))

(defconstructor "IRegistrar"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_" "IssuerFn&& issuer")
  :initializers ("ServiceFramework{system_, \"IRegistrar\"}" "issue_process_id{std::move(issuer)}")
  (register "nn::arp::detail::IRegistrar"
    (0 "Issue")
    (1 "SetApplicationLaunchProperty")
    (2 "SetApplicationControlProperty")))

(defconstructor "ARP_W"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_" "ARPManager& manager_")
  :initializers ("ServiceFramework{system_, \"arp:w\"}" "manager{manager_}")
  (register "nn::arp::detail::IWriter"
    (0 "AcquireRegistrar")
    (1 "UnregisterApplicationInstance")))

(defconstructor "BGTC_T"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bgtc:t\"}")
  (register "nn::bgtc::ITaskService"
    (100 "OpenTaskService")))

(defconstructor "ITaskService"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ITaskService\"}")
  (register "nn::bgtc::ITaskService"))

(defconstructor "BGTC_SC"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bgtc:sc\"}")
  (register "nn::bgtc::IStateControlService"))

(defconstructor "IContextRegistrar"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IContextRegistrar\"}")
  (register "nn::err::context::IContextRegistrar"
    (0 "Complete")))

(defconstructor "ECTX_W"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ectx:w\"}")
  (register "nn::err::context::IWriterForSystem"))

(defconstructor "ECTX_R"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ectx:r\"}")
  (register "nn::err::context::IReaderForSystem"))

(defconstructor "ECTX_AW"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ectx:aw\"}")
  (register "nn::err::context::IWriterForApplication"
    (0 "CreateContextRegistrar")))

(defconstructor "INotificationServicesForApplication"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"notif:a\"}")
  (register "nn::notification::server::INotificationServicesForApplication"
    (500 (d "RegisterAlarmSetting"))
    (510 (d "UpdateAlarmSetting"))
    (520 (d "ListAlarmSettings"))
    (530 (d "LoadApplicationParameter"))
    (540 (d "DeleteAlarmSetting"))
    (1000 (d "Initialize"))))

(defconstructor "INotificationServices"
  :namespace "Service::Glue"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"notif:s\"}")
  (register "nn::notification::server::INotificationServices"
    (500 (d "RegisterAlarmSetting"))
    (510 (d "UpdateAlarmSetting"))
    (520 (d "ListAlarmSettings"))
    (530 (d "LoadApplicationParameter"))
    (540 (d "DeleteAlarmSetting"))
    (1000 (d "Initialize"))
    (1040 (d "OpenNotificationSystemEventAccessor"))
    (1510 (d "GetNotificationPresentationSetting"))))
