;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IBtm"
  :namespace "Service::BTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"btm\"}")
  (register "nn::btm::IBtm"))

(defconstructor "IBtmDebug"
  :namespace "Service::BTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"btm:dbg\"}")
  (register "nn::btm::IBtmDebug"))

(defconstructor "IBtmSystem"
  :namespace "Service::BTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"btm:sys\"}")
  (register "nn::btm::IBtmSystem"
    (0 (c "GetCore"))))

(defconstructor "IBtmUser"
  :namespace "Service::BTM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"btm:u\"}")
  (register "nn::btm::IBtmUser"
    (0 (c "GetCore"))))
