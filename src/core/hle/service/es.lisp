;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "NDRM_LU"
  :namespace "Service::ES"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ndrm:lu\"}")
  (register "nn::ndrm::low::detail::INdrmLowUserInterface"))

(defconstructor "NDRM_LA"
  :namespace "Service::ES"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ndrm:la\"}")
  (register "nn::ndrm::low::detail::INdrmLowAdminInterface"))
