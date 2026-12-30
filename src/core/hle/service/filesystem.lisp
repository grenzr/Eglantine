;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IDirectory"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_" "FileSys::VirtualDir directory_" "FileSys::OpenDirectoryMode mode")
  :initializers ("ServiceFramework{system_, \"IDirectory\"}" "backend(std::make_unique<FileSys::Fsa::IDirectory>(directory_, mode))")
  (register "nn::fssrv::sf::IDirectory"
    (0 (d "Read"))
    (1 (d "GetEntryCount"))))

(defconstructor "IFile"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_" "FileSys::VirtualFile file_")
  :initializers ("ServiceFramework{system_, \"IFile\"}" "backend{std::make_unique<FileSys::Fsa::IFile>(file_)}")
  (register "nn::fssrv::sf::IFile"
    (0 (d "Read"))
    (1 (d "Write"))
    (2 (d "Flush"))
    (3 (d "SetSize"))
    (4 (d "GetSize"))))

(defconstructor "IFileSystem"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_" "FileSys::VirtualDir dir_" "SizeGetter size_getter_")
  :initializers ("ServiceFramework{system_, \"IFileSystem\"}" "backend{std::make_unique<FileSys::Fsa::IFileSystem>( dir_)}" "size_getter{std::move(size_getter_)}")
  (register "nn::fssrv::sf::IFileSystem"
    (0 (d "CreateFile"))
    (1 (d "DeleteFile"))
    (2 (d "CreateDirectory"))
    (3 (d "DeleteDirectory"))
    (4 (d "DeleteDirectoryRecursively"))
    (5 (d "RenameFile"))
    (6 (d "RenameDirectory"))
    (7 (d "GetEntryType"))
    (8 (d "OpenFile"))
    (9 (d "OpenDirectory"))
    (10 (d "Commit"))
    (11 (d "GetFreeSpaceSize"))
    (12 (d "GetTotalSpaceSize"))
    (13 (d "CleanDirectoryRecursively"))
    (14 (d "GetFileTimeStampRaw"))
    (16 (d "GetFileSystemAttribute"))))

(defconstructor "IMultiCommitManager"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"IMultiCommitManager\"}")
  (register "nn::fssrv::sf::IMultiCommitManager"
    (1 (d "Add"))
    (2 (d "Commit"))))

(defconstructor "IStorage"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_" "FileSys::VirtualFile backend_")
  :initializers ("ServiceFramework{system_, \"IStorage\"}" "backend(std::move(backend_))" "concurrent_reads{backend && backend->SupportsConcurrentReads()}")
  (register "nn::fssrv::sf::IStorage"
    (0 (d "Read"))
    (4 (d "GetSize"))))

(defconstructor "FSP_LDR"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"fsp:ldr\"}")
  (register "nn::fssrv::sf::IFileSystemProxyForLoader"))

(defconstructor "FSP_PR"
  :namespace "Service::FileSystem"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"fsp:pr\"}")
  (register "nn::fssrv::sf::IProgramRegistry"))
