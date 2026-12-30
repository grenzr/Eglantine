;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IClientProcessMonitor"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IClientProcessMonitor\"}")
  (register "nn::ldn::detail::IClientProcessMonitor"
    (0 (d "RegisterClient"))))

(defconstructor "IMonitorServiceCreator"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldn:m\"}")
  (register "nn::ldn::detail::IMonitorServiceCreator"
    (0 (c "CreateMonitorService"))))

(defconstructor "ISystemServiceCreator"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldn:s\"}")
  (register "nn::ldn::detail::ISystemServiceCreator"
    (0 (c "CreateSystemLocalCommunicationService"))
    (1 (c "CreateClientProcessMonitor"))))

(defconstructor "IUserServiceCreator"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldn:u\"}")
  (register "nn::ldn::detail::IUserServiceCreator"
    (0 (d "CreateUserLocalCommunicationService"))
    (1 (d "CreateClientProcessMonitor"))))

(defconstructor "ISfServiceCreator"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_" "bool is_system_" "const char* name_")
  :initializers ("ServiceFramework{system_, name_}" "is_system{is_system_}")
  (register "nn::lp2p::detail::ISfServiceCreator"
    (0 (c "CreateNetworkService"))
    (8 (c "CreateNetworkServiceMonitor"))))

(defconstructor "ISfMonitorServiceCreator"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"lp2p:m\"}")
  (register "nn::lp2p::monitor::detail::ISfMonitorServiceCreator"
    (0 (c "CreateMonitorService"))))

(defconstructor "IMonitorService"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IMonitorService\"}")
  (register "nn::ldn::detail::IMonitorService"
    (0 (c "GetStateForMonitor"))
    (100 (c "InitializeMonitor"))
    (101 (c "FinalizeMonitor"))))

(defconstructor "ISfMonitorService"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISfMonitorService\"}")
  (register "nn::lp2p::monitor::detail::ISfMonitorService"
    (0 (c "Initialize"))
    (288 (c "GetGroupInfo"))))

(defconstructor "ISfService"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISfService\"}")
  (register "nn::lp2p::detail::ISfService"))

(defconstructor "ISfServiceMonitor"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISfServiceMonitor\"}")
  (register "nn::lp2p::detail::ISfServiceMonitor"
    (0 (c "Initialize"))
    (288 (c "GetGroupInfo"))))

(defconstructor "ISystemLocalCommunicationService"
  :namespace "Service::LDN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISystemLocalCommunicationService\"}")
  (register "nn::ldn::detail::ISystemLocalCommunicationService"
    (403 (c "InitializeSystem2"))))
