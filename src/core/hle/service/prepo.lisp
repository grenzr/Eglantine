;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "PlayReport"
  :namespace "Service::PlayReport"
  :parameters ("const char* name" "Core::System& system_")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::prepo::detail::ipc::IPrepoService"
    (10100 "SaveReport<Core::Reporter::PlayReportType::Old>")
    (10101 "SaveReportWithUser<Core::Reporter::PlayReportType::Old>")
    (10102 "SaveReport<Core::Reporter::PlayReportType::Old2>")
    (10103 "SaveReportWithUser<Core::Reporter::PlayReportType::Old2>")
    (10104 "SaveReport<Core::Reporter::PlayReportType::Old3>")
    (10105 "SaveReportWithUser<Core::Reporter::PlayReportType::Old3>")
    (10106 "SaveReport<Core::Reporter::PlayReportType::New>")
    (10107 "SaveReportWithUser<Core::Reporter::PlayReportType::New>")
    (10200 "RequestImmediateTransmission")
    (10300 "GetTransmissionStatus")
    (10400 "GetSystemSessionId")
    (10500 "Unknown10500")
    (20100 "SaveSystemReportOld")
    (20101 "SaveSystemReportWithUserOld")
    (20102 "SaveSystemReport")
    (20103 "SaveSystemReportWithUser")))
