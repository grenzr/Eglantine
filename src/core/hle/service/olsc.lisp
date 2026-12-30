;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IDaemonController"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IDaemonController\"}")
  (register "nn::olsc::srv::IDaemonController"
    (0 (d "GetApplicationAutoTransferSetting"))
    (1 (d "SetApplicationAutoTransferSetting"))
    (2 (d "GetGlobalAutoUploadSetting"))
    (3 (d "SetGlobalAutoUploadSetting"))
    (4 (d "RunTransferTaskAutonomyRegistration"))
    (5 (d "GetGlobalAutoDownloadSetting"))
    (6 (d "SetGlobalAutoDownloadSetting"))
    (11 (d "StopAutonomyTaskExecution"))
    (12 (d "GetAutonomyTaskStatus"))))

(defconstructor "ISProfileBgAgentForSystemProcess"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"spbg:sp\"}")
  (register "nn::sprofile::srv::ISProfileBgAgentForSystemProcess"))

(defconstructor "IOlscServiceForApplication"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"olsc:u\"}")
  (register "nn::olsc::srv::IOlscServiceForApplication"
    (0 (d "Initialize"))
    (13 (d "GetSaveDataBackupSetting"))
    (14 (d "SetSaveDataBackupSettingEnabled"))))

(defconstructor "IOlscServiceForSystemService"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"olsc:s\"}")
  (register "nn::olsc::srv::IOlscServiceForSystemService"
    (0 (d "GetTransferTaskListController"))
    (1 (d "GetRemoteStorageController"))
    (2 (d "GetDaemonController"))
    (105 (d "GetTransferTaskErrorInfo"))
    (200 (d "GetDataTransferPolicy"))
    (10000 (d "GetOlscServiceForSystemService"))))

(defconstructor "IRemoteStorageController"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IRemoteStorageController\"}")
  (register "nn::olsc::srv::IRemoteStorageController"
    (14 (d "GetDataNewnessByApplicationId"))
    (18 (d "GetDataInfo"))
    (22 (d "GetSecondarySave"))
    (27 (d "GetDataInfo"))))

(defconstructor "ITransferTaskListController"
  :namespace "Service::OLSC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ITransferTaskListController\"}")
  (register "nn::olsc::srv::ITransferTaskListController"
    (5 (d "GetTransferTaskEndEventNativeHandleHolder"))
    (8 (d "StopNextTransferTaskExecution"))
    (9 (d "GetTransferTaskStartEventNativeHandleHolder"))
    (16 (d "GetTransferTaskCount"))
    (21 (d "GetTransferTaskProgress"))
    (24 (d "GetCurrentTransferTaskInfo"))
    (25 (d "FindTransferTaskInfo"))))
