;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "INpnsSystem"
  :namespace "Service::NPNS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"npns:s\"}" "service_context{system, \"npns:s\"}" "get_receive_event{service_context}" "get_request_change_state_cancel_event{service_context}")
  (register "nn::npns::INpnsSystem"
    (2 (c "ListenTo"))
    (5 (c "GetReceiveEvent"))
    (8 (c "ListenToByName"))
    (103 (c "GetState"))
    (106 (c "GetLastNotifiedTime"))
    (161 (c "GetRequestChangeStateCancelEvent"))))

(defconstructor "INpnsUser"
  :namespace "Service::NPNS"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"npns:u\"}" "service_context{system, \"npns:u\"}" "get_receive_event{service_context}")
  (register "nn::npns::INpnsUser"
    (5 (c "GetReceiveEvent"))
    (8 (c "ListenToByName"))))
