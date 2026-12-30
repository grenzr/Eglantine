;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: 2021 yuzu Emulator Project
;; SPDX-FileCopyrightText: 2021 Skyline Team and Contributors
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "NVGEM_C"
  :namespace "Service::Nvidia"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nvgem:c\"}")
  (register "nv::gemcontrol::INvGemControl"))

(defconstructor "NVGEM_CD"
  :namespace "Service::Nvidia"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nvgem:cd\"}")
  (register "nv::gemcoredump::INvGemCoreDump"))

(defconstructor "NVDBG_D"
  :namespace "Service::Nvidia"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nvdbg:d\"}")
  (register "nns::nvdrv::INvDrvDebugSvcServices"))

(defconstructor "NVDRV"
  :namespace "Service::Nvidia"
  :parameters ("Core::System& system_" "std::shared_ptr<Module> nvdrv_" "const char* name")
  :initializers ("ServiceFramework{system_, name}" "nvdrv{std::move(nvdrv_)}")
  (register "nns::nvdrv::INvDrvServices"
    (0 "Open")
    (1 "Ioctl1")
    (2 "Close")
    (3 "Initialize")
    (4 "QueryEvent")
    (6 "GetStatus")
    (8 "SetAruid")
    (9 "DumpGraphicsMemoryInfo")
    (11 "Ioctl2")
    (12 "Ioctl3")
    (13 "SetGraphicsFirmwareMemoryMarginEnabled")))

(defconstructor "NVMEMP"
  :namespace "Service::Nvidia"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nvmemp\"}")
  (register "eglantine::nvdrv::NVMEMP"
    (0 "Open")
    (1 "GetAruid")))
