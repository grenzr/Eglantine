;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "HTC_TENV"
  :namespace "Service::TMA"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"htc:tenv\"}")
  (register "nn::htc::tenv::IServiceManager"))
