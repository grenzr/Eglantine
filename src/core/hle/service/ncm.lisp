;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ILocationResolver"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_" "FileSys::StorageId id")
  :initializers ("ServiceFramework{system_, \"ILocationResolver\"}" "storage{id}")
  (register "nn::lr::ILocationResolver"))

(defconstructor "IRegisteredLocationResolver"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IRegisteredLocationResolver\"}")
  (register "nn::lr::IRegisteredLocationResolver"))

(defconstructor "IAddOnContentLocationResolver"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IAddOnContentLocationResolver\"}")
  (register "nn::lr::IAddOnContentLocationResolver"))

(defconstructor "IContentStorage"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_" "FileSys::StorageId id")
  :initializers ("ServiceFramework{system_, \"IContentStorage\"}" "storage{id}")
  (register "nn::ncm::IContentStorage"
    (0 "GeneratePlaceHolderId")
    (1 "CreatePlaceHolder")
    (2 "DeletePlaceHolder")
    (4 "WritePlaceHolder")
    (5 "Register")
    (6 "Delete")))

(defconstructor "IContentMetaDatabase"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_" "FileSys::StorageId id")
  :initializers ("ServiceFramework{system_, \"IContentMetaDatabase\"}" "storage{id}")
  (register "nn::ncm::IContentMetaDatabase"
    (0 "Set")
    (2 "Remove")
    (8 "Has")
    (15 "Commit")))

(defconstructor "LR"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"lr\"}")
  (register "nn::lr::ILocationResolverManager"))

(defconstructor "NCM"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ncm\"}")
  (register "nn::ncm::IContentManager"
    (4 "OpenContentStorage")
    (5 "OpenContentMetaDatabase")))

(defconstructor "NCM_V"
  :namespace "Service::NCM"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ncm:v\"}")
  (register "nn::ncm::ISystemVersionManager"))
