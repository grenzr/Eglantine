;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IFactorySettingsServer"
  :namespace "Service::Set"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"set:cal\"}")
  (register "nn::settings::IFactorySettingsServer"))

(defconstructor "IFirmwareDebugSettingsServer"
  :namespace "Service::Set"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"set:fd\"}")
  (register "nn::settings::IFirmwareDebugSettingsServer"))

(defconstructor "ISettingsServer"
  :namespace "Service::Set"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"set\"}")
  (register "nn::settings::ISettingsServer"
    (0 (c "GetLanguageCode"))
    (1 (c "GetAvailableLanguageCodes"))
    (2 (c "MakeLanguageCode"))
    (3 (c "GetAvailableLanguageCodeCount"))
    (4 (c "GetRegionCode"))
    (5 (c "GetAvailableLanguageCodes2"))
    (6 (c "GetAvailableLanguageCodeCount2"))
    (7 (c "GetKeyCodeMap"))
    (8 (c "GetQuestFlag"))
    (9 (c "GetKeyCodeMap2"))
    (10 "StubReplyZeroed")
    (11 (c "GetDeviceNickName"))
    (12 (c "GetKeyCodeMapByPort"))
    (13 "StubReplyZeroed")
    (14 "StubReplyZeroed")
    (15 "StubReplyZeroed")
    (16 "StubReplyZeroed")
    (17 "StubReplyZeroed")))
