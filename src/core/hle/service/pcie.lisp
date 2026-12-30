;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ISession"
  :namespace "Service::PCIe"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ISession\"}")
  (register "nn::pcie::detail::ISession"))

(defconstructor "PCIE"
  :namespace "Service::PCIe"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pcie\"}")
  (register "nn::pcie::detail::IManager"))

(defconstructor "PCIE_LOG"
  :namespace "Service::PCIe"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pcie:log\"}")
  (register "nn::pcie::detail::ILoggedStateManager"))
