;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ISession"
  :namespace "Service::APM"
  :parameters ("Core::System& system_" "Controller& controller_")
  :initializers ("ServiceFramework{system_, \"ISession\"}" "controller{controller_}")
  (register "nn::apm::ISession"
    (0 "SetPerformanceConfiguration")
    (1 "GetPerformanceConfiguration")
    (2 "SetCpuOverclockEnabled")))

(defconstructor "APM"
  :namespace "Service::APM"
  :parameters ("Core::System& system_" "std::shared_ptr<Module> apm_" "Controller& controller_" "const char* name")
  :initializers ("ServiceFramework{system_, name}" "apm(std::move(apm_))" "controller{controller_}")
  (register "nn::apm::IManager"
    (0 "OpenSession")
    (1 "GetPerformanceMode")
    (6 "IsCpuOverclockEnabled")))

(defconstructor "APM_Sys"
  :namespace "Service::APM"
  :parameters ("Core::System& system_" "Controller& controller_")
  :initializers ("ServiceFramework{system_, \"apm:sys\"}" "controller{controller_}")
  (register "nn::apm::ISystemManager"
    (1 "GetPerformanceEvent")
    (6 "SetCpuBoostMode")
    (7 "GetCurrentPerformanceConfiguration")))
