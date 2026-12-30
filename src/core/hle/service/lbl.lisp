;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "LBL"
  :namespace "Service::LBL"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"lbl\"}")
  (register "nn::lbl::detail::ILblController"
    (0 "SaveCurrentSetting")
    (1 "LoadCurrentSetting")
    (2 "SetCurrentBrightnessSetting")
    (3 "GetCurrentBrightnessSetting")
    (6 "SwitchBacklightOn")
    (7 "SwitchBacklightOff")
    (8 "GetBacklightSwitchStatus")
    (9 "EnableDimming")
    (10 "DisableDimming")
    (11 "IsDimmingEnabled")
    (12 "EnableAutoBrightnessControl")
    (13 "DisableAutoBrightnessControl")
    (14 "IsAutoBrightnessControlEnabled")
    (15 "SetAmbientLightSensorValue")
    (16 "GetAmbientLightSensorValue")
    (17 "SetBrightnessReflectionDelayLevel")
    (18 "GetBrightnessReflectionDelayLevel")
    (19 "SetCurrentBrightnessMapping")
    (20 "GetCurrentBrightnessMapping")
    (21 "SetCurrentAmbientLightSensorMapping")
    (22 "GetCurrentAmbientLightSensorMapping")
    (23 "IsAmbientLightSensorAvailable")
    (24 "SetCurrentBrightnessSettingForVrMode")
    (25 "GetCurrentBrightnessSettingForVrMode")
    (26 "EnableVrMode")
    (27 "DisableVrMode")
    (28 "IsVrModeEnabled")
    (29 "IsAutoBrightnessControlSupported")))
