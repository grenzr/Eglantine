;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "BPC"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc\"}")
  (register "nn::bpc::IBoardPowerControlManager"))

(defconstructor "BPC_R"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc:r\"}")
  (register "nn::bpc::IRtcManager"))

(defconstructor "BPC_C"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc:c\"}")
  (register "nn::bpc::IBoardPowerControlManager"))

(defconstructor "BPC_B"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc:b\"}")
  (register "nn::bpc::IPowerButtonManager"))

(defconstructor "BPC_W"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc:w\"}")
  (register "nn::bpc::IWakeupConfigManager"))

(defconstructor "BPC_AMS"
  :namespace "Service::BPC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bpc:ams\"}")
  (register "eglantine::bpc::BPC_AMS"))
