;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IOperationModeManager"
  :namespace "Service::OMM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"omm\"}")
  (register "nn::omm::detail::IOperationModeManager"))

(defconstructor "IPolicyManagerSystem"
  :namespace "Service::OMM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"idle:sys\"}")
  (register "nn::idle::detail::IPolicyManagerSystem"))

(defconstructor "IPowerStateInterface"
  :namespace "Service::OMM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"spsm\"}")
  (register "nn::spsm::detail::IPowerStateInterface"))
