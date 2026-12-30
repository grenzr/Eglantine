;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "DebugMonitor"
  :namespace "Service::LDR"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldr:dmnt\"}")
  (register "nn::ldr::detail::IDebugMonitorInterface"))

(defconstructor "ProcessManager"
  :namespace "Service::LDR"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldr:pm\"}")
  (register "nn::ldr::detail::IProcessManagerInterface"))

(defconstructor "Shell"
  :namespace "Service::LDR"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ldr:shel\"}")
  (register "nn::ldr::detail::IShellInterface"))
