;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "MM_U"
  :namespace "Service::MM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"mm:u\"}")
  (register "nn::mmnv::IRequest"
    (0 "InitializeOld")
    (1 "FinalizeOld")
    (2 "SetAndWaitOld")
    (3 "GetOld")
    (4 "Initialize")
    (5 "Finalize")
    (6 "SetAndWait")
    (7 "Get")))
