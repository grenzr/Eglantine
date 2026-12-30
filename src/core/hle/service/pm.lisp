;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "BootMode"
  :namespace "Service::PM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pm:bm\"}")
  (register "nn::pm::detail::IBootModeInterface"
    (0 "GetBootMode")
    (1 "SetMaintenanceBoot")))

(defconstructor "DebugMonitor"
  :namespace "Service::PM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pm:dmnt\"}")
  (register "nn::pm::detail::IDebugMonitorInterface"
    (2 "GetProcessId")
    (4 "GetApplicationProcessId")
    (65000 "AtmosphereGetProcessInfo")))

(defconstructor "Info"
  :namespace "Service::PM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pm:info\"}")
  (register "nn::pm::detail::IInformationInterface"
    (0 "GetProgramId")
    (65000 "AtmosphereGetProcessId")))

(defconstructor "Shell"
  :namespace "Service::PM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pm:shell\"}")
  (register "nn::pm::detail::IShellInterface"
    (6 "GetApplicationProcessIdForShell")))
