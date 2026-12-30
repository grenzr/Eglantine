;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IShopServiceAccessor"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IShopServiceAccessor\"}")
  (register "nn::nim::detail::IShopServiceAccessor"
    (0 "CreateAsyncInterface")))

(defconstructor "IShopServiceAccessServer"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IShopServiceAccessServer\"}")
  (register "nn::nim::detail::IShopServiceAccessServer"
    (0 "CreateAccessorInterface")))

(defconstructor "NIM"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nim\"}")
  (register "nn::nim::detail::INetworkInstallManager"))

(defconstructor "NIM_ECA"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nim:eca\"}")
  (register "nn::nim::detail::IShopServiceAccessServerInterface"
    (0 "CreateServerInterface")
    (4 "IsLargeResourceAvailable")
    (5 "CreateServerInterface2")))

(defconstructor "NIM_SHP"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nim:shp\"}")
  (register "nn::nim::detail::IShopServiceManager"))

(defconstructor "NTC"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ntc\"}")
  (register "nn::ntc::detail::service::IStaticService"
    (0 "OpenEnsureNetworkClockAvailabilityService")
    (100 "SuspendAutonomicTimeCorrection")
    (101 "ResumeAutonomicTimeCorrection")))

(defconstructor "NIM_ECAS"
  :namespace "Service::NIM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nim:ecas\"}")
  (register "nn::nim::detail::IShopServiceAccessSystemInterface"))
