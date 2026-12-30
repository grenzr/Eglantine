;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IRequest"
  :namespace "Service::FGM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IRequest\"}")
  (register "nn::fgm::sf::IRequest"))

(defconstructor "FGM"
  :namespace "Service::FGM"
  :parameters ("Core::System& system_" "const char* name")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::fgm::sf::ISession"
    (0 "Initialize")))

(defconstructor "FGM_DBG"
  :namespace "Service::FGM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"fgm:dbg\"}")
  (register "nn::fgm::sf::IDebugger"))
