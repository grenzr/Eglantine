;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "INetworkProfile"
  :namespace "Service::NIFM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"INetworkProfile\"}")
  (register "nn::nifm::detail::INetworkProfile"))

(defconstructor "IGeneralService"
  :namespace "Service::NIFM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IGeneralService\"}")
  (register "nn::nifm::detail::IGeneralService"
    (1 "GetClientId")
    (2 "CreateScanRequest")
    (4 "CreateRequest")
    (5 "GetCurrentNetworkProfile")
    (6 "EnumerateNetworkInterfaces")
    (7 "EnumerateNetworkProfiles")
    (8 "GetNetworkProfile")
    (9 "SetNetworkProfile")
    (10 "RemoveNetworkProfile")
    (11 "GetScanData")
    (12 "GetCurrentIpAddress")
    (14 "CreateTemporaryNetworkProfile")
    (15 "GetCurrentIpConfigInfo")
    (16 "SetWirelessCommunicationEnabled")
    (17 "IsWirelessCommunicationEnabled")
    (18 "GetInternetConnectionStatus")
    (19 "SetEthernetCommunicationEnabled")
    (20 "IsEthernetCommunicationEnabled")
    (21 "IsAnyInternetRequestAccepted")
    (22 "IsAnyForegroundRequestAccepted")
    (25 "GetSsidListVersion")
    (33 "ConfirmSystemAvailability")
    (34 "SetBackgroundRequestEnabled")
    (35 "GetScanDataV2")
    (36 "GetCurrentAccessPoint")
    (47 "GetScanDataV3")))

(defconstructor "NetworkInterface"
  :namespace "Service::NIFM"
  :parameters ("const char* name" "Core::System& system_")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::nifm::detail::IStaticService"
    (4 "CreateGeneralServiceOld")
    (5 "CreateGeneralService")))
