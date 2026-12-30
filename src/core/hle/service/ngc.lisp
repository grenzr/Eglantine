;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IService"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ngct:u\"}")
  (register "nn::ngct::detail::IService"
    (0 "Match")
    (1 "Filter")))

(defconstructor "NgcServiceImpl"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"ngc:u\")")
  (register "nn::ngc::detail::IService"
    (0 "GetContentVersion")
    (1 "Check")
    (2 "Mask")
    (3 "Reload")
    (4 "Check")
    (5 "Mask")))

(defconstructor "IServiceWithManagementApi"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"ngct:s\")")
  (register "nn::ngc::t::detail::IServiceWithManagementApi"))

(defconstructor "IUserShimScopedObject"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"IUserShimScopedObject\")")
  (register "nn::streamplay::IUserShimScopedObject"
    (452 (d "OpenSaveData"))
    (454 (d "ReadSaveSlot"))
    (455 (d "WriteSaveSlot"))))

(defconstructor "IUserService"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"stpl:u\")")
  (register "nn::streamplay::IUserService"
    (0 (d "Cmd0"))))

(defconstructor "ISystemShimScopedObject"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"ISystemShimScopedObject\")")
  (register "eglantine::ngc::ISystemShimScopedObject"
    (108 (d "Cmd108"))
    (208 (d "Cmd208"))))

(defconstructor "ISystemService"
  :namespace "Service::NGC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework(system_, \"stpl:sys\")")
  (register "eglantine::ngc::ISystemService"
    (0 (d "Cmd0"))))
