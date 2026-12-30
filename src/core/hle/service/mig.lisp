;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "MIG_USR"
  :namespace "Service::Migration"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"mig:usr\"}")
  (register "nn::migration::user::IService"))
