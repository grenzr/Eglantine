;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IUserManager"
  :namespace "Service::NFP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfp:user\"}")
  (register "nn::nfp::detail::IUserManager"
    (0 "CreateUserInterface")))

(defconstructor "ISystemManager"
  :namespace "Service::NFP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfp:sys\"}")
  (register "nn::nfp::detail::ISystemManager"
    (0 "CreateSystemInterface")))

(defconstructor "IDebugManager"
  :namespace "Service::NFP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfp:dbg\"}")
  (register "nn::nfp::detail::IDebugManager"
    (0 "CreateDebugInterface")))
