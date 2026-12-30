;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "SM"
  :namespace "Service::SM"
  :parameters ("ServiceManager& service_manager_" "Core::System& system_")
  :initializers ("ServiceFramework{system_, \"sm:\", 64}" "service_manager{service_manager_}" "kernel{system_.Kernel()}")
  (register "nn::sm::detail::IUserInterface"
    (0 "Initialize")
    (1 "GetServiceCmif")
    (2 "RegisterServiceCmif")
    (3 "UnregisterService")
    (65100 "AtmosphereHasService"))
  (register-tipc "nn::sm::detail::IUserInterface"
    (0 "Initialize")
    (1 "GetServiceTipc")
    (2 "RegisterServiceTipc")
    (3 "UnregisterService")
    (65100 "AtmosphereHasService")))

(defconstructor "Controller"
  :namespace "Service::SM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IpcController\"}")
  (register "nn::sf::hipc::detail::IHipcManager"
    (0 "ConvertCurrentObjectToDomain")
    (2 "CloneCurrentObject")
    (3 "QueryPointerBufferSize")
    (4 "CloneCurrentObjectEx")
    (5 "SetPointerBufferSize")))
