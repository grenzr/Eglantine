;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IHOSBinderDriver"
  :namespace "Service::Nvnflinger"
  :parameters ("Core::System& system_" "std::shared_ptr<HosBinderDriverServer> server" "std::shared_ptr<SurfaceFlinger> surface_flinger")
  :initializers ("ServiceFramework{system_, \"IHOSBinderDriver\"}" "m_server(server)" "m_surface_flinger(surface_flinger)")
  (register "nns::hosbinder::IHOSBinderDriver"
    (0 (c "TransactParcel"))
    (1 (c "AdjustRefcount"))
    (2 (c "GetNativeHandle"))
    (3 (c "TransactParcelAuto"))))
