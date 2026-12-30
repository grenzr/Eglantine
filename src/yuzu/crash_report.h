// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: Copyright 2026 Lichii Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from https://github.com/zortos293/Lichii/blob/main/src/frontend_common/automatic_report.cpp

#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/common_types.h"

namespace CrashReports {

constexpr int SchemaVersion = 1;
constexpr int PolicyVersion = 10;
constexpr const char* DefaultServer = "https://reports.eglantine-emu.org";
constexpr const char* PrivacyUrl = "https://reports.eglantine-emu.org/privacy";
constexpr int MaxDescriptionLength = 4000;
constexpr int MaxMessageLength = 4000;
constexpr size_t MaxAttachmentBytes = 1500 * 1024;
constexpr size_t MaxTotalAttachmentBytes = 7500 * 1024;
constexpr size_t MaxColorAttachments = 31;

struct SessionFacts {
    bool in_game{};
    bool loading{};
    u64 program_id{};
    std::string game_version;
    std::string game_title;
    std::string gpu;
    std::string gpu_driver;
    std::string gpu_api;
};

struct PendingReport {
    std::filesystem::path path;
    nlohmann::json body;
    std::string title;
    std::string log;
};

struct ManualReport {
    nlohmann::json body;
    std::string title;
    std::string log;
    bool capture_frames{};
};

struct Attachment {
    std::string name;
    std::string kind;
    std::string mime;
    std::vector<u8> bytes;
};

struct ReportCapture {
    std::vector<Attachment> attachments;
    std::string error;
};

struct UploadResult {
    bool ok{};
    int status{};
    std::string id;
    std::string delete_key;
    std::string error;
};

struct SentReport {
    std::string id;
    std::string delete_key;
    std::string day;
    std::string kind;
    std::string game_id;
};

struct ReportMessage {
    int id{};
    std::string author;
    std::string author_login;
    std::string body;
    std::string created_at;
    bool read{};
};

struct ReportMessages {
    bool ok{};
    int status{};
    std::string status_label;
    int unread_messages{};
    int marked_read{};
    std::vector<ReportMessage> messages;
    std::string error;
};

struct SendMessageResult {
    bool ok{};
    int status{};
    std::string error;
};

struct UnreadSummary {
    int unread_reports{};
    int unread_messages{};
};

std::string ServerUrl();
std::string CheckedServer(std::string_view url);
std::filesystem::path Directory();
std::string Serialize(const nlohmann::json& value);
nlohmann::json WithConsent(const nlohmann::json& report);

nlohmann::json BuildReport(const SessionFacts& facts);
nlohmann::json BuildManualReport(const SessionFacts& facts);
std::string RecentLog();
ReportCapture CaptureCurrentFrame(const std::atomic<bool>& cancel,
                                  std::chrono::milliseconds timeout = std::chrono::seconds{4});
std::string SessionContext(const SessionFacts& facts);
void SetSessionContext(const SessionFacts& facts);
void RecordLaunchFailure(const SessionFacts& facts, std::string_view reason);
void RecordFreeze(const SessionFacts& facts, int elapsed_s, int still_s, bool ever_presented);

std::vector<PendingReport> ReadPendingReports();
std::optional<PendingReport> ReadPendingReport(const std::filesystem::path& path);
void DeletePendingReport(const std::filesystem::path& path);
void PrunePendingReports();

UploadResult Submit(const nlohmann::json& report);
bool DeleteRemoteReport(std::string_view id, std::string_view delete_key);
ReportMessages FetchReportMessages(std::string_view id, std::string_view delete_key,
                                   bool mark_read = true);
SendMessageResult SendReportMessage(std::string_view id, std::string_view delete_key,
                                    std::string_view body);
UnreadSummary CheckUnreadMessages();

std::vector<SentReport> SentReports();
void AddSentReport(const SentReport& report);
void RemoveSentReport(std::string_view id);
std::vector<std::string_view> ReportedSettings();
std::vector<std::string_view> ReportedGraphicsSettings();

}
