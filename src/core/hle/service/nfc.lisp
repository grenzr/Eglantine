;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "ISystem"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("NfcInterface{system_, \"NFC::ISystem\", BackendType::Nfc}")
  (register "nn::nfc::detail::ISystem"
    (0 "NfcInterface::Initialize")
    (1 "NfcInterface::Finalize")
    (2 "NfcInterface::GetState")
    (3 "NfcInterface::IsNfcEnabled")
    (100 "NfcInterface::SetNfcEnabled")
    (400 "NfcInterface::Initialize")
    (401 "NfcInterface::Finalize")
    (402 "NfcInterface::GetState")
    (403 "NfcInterface::IsNfcEnabled")
    (404 "NfcInterface::ListDevices")
    (405 "NfcInterface::GetDeviceState")
    (406 "NfcInterface::GetNpadId")
    (407 "NfcInterface::AttachAvailabilityChangeEvent")
    (408 "NfcInterface::StartDetection")
    (409 "NfcInterface::StopDetection")
    (410 "NfcInterface::GetTagInfo")
    (411 "NfcInterface::AttachActivateEvent")
    (412 "NfcInterface::AttachDeactivateEvent")
    (500 "NfcInterface::SetNfcEnabled")
    (1000 "NfcInterface::ReadMifare")
    (1001 "NfcInterface::WriteMifare")
    (1300 "NfcInterface::SendCommandByPassThrough")))

(defconstructor "MFIUser"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("MFInterface{system_, \"NFC::MFInterface\", BackendType::Mifare}")
  (register "nn::nfc::mifare::detail::IUser" :table-class "MFIUser"
    (0 "Initialize")
    (1 "Finalize")
    (2 "ListDevices")
    (3 "StartDetection")
    (4 "StopDetection")
    (5 "ReadMifare")
    (6 "WriteMifare")
    (7 "GetTagInfo")
    (8 "AttachActivateEvent")
    (9 "AttachDeactivateEvent")
    (10 "GetState")
    (11 "GetDeviceState")
    (12 "GetNpadId")
    (13 "AttachAvailabilityChangeEvent")))

(defconstructor "IAm"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"NFC::IAm\"}")
  (register "nn::nfc::am::detail::IAm"))

(defconstructor "NFC_AM"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfc:am\"}")
  (register "nn::nfc::am::detail::IAmManager"
    (0 "CreateAmNfcInterface")))

(defconstructor "NFC_MF_U"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfc:mf:u\"}")
  (register "nn::nfc::mifare::detail::IUserManager"
    (0 "CreateUserNfcInterface")))

(defconstructor "NFC_U"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfc:user\"}")
  (register "nn::nfc::detail::IUserManager"
    (0 "CreateUserNfcInterface")))

(defconstructor "NFC_SYS"
  :namespace "Service::NFC"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"nfc:sys\"}")
  (register "nn::nfc::detail::ISystemManager"
    (0 "CreateSystemNfcInterface")))
