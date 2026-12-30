;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "MNPP_APP"
  :namespace "Service::MNPP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"mnpp:app\"}")
  (register "nn::mnpp::detail::ipc::IServiceForApplication"
    (0 "Cmd0")
    (1 "Cmd1")))

(defconstructor "MNPP_SYS"
  :namespace "Service::MNPP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"mnpp:sys\"}")
  (register "nn::mnpp::detail::ipc::IServiceForSystem"))

(defconstructor "MNPP_WEB"
  :namespace "Service::MNPP"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"mnpp:web\"}")
  (register "nn::mnpp::detail::ipc::IServiceForWebBrowser"))
