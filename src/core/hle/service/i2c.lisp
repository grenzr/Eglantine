;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "I2CSession"
  :namespace "Service::I2C"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"I2CSession\"}")
  (register "nn::i2c::ISession"
    (10 (c "Send"))))

(defconstructor "I2C"
  :namespace "Service::I2C"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"i2c\"}")
  (register "nn::i2c::IManager"
    (0 (c "OpenSessionForDev"))
    (1 (c "OpenSession"))
    (2 (c "HasDevice"))
    (3 (c "HasDeviceForDev"))
    (4 (c "OpenSession2"))))
