;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IServiceForApplication"
  :namespace "Service::Friend"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nd:app\"}")
  (register "nn::friends::detail::ipc::IDaemonSuspendSessionService"))

(defconstructor "IServiceForSystem"
  :namespace "Service::Friend"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nd:sys\"}")
  (register "nn::nd::detail::IServiceForSystem"))

(defconstructor "IChatSession"
  :namespace "Service::Friend"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nx2:chat:u::0\"}")
  (register "nn::chat::IUserShimScopedObject"
    (1 "StubReplyEvent")
    (2 "StubReplyEvent")
    (3 "StubReplyEvent")
    (4 "StubReplyEvent")
    (10 "StubReplyZeroed")
    (11 "StubReplyZeroed")
    (20 "StubReplyZeroed")
    (21 "StubReplyZeroed")
    (30 "StubReplyZeroed")
    (31 "StubReplyZeroed")
    (32 "StubReplyZeroed")
    (33 "StubReplyZeroed")
    (34 "StubReplyZeroed")
    (35 "StubReplyZeroed")
    (36 "StubReplyZeroed")
    (37 "StubReplyZeroed")))

(defconstructor "IUserLayoutCustomizationShimScopedObject"
  :namespace "Service::Friend"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nx2:chat:IUserLayoutCustomizationShimScopedObject\"}")
  (register "eglantine::friends::IUserLayoutCustomizationShimScopedObject"
    (0 "StubReplyZeroed")
    (1 "StubReplyEvent")
    (12 "StubReplyZeroed")))

(defconstructor "IChatService"
  :namespace "Service::Friend"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nx2:chat:u\"}")
  (register "nn::chat::IUserService"
    (0 "OpenSession")
    (1 "OpenSession")
    (2 "OpenUserLayoutCustomizationShimScopedObject")
    (3 "OpenStubObject")
    (4 "OpenStubObject")
    (11 "GetRoomInfo")
    (14 "StubReplyZeroed")
    (15 "StubReplyZeroed")
    (16 "StubReplyZeroed")
    (21 "StubReplyZeroed")
    (22 "StubReplyZeroed")
    (23 "StubReplyZeroed")
    (40 "StubReplyZeroed")
    (51 "StubReplyZeroed")
    (60 "StubReplyZeroed")
    (61 "StubReplyZeroed")))
