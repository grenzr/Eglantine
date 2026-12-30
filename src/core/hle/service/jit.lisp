;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "JITU"
  :namespace "Service::JIT"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"jit:u\"}")
  (register "nn::jitsrv::IJitService"
    (0 (c "CreateJitEnvironment"))))
