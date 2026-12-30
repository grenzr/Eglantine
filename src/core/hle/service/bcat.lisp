;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IBcatService"
  :namespace "Service::BCAT"
  :parameters ("Core::System& system_" "BcatBackend& backend_" "u64 program_id_")
  :initializers ("ServiceFramework{system_, \"IBcatService\"}" "backend{backend_}" "program_id{program_id_}" "progress{{ ProgressServiceBackend{system_, \"Normal\"}, ProgressServiceBackend{system_, \"Directory\"}, }}")
  (register "nn::bcat::ipc::IBcatService"
    (10100 (d "RequestSyncDeliveryCache"))
    (10101 (d "RequestSyncDeliveryCacheWithDirectoryName"))
    (30100 (d "SetPassphrase"))
    (30300 (d "RegisterSystemApplicationDeliveryTasks"))
    (90201 (d "ClearDeliveryCacheStorage"))))

(defconstructor "IDeliveryCacheDirectoryService"
  :namespace "Service::BCAT"
  :parameters ("Core::System& system_" "FileSys::VirtualDir root_")
  :initializers ("ServiceFramework{system_, \"IDeliveryCacheDirectoryService\"}" "root(std::move(root_))")
  (register "nn::bcat::detail::ipc::IDeliveryCacheDirectoryService"
    (0 (d "Open"))
    (1 (d "Read"))
    (2 (d "GetCount"))))

(defconstructor "IDeliveryCacheFileService"
  :namespace "Service::BCAT"
  :parameters ("Core::System& system_" "FileSys::VirtualDir root_")
  :initializers ("ServiceFramework{system_, \"IDeliveryCacheFileService\"}" "root(std::move(root_))")
  (register "nn::bcat::detail::ipc::IDeliveryCacheFileService"
    (0 (d "Open"))
    (1 (d "Read"))
    (2 (d "GetSize"))
    (3 (d "GetDigest"))))

(defconstructor "IDeliveryCacheProgressService"
  :namespace "Service::BCAT"
  :parameters ("Core::System& system_" "Kernel::KReadableEvent& event_" "const DeliveryCacheProgressImpl& impl_")
  :initializers ("ServiceFramework{system_, \"IDeliveryCacheProgressService\"}" "event{event_}" "impl{impl_}")
  (register "nn::bcat::detail::ipc::IDeliveryCacheProgressService"
    (0 (d "GetEvent"))
    (1 (d "GetImpl"))))

(defconstructor "IDeliveryCacheStorageService"
  :namespace "Service::BCAT"
  :parameters ("Core::System& system_" "FileSys::VirtualDir root_")
  :initializers ("ServiceFramework{system_, \"IDeliveryCacheStorageService\"}" "root(std::move(root_))")
  (register "nn::bcat::detail::ipc::IDeliveryCacheStorageService"
    (0 (d "CreateFileService"))
    (1 (d "CreateDirectoryService"))
    (10 (d "EnumerateDeliveryCacheDirectory"))))

(defconstructor "INewsDataService"
  :namespace "Service::News"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"INewsDataService\"}")
  (register "eglantine::bcat::INewsDataService"
    (0 (d "Open"))
    (1 (d "OpenWithNewsRecordV1"))
    (2 (d "Read"))
    (3 (d "GetSize"))
    (1001 (d "OpenWithNewsRecord"))))

(defconstructor "INewsDatabaseService"
  :namespace "Service::News"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"INewsDatabaseService\"}")
  (register "eglantine::bcat::INewsDatabaseService"
    (0 (d "GetListV1"))
    (1 (d "Count"))
    (2 (d "CountWithKey"))
    (3 (d "UpdateIntegerValue"))
    (4 (d "UpdateIntegerValueWithAddition"))
    (5 (d "UpdateStringValue"))
    (1000 (d "GetList"))))

(defconstructor "INewsService"
  :namespace "Service::News"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"INewsService\"}")
  (register "nn::news::detail::ipc::INewsService"
    (10100 (d "PostLocalNews"))
    (20100 (d "SetPassphrase"))
    (30100 (d "GetSubscriptionStatus"))
    (30101 (d "GetTopicList"))
    (30110 (d "GetTopicList"))
    (30200 (d "IsSystemUpdateRequired"))
    (30201 (d "IsSystemUpdateRequired"))
    (30210 (d "IsSystemUpdateRequired"))
    (40101 (d "RequestAutoSubscription"))
    (40200 (d "ClearStorage"))
    (40201 (d "ClearSubscriptionStatusAll"))
    (90100 (d "GetNewsDatabaseDump"))))

(defconstructor "IServiceCreator"
  :namespace "Service::News"
  :parameters ("Core::System& system_" "u32 permissions_" "const char* name_")
  :initializers ("ServiceFramework{system_, name_}" "permissions{permissions_}")
  (register "eglantine::bcat::INewsServiceCreator"
    (0 (d "CreateNewsService"))
    (1 (d "CreateNewlyArrivedEventHolder"))
    (2 (d "CreateNewsDataService"))
    (3 (d "CreateNewsDatabaseService"))
    (4 (d "CreateOverwriteEventHolder"))))
