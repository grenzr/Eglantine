;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ISslService"
  :namespace "Service::SSL"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ssl\"}" "cert_store{system}")
  (register "nn::ssl::sf::ISslService"
    (0 "CreateContext")
    (2 (d "GetCertificates"))
    (3 (d "GetCertificateBufSize"))
    (5 "SetInterfaceVersion")))

(defconstructor "ISslServiceForSystem"
  :namespace "Service::SSL"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ssl:s\"}" "cert_store{system}")
  (register "nn::ssl::sf::ISslServiceForSystem"
    (0 "CreateContext")
    (1 (d "GetContextCount"))
    (2 (d "GetCertificates"))
    (3 (d "GetCertificateBufSize"))
    (4 (d "DebugIoctl"))
    (5 (d "SetInterfaceVersion"))
    (6 (d "FlushSessionCache"))
    (7 (d "SetDebugOption"))
    (8 (d "GetDebugOption"))
    (9 (d "ClearTls12FallbackFlag"))
    (100 "CreateContext")
    (101 (d "SetThreadCoreMask"))
    (102 (d "GetThreadCoreMask"))
    (103 (d "VerifySignature"))))
