;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "PCV"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pcv\"}")
  (register "nn::pcv::detail::IPcvService"))

(defconstructor "PCV_ARB"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pcv:arb\"}")
  (register "nn::pcv::IArbitrationManager"))

(defconstructor "PCV_IMM"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"pcv:imm\"}")
  (register "nn::pcv::IImmediateManager"))

(defconstructor "IClkrstSession"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_" "DeviceCode device_code_")
  :initializers ("ServiceFramework{system_, \"IClkrstSession\"}" "device_code(device_code_)")
  (register "nn::clkrst::IClkrstSession"
    (7 "SetClockRate")
    (8 "GetClockRate")))

(defconstructor "CLKRST"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_" "const char* name")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::clkrst::IClkrstManager"
    (0 "OpenSession")))

(defconstructor "CLKRST_A"
  :namespace "Service::PCV"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"clkrst:a\"}")
  (register "nn::clkrst::IArbitrationManager"))
