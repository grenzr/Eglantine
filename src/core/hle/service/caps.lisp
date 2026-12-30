;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IDecoderControlService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"grc:d\"}")
  (register "nn::grcsrv::IRemoteVideoTransfer"))

(defconstructor "IAlbumAccessorService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_" "std::shared_ptr<AlbumManager> album_manager")
  :initializers ("ServiceFramework{system_, \"caps:a\"}" "manager{album_manager}")
  (register "nn::capsrv::sf::IAlbumAccessorService"
    (1 (c "GetAlbumFileList"))
    (3 (c "DeleteAlbumFile"))
    (5 (c "IsAlbumMounted"))
    (18 (c "Unknown18"))
    (101 (c "GetAlbumFileListEx0"))
    (401 (c "GetAutoSavingStorage"))
    (1002 (c "LoadAlbumScreenShotImageEx1"))
    (1003 (c "LoadAlbumScreenShotThumbnailImageEx1"))
    (50011 (c "GetAlbumAccessResultForDebug"))))

(defconstructor "IAlbumControlService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_" "std::shared_ptr<AlbumManager> album_manager")
  :initializers ("ServiceFramework{system_, \"caps:c\"}" "manager{album_manager}")
  (register "nn::capsrv::sf::ICaptureControllerService"
    (33 (c "SetShimLibraryVersion"))))

(defconstructor "IScreenShotControlService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"caps:sc\"}")
  (register "nn::capsrv::sf::IScreenShotControlService"))

(defconstructor "IScreenShotService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_" "std::shared_ptr<AlbumManager> album_manager")
  :initializers ("ServiceFramework{system_, \"caps:ss\"}" "manager{album_manager}")
  (register "nn::capsrv::sf::IAlbumApplicationService"
    (203 (c "SaveScreenShotEx0"))
    (206 (c "SaveEditedScreenShotEx1"))))

(defconstructor "IScreenShotApplicationService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_" "std::shared_ptr<AlbumManager> album_manager")
  :initializers ("ServiceFramework{system_, \"caps:su\"}" "manager{album_manager}")
  (register "nn::capsrv::sf::IScreenShotApplicationService"
    (32 (c "SetShimLibraryVersion"))
    (201 "StubReplyZeroed")
    (203 (c "SaveScreenShotEx0"))
    (205 (c "SaveScreenShotEx1"))
    (210 "StubReplyZeroed")))

(defconstructor "IAlbumApplicationService"
  :namespace "Service::Capture"
  :parameters ("Core::System& system_" "std::shared_ptr<AlbumManager> album_manager")
  :initializers ("ServiceFramework{system_, \"caps:u\"}" "manager{album_manager}")
  (register "nn::capsrv::sf::IAlbumApplicationService"
    (32 (c "SetShimLibraryVersion"))
    (102 (c "GetAlbumFileList0AafeAruidDeprecated"))
    (103 "StubReplyZeroed")
    (104 "StubReplyZeroed")
    (105 "StubReplyZeroed")
    (110 "StubReplyZeroed")
    (120 "StubReplyZeroed")
    (130 "StubReplyZeroed")
    (140 "StubReplyZeroed")
    (141 "StubReplyZeroed")
    (142 (c "GetAlbumFileList3AaeAruid"))
    (143 "StubReplyZeroed")
    (144 "StubReplyZeroed")
    (145 "StubReplyZeroed")
    (146 "StubReplyZeroed")
    (147 "StubReplyZeroed")
    (148 "StubReplyZeroed")))
