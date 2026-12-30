;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "PSM"
  :namespace "Service::PTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"psm\"}")
  (register "nn::psm::IPsmServer"
    (0 "GetBatteryChargePercentage")
    (1 "GetChargerType")
    (7 "OpenSession")
    (12 "GetBatteryVoltageState")
    (15 "GetBatteryAgePercentage")
    (17 "GetBatteryChargeInfoFields")))

(defconstructor "PSM_MANU"
  :namespace "Service::PTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"psm:manu\"}")
  (register "nn::psm::IPsmManufactureServer"))

(defconstructor "POWCTL"
  :namespace "Service::PTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"powctl\"}")
  (register "nn::powctl::IPowctlManager"))

(defconstructor "ISession"
  :namespace "Service::PTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISession\"}")
  (register "nn::ts::server::ISession"
    (4 "GetTemperature")))

(defconstructor "TS"
  :namespace "Service::PTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ts\"}")
  (register "nn::ts::server::IMeasurementServer"
    (1 "GetTemperature")
    (3 "GetTemperatureMilliC")
    (4 "OpenSession")))
