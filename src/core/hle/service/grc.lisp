;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "GRC"
  :namespace "Service::GRC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"grc:c\"}")
  (register "nn::grcsrv::IGrcService"))

(defconstructor "GRC_D"
  :namespace "Service::GRC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"grc:d\"}")
  (register "nn::grcsrv::IRemoteVideoTransfer"))
