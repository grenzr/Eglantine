;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IStaticService"
  :namespace "Service::Mii"
  :parameters ("Core::System& system_" "const char* name_" "std::shared_ptr<MiiManager> mii_manager" "bool is_system_")
  :initializers ("ServiceFramework{system_, name_}" "manager{mii_manager}" "is_system{is_system_}")
  (register "nn::mii::detail::IStaticService"
    (0 (d "GetDatabaseService"))))

(defconstructor "IImageDatabaseService"
  :namespace "Service::Mii"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"miiimg\"}")
  (register "nn::mii::detail::IImageDatabaseService"
    (0 (d "Initialize"))
    (11 (d "GetCount"))))
