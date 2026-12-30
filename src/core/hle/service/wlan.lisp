;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(defconstructor "ILocalManager"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:lcl\"}")
  (register "nn::wlan::detail::ILocalManager"))

(defconstructor "ILocalGetFrame"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:lg\"}")
  (register "nn::wlan::detail::ILocalGetFrame"))

(defconstructor "ILocalGetActionFrame"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:lga\"}")
  (register "nn::wlan::detail::ILocalGetActionFrame"))

(defconstructor "ISocketGetFrame"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:sg\"}")
  (register "nn::wlan::detail::ISocketGetFrame"))

(defconstructor "ISocketManager"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:soc\"}")
  (register "nn::wlan::detail::ISocketManager"))

(defconstructor "IDetectManager"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:dtc\"}")
  (register "nn::wlan::detail::IDetectManager"))

(defconstructor "IPrivateServiceCreator"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:p\"}")
  (register "nn::wlan::detail::IPrivateServiceCreator"))

(defconstructor "ISfDriverServiceCreator"
  :namespace "Service::WLAN"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"wlan:nd\"}")
  (register "nn::anif::detail::ISfDriverServiceCreator"))
