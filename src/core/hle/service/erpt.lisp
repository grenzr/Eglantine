;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ErrorReportContext"
  :namespace "Service::ERPT"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"erpt:c\"}")
  (register "nn::erpt::sf::IContext"
    (0 (c "SubmitContext"))
    (1 (c "CreateReportV0"))
    (5 (d "UpdateAwakeTime"))
    (11 (c "CreateReportV1"))
    (12 (c "CreateReport"))))

(defconstructor "ErrorReportSession"
  :namespace "Service::ERPT"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"erpt:r\"}")
  (register "nn::erpt::sf::ISession"))
