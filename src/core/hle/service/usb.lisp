;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IDsInterface"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IDsInterface\"}")
  (register "nn::usb::ds::IDsInterface"))

(defconstructor "IDsRootSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:ds\"}")
  (register "nn::usb::ds::IDsRootSession"))

(defconstructor "IClientEpSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IClientEpSession\"}")
  (register "nn::usb::hs::IClientEpSession"))

(defconstructor "IClientIfSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IClientIfSession\"}")
  (register "nn::usb::hs::IClientIfSession"))

(defconstructor "IClientRootSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:hs\"}")
  (register "nn::usb::hs::IClientRootSession"))

(defconstructor "IPdSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IPdSession\"}")
  (register "nn::usb::pd::detail::IPdSession"))

(defconstructor "IPdManager"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:pd\"}")
  (register "nn::usb::pd::detail::IPdManager"
    (0 "OpenSession")))

(defconstructor "IPdCradleSession"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IPdCradleSession\"}")
  (register "nn::usb::pd::detail::IPdCradleSession"))

(defconstructor "IPdCradleManager"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:pd:c\"}")
  (register "nn::usb::pd::detail::IPdCradleManager"
    (0 "OpenCradleSession")))

(defconstructor "IPmMainService"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:pm\"}")
  (register "nn::usb::pm::IPmService"))

(defconstructor "IPdManufactureManager"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:pd:m\"}")
  (register "nn::usb::pd::detail::IPdManufactureManager"))

(defconstructor "IQdbManager"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:qdb\"}")
  (register "nn::usb::qdb::IQdbManager"))

(defconstructor "IPmObserverService"
  :namespace "Service::USB"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"usb:obsv\"}")
  (register "nn::usb::pm::IPmObserverService"))
