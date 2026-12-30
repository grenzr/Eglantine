;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ILogger"
  :namespace "Service::LM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ILogger\"}")
  (register "nn::lm::ILogger"
    (0 "Log")
    (1 "SetDestination")
    (2 "StubReplyZeroed")
    (3 "StubReplyZeroed")
    (11 "StubReplyInterface")))

(defconstructor "LM"
  :namespace "Service::LM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"lm\"}")
  (register "nn::lm::ILogService"
    (0 "OpenLogger")))

(defconstructor "LM_GET"
  :namespace "Service::LM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"lm:get\"}")
  (register "nn::lm::ILogGetter"))
