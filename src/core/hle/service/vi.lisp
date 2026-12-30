;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IApplicationDisplayService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"IApplicationDisplayService\"}" "m_container{std::move(container)}" "m_context{system, \"IApplicationDisplayService\"}")
  (register "nn::visrv::sf::IApplicationDisplayService"
    (100 (c "GetRelayService"))
    (101 (c "GetSystemDisplayService"))
    (102 (c "GetManagerDisplayService"))
    (103 (c "GetIndirectDisplayTransactionService"))
    (1000 (c "ListDisplays"))
    (1010 (c "OpenDisplay"))
    (1011 (c "OpenDefaultDisplay"))
    (1020 (c "CloseDisplay"))
    (1101 (c "SetDisplayEnabled"))
    (1102 (c "GetDisplayResolution"))
    (2020 (c "OpenLayer"))
    (2021 (c "CloseLayer"))
    (2030 (c "CreateStrayLayer"))
    (2031 (c "DestroyStrayLayer"))
    (2101 (c "SetLayerScalingMode"))
    (2102 (c "ConvertScalingMode"))
    (2103 (c "Cmd2103"))
    (2450 (c "GetIndirectLayerImageMap"))
    (2460 (c "GetIndirectLayerImageRequiredMemoryInfo"))
    (5202 (c "GetDisplayVsyncEvent"))))

(defconstructor "IApplicationRootService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"vi:u\"}" "m_container{std::move(container)}")
  (register "nn::visrv::sf::IApplicationRootService"
    (0 (c "GetDisplayService"))))

(defconstructor "IManagerDisplayService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"IManagerDisplayService\"}" "m_container{std::move(container)}")
  (register "nn::visrv::sf::IManagerDisplayService"
    (2010 (c "CreateManagedLayer"))
    (2011 (c "DestroyManagedLayer"))
    (6000 (c "AddToLayerStack"))
    (6002 (c "SetLayerVisibility"))))

(defconstructor "IManagerRootService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"vi:m\"}" "m_container{std::move(container)}")
  (register "nn::visrv::sf::IManagerRootService"
    (2 (c "GetDisplayService"))))

(defconstructor "ISystemDisplayService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"ISystemDisplayService\"}" "m_container{std::move(container)}")
  (register "nn::visrv::sf::ISystemDisplayService"
    (2204 (c "GetLayerZ"))
    (2205 (c "SetLayerZ"))
    (2207 (c "SetLayerVisibility"))
    (3000 (c "ListDisplayModes"))
    (3200 (c "GetDisplayMode"))
    (8225 (c "GetSharedBufferMemoryHandleId"))
    (8250 (c "OpenSharedLayer"))
    (8252 (c "ConnectSharedLayer"))
    (8254 (c "AcquireSharedFrameBuffer"))
    (8255 (c "PresentSharedFrameBuffer"))
    (8256 (c "GetSharedFrameBufferAcquirableEvent"))
    (8258 (c "CancelSharedFrameBuffer"))))

(defconstructor "ISystemRootService"
  :namespace "Service::VI"
  :parameters ("Core::System& system_" "std::shared_ptr<Container> container")
  :initializers ("ServiceFramework{system_, \"vi:s\"}" "m_container{std::move(container)}")
  (register "nn::visrv::sf::ISystemRootService"
    (1 (c "GetDisplayService"))))
