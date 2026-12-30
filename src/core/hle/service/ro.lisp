;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "RoInterface"
  :namespace "Service::RO::"
  :parameters ("Core::System& system_" "const char* name_" "std::shared_ptr<RoContext> ro" "NrrKind nrr_kind")
  :initializers ("ServiceFramework{system_, name_}" "m_ro(ro)" "m_context_id(InvalidContextId)" "m_nrr_kind(nrr_kind)")
  (register "nn::ro::detail::IRoInterface"
    (0 (c "MapManualLoadModuleMemory"))
    (1 (c "UnmapManualLoadModuleMemory"))
    (2 (c "RegisterModuleInfo"))
    (3 (c "UnregisterModuleInfo"))
    (4 (c "RegisterProcessHandle"))
    (10 (c "RegisterProcessModuleInfo"))))

(defconstructor "IDebugMonitorInterface"
  :namespace "Service::RO"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ro:dmnt\"}")
  (register "nn::ro::detail::IDebugMonitorInterface"))
