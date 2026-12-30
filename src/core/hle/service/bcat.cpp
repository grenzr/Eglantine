// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <algorithm>
#include <boost/algorithm/string/replace.hpp>
#include <boost/regex.hpp>
#include <boost/regex/v5/regex_replace.hpp>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fmt/format.h>
#include <fstream>
#include <mutex>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <optional>
#include <set>
#include <thread>

#include "common/fs/file.h"
#include "common/fs/path_util.h"
#include "common/hex_util.h"
#include "common/logging.h"
#include "common/scm_rev.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/file_sys/errors.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/service/bcat.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/filesystem_types.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/xspe/bcat.h"
#include "core/hle/service/xspe/eglantine.h"
#include "core/hle/service/xspe/news.h"
#include "frontend_common/update_checker.h"

namespace Service::BCAT {

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("bcat:a", std::make_shared<IServiceCreator>(system, "bcat:a"), 32);
    server_manager->RegisterNamedService("bcat:m", std::make_shared<IServiceCreator>(system, "bcat:m"), 32);
    server_manager->RegisterNamedService("bcat:u", std::make_shared<IServiceCreator>(system, "bcat:u"), 32);
    server_manager->RegisterNamedService("bcat:s", std::make_shared<IServiceCreator>(system, "bcat:s"), 32);

    server_manager->RegisterNamedService("news:a", std::make_shared<News::IServiceCreator>(system, 0xffffffff, "news:a"), 32);
    server_manager->RegisterNamedService("news:p", std::make_shared<News::IServiceCreator>(system, 0x1, "news:p"), 32);
    server_manager->RegisterNamedService("news:c", std::make_shared<News::IServiceCreator>(system, 0x2, "news:c"), 32);
    server_manager->RegisterNamedService("news:v", std::make_shared<News::IServiceCreator>(system, 0x4, "news:v"), 32);
    server_manager->RegisterNamedService("news:m", std::make_shared<News::IServiceCreator>(system, 0xd, "news:m"), 32);

    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::BCAT {

ProgressServiceBackend::ProgressServiceBackend(Core::System& system, std::string_view event_name)
    : service_context{system, "ProgressServiceBackend"}
{
    update_event = service_context.CreateEvent("ProgressServiceBackend:UpdateEvent:" + std::string(event_name));
}

ProgressServiceBackend::~ProgressServiceBackend() {
    service_context.CloseEvent(update_event);
}

Kernel::KReadableEvent& ProgressServiceBackend::GetEvent() {
    return update_event->GetReadableEvent();
}

DeliveryCacheProgressImpl& ProgressServiceBackend::GetImpl() {
    return impl;
}

void ProgressServiceBackend::SetTotalSize(Kernel::KernelCore& kernel, u64 size) {
    impl.total_bytes = size;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::StartConnecting(Kernel::KernelCore& kernel) {
    impl.status = DeliveryCacheProgressStatus::Connecting;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::StartProcessingDataList(Kernel::KernelCore& kernel) {
    impl.status = DeliveryCacheProgressStatus::ProcessingDataList;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::StartDownloadingFile(Kernel::KernelCore& kernel, std::string_view dir_name, std::string_view file_name, u64 file_size) {
    impl.status = DeliveryCacheProgressStatus::Downloading;
    impl.current_downloaded_bytes = 0;
    impl.current_total_bytes = file_size;
    std::memcpy(impl.current_directory.data(), dir_name.data(), std::min<u64>(dir_name.size(), 0x31ull));
    std::memcpy(impl.current_file.data(), file_name.data(), std::min<u64>(file_name.size(), 0x31ull));
    SignalUpdate(kernel);
}

void ProgressServiceBackend::UpdateFileProgress(Kernel::KernelCore& kernel, u64 downloaded) {
    impl.current_downloaded_bytes = downloaded;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::FinishDownloadingFile(Kernel::KernelCore& kernel) {
    impl.total_downloaded_bytes += impl.current_total_bytes;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::CommitDirectory(Kernel::KernelCore& kernel, std::string_view dir_name) {
    impl.status = DeliveryCacheProgressStatus::Committing;
    impl.current_file.fill(0);
    impl.current_downloaded_bytes = 0;
    impl.current_total_bytes = 0;
    std::memcpy(impl.current_directory.data(), dir_name.data(), std::min<u64>(dir_name.size(), 0x31ull));
    SignalUpdate(kernel);
}

void ProgressServiceBackend::FinishDownload(Kernel::KernelCore& kernel, Result result) {
    impl.total_downloaded_bytes = impl.total_bytes;
    impl.status = DeliveryCacheProgressStatus::Done;
    impl.result = result;
    SignalUpdate(kernel);
}

void ProgressServiceBackend::SignalUpdate(Kernel::KernelCore& kernel) {
    update_event->Signal(kernel);
}

BcatBackend::BcatBackend(DirectoryGetter getter) : dir_getter(std::move(getter)) {}
BcatBackend::~BcatBackend() = default;

NullBcatBackend::NullBcatBackend(DirectoryGetter getter) : BcatBackend(std::move(getter)) {}
NullBcatBackend::~NullBcatBackend() = default;

bool NullBcatBackend::Synchronize(Kernel::KernelCore& kernel, TitleIDVersion title, ProgressServiceBackend& progress) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}, build_id={:016X}", title.title_id, title.build_id);
    progress.FinishDownload(kernel, ResultSuccess);
    return true;
}

bool NullBcatBackend::SynchronizeDirectory(Kernel::KernelCore& kernel, TitleIDVersion title, std::string name, ProgressServiceBackend& progress) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}, build_id={:016X}, name={}", title.title_id, title.build_id, name);
    progress.FinishDownload(kernel, ResultSuccess);
    return true;
}

bool NullBcatBackend::Clear(Kernel::KernelCore& kernel, u64 title_id) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}", title_id);

    return true;
}

void NullBcatBackend::SetPassphrase(Kernel::KernelCore& kernel, u64 title_id, const Passphrase& passphrase) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}, passphrase={}", title_id, Common::HexToString(passphrase));
}

std::optional<std::vector<u8>> NullBcatBackend::GetLaunchParameter(Kernel::KernelCore& kernel, TitleIDVersion title) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}, build_id={:016X}", title.title_id, title.build_id);
    return std::nullopt;
}

}

namespace Service::BCAT {

static u64 GetCurrentBuildID(const Core::System::CurrentBuildProcessID& id) {
    u64 out{};
    std::memcpy(&out, id.data(), sizeof(u64));
    return out;
}

IBcatService::~IBcatService() = default;

Result IBcatService::RequestSyncDeliveryCache(
    OutInterface<IDeliveryCacheProgressService> out_interface) {
    LOG_DEBUG(Service_BCAT, "called");

    auto& progress_backend{GetProgressBackend(SyncType::Normal)};
    backend.Synchronize(system.Kernel(), {program_id, GetCurrentBuildID(system.GetApplicationProcessBuildID())},
                        GetProgressBackend(SyncType::Normal));

    *out_interface = std::make_shared<IDeliveryCacheProgressService>(
        system, progress_backend.GetEvent(), progress_backend.GetImpl());
    R_SUCCEED();
}

Result IBcatService::RequestSyncDeliveryCacheWithDirectoryName(
    const DirectoryName& name_raw, OutInterface<IDeliveryCacheProgressService> out_interface) {
    const auto name = Common::StringFromFixedZeroTerminatedBuffer(name_raw.data(), name_raw.size());

    LOG_DEBUG(Service_BCAT, "called, name={}", name);

    auto& progress_backend{GetProgressBackend(SyncType::Directory)};
    backend.SynchronizeDirectory(system.Kernel(), {program_id, GetCurrentBuildID(system.GetApplicationProcessBuildID())},
        name, progress_backend);

    *out_interface = std::make_shared<IDeliveryCacheProgressService>(
        system, progress_backend.GetEvent(), progress_backend.GetImpl());
    R_SUCCEED();
}

Result IBcatService::SetPassphrase(u64 application_id,
                                   InBuffer<BufferAttr_HipcPointer> passphrase_buffer) {
    LOG_DEBUG(Service_BCAT, "called, application_id={:016X}, passphrase={}", application_id,
              Common::HexToString(passphrase_buffer));

    R_UNLESS(application_id != 0, ResultInvalidArgument);
    R_UNLESS(passphrase_buffer.size() <= 0x40, ResultInvalidArgument);

    Passphrase passphrase{};
    std::memcpy(passphrase.data(), passphrase_buffer.data(),
                (std::min)(passphrase.size(), passphrase_buffer.size()));

    backend.SetPassphrase(system.Kernel(), application_id, passphrase);
    R_SUCCEED();
}

Result IBcatService::RegisterSystemApplicationDeliveryTasks() {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    R_SUCCEED();
}

Result IBcatService::ClearDeliveryCacheStorage(u64 application_id) {
    LOG_DEBUG(Service_BCAT, "called, title_id={:016X}", application_id);

    R_UNLESS(application_id != 0, ResultInvalidArgument);
    R_UNLESS(backend.Clear(system.Kernel(), application_id), FileSys::ResultPermissionDenied);
    R_SUCCEED();
}

ProgressServiceBackend& IBcatService::GetProgressBackend(SyncType type) {
    return progress.at(static_cast<size_t>(type));
}

const ProgressServiceBackend& IBcatService::GetProgressBackend(SyncType type) const {
    return progress.at(static_cast<size_t>(type));
}

}

namespace Service::BCAT {

static BcatDigest DigestFile(const FileSys::VirtualFile& file) {
    BcatDigest out{};
    const auto bytes = file->ReadAllBytes();

    u32 hash_len = 0;
    EVP_Digest(bytes.data(), bytes.size(), out.data(), &hash_len, EVP_md5(), nullptr);

    return out;
}

IDeliveryCacheDirectoryService::~IDeliveryCacheDirectoryService() = default;

Result IDeliveryCacheDirectoryService::Open(const DirectoryName& dir_name_raw) {
    const auto dir_name =
        Common::StringFromFixedZeroTerminatedBuffer(dir_name_raw.data(), dir_name_raw.size());

    LOG_DEBUG(Service_BCAT, "called, dir_name={}", dir_name);

    R_TRY(VerifyNameValidDir(dir_name_raw));
    R_UNLESS(current_dir == nullptr, ResultEntityAlreadyOpen);

    const auto dir = root->GetSubdirectory(dir_name);
    R_UNLESS(dir != nullptr, ResultFailedOpenEntity);

    R_SUCCEED();
}

Result IDeliveryCacheDirectoryService::Read(
    Out<s32> out_count, OutArray<DeliveryCacheDirectoryEntry, BufferAttr_HipcMapAlias> out_buffer) {
    LOG_DEBUG(Service_BCAT, "called, write_size={:016X}", out_buffer.size());

    R_UNLESS(current_dir != nullptr, ResultNoOpenEntry);

    const auto files = current_dir->GetFiles();
    *out_count = static_cast<s32>((std::min)(files.size(), out_buffer.size()));
    std::transform(files.begin(), files.begin() + *out_count, out_buffer.begin(),
                   [](const auto& file) {
                       FileName name{};
                       std::memcpy(name.data(), file->GetName().data(),
                                   (std::min)(file->GetName().size(), name.size()));
                       return DeliveryCacheDirectoryEntry{name, file->GetSize(), DigestFile(file)};
                   });
    R_SUCCEED();
}

Result IDeliveryCacheDirectoryService::GetCount(Out<s32> out_count) {
    LOG_DEBUG(Service_BCAT, "called");

    R_UNLESS(current_dir != nullptr, ResultNoOpenEntry);

    *out_count = static_cast<s32>(current_dir->GetFiles().size());
    R_SUCCEED();
}

}

namespace Service::BCAT {

IDeliveryCacheFileService::~IDeliveryCacheFileService() = default;

Result IDeliveryCacheFileService::Open(const DirectoryName& dir_name_raw,
                                       const FileName& file_name_raw) {
    const auto dir_name =
        Common::StringFromFixedZeroTerminatedBuffer(dir_name_raw.data(), dir_name_raw.size());
    const auto file_name =
        Common::StringFromFixedZeroTerminatedBuffer(file_name_raw.data(), file_name_raw.size());

    LOG_DEBUG(Service_BCAT, "called, dir_name={}, file_name={}", dir_name, file_name);

    R_TRY(VerifyNameValidDir(dir_name_raw));
    R_TRY(VerifyNameValidDir(file_name_raw));
    R_UNLESS(current_file == nullptr, ResultEntityAlreadyOpen);

    const auto dir = root->GetSubdirectory(dir_name);
    R_UNLESS(dir != nullptr, ResultFailedOpenEntity);

    current_file = dir->GetFile(file_name);
    R_UNLESS(current_file != nullptr, ResultFailedOpenEntity);

    R_SUCCEED();
}

Result IDeliveryCacheFileService::Read(Out<u64> out_buffer_size, u64 offset,
                                       OutBuffer<BufferAttr_HipcMapAlias> out_buffer) {
    LOG_DEBUG(Service_BCAT, "called, offset={:016X}, size={:016X}", offset, out_buffer.size());

    R_UNLESS(current_file != nullptr, ResultNoOpenEntry);

    *out_buffer_size = std::min<u64>(current_file->GetSize() - offset, out_buffer.size());
    const auto buffer = current_file->ReadBytes(*out_buffer_size, offset);
    memcpy(out_buffer.data(), buffer.data(), buffer.size());

    R_SUCCEED();
}

Result IDeliveryCacheFileService::GetSize(Out<u64> out_size) {
    LOG_DEBUG(Service_BCAT, "called");

    R_UNLESS(current_file != nullptr, ResultNoOpenEntry);

    *out_size = current_file->GetSize();
    R_SUCCEED();
}

Result IDeliveryCacheFileService::GetDigest(Out<BcatDigest> out_digest) {
    LOG_DEBUG(Service_BCAT, "called");

    R_UNLESS(current_file != nullptr, ResultNoOpenEntry);

    R_SUCCEED();
}

}

namespace Service::BCAT {

IDeliveryCacheProgressService::~IDeliveryCacheProgressService() = default;

Result IDeliveryCacheProgressService::GetEvent(OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_DEBUG(Service_BCAT, "called");

    *out_event = &event;
    R_SUCCEED();
}

Result IDeliveryCacheProgressService::GetImpl(
    OutLargeData<DeliveryCacheProgressImpl, BufferAttr_HipcPointer> out_impl) {
    LOG_DEBUG(Service_BCAT, "called");

    *out_impl = impl;
    R_SUCCEED();
}

}

namespace Service::BCAT {

IDeliveryCacheStorageService::~IDeliveryCacheStorageService() = default;

Result IDeliveryCacheStorageService::CreateFileService(
    OutInterface<IDeliveryCacheFileService> out_interface) {
    LOG_DEBUG(Service_BCAT, "called");

    *out_interface = std::make_shared<IDeliveryCacheFileService>(system, root);
    R_SUCCEED();
}

Result IDeliveryCacheStorageService::CreateDirectoryService(
    OutInterface<IDeliveryCacheDirectoryService> out_interface) {
    LOG_DEBUG(Service_BCAT, "called");

    *out_interface = std::make_shared<IDeliveryCacheDirectoryService>(system, root);
    R_SUCCEED();
}

Result IDeliveryCacheStorageService::EnumerateDeliveryCacheDirectory(
    Out<s32> out_directory_count,
    OutArray<DirectoryName, BufferAttr_HipcMapAlias> out_directories) {
    LOG_DEBUG(Service_BCAT, "called, size={:016X}", out_directories.size());

    *out_directory_count =
        static_cast<s32>((std::min)(out_directories.size(), entries.size() - next_read_index));
    memcpy(out_directories.data(), entries.data() + next_read_index,
           *out_directory_count * sizeof(DirectoryName));
    next_read_index += *out_directory_count;
    R_SUCCEED();
}

}

namespace Service::News {
namespace {

std::vector<u8> default_logo_small;
std::vector<u8> default_logo_large;
bool default_logos_loaded = false;

::Common::unordered_map<std::string, std::vector<u8>> news_images_small;
::Common::unordered_map<std::string, std::vector<u8>> news_images_large;
std::mutex images_mutex;


std::filesystem::path GetCachePath() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "news" / "github_releases.json";
}

std::filesystem::path GetDefaultLogoPath(bool large) {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "news" /
           (large ? "eden_logo_large.jpg" : "eden_logo_small.jpg");
}

std::filesystem::path GetNewsImagePath(std::string_view news_id, bool large) {
    const std::string filename = fmt::format("{}_{}.jpg", news_id, large ? "large" : "small");
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "news" / "images" / filename;
}

u32 HashToNewsId(std::string_view key) {
    return static_cast<u32>(std::hash<std::string_view>{}(key) & 0x7FFFFFFF);
}

std::vector<u8> TryLoadFromDisk(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return {};

    const auto file_size = static_cast<std::streamsize>(f.tellg());
    if (file_size <= 0 || file_size > 10 * 1024 * 1024) return {};

    f.seekg(0);
    std::vector<u8> data(static_cast<size_t>(file_size));
    if (!f.read(reinterpret_cast<char*>(data.data()), file_size)) return {};

    return data;
}

std::vector<u8> LoadDefaultLogo(bool large) {
    return TryLoadFromDisk(GetDefaultLogoPath(large));
}

void LoadDefaultLogos() {
    if (default_logos_loaded) return;
    default_logos_loaded = true;

    default_logo_small = LoadDefaultLogo(false);
    default_logo_large = LoadDefaultLogo(true);
}

std::vector<u8> GetNewsImage(std::string_view news_id, bool large) {
    const std::string id_str{news_id};

    {
        std::lock_guard lock{images_mutex};
        auto& cache = large ? news_images_large : news_images_small;
        if (auto it = cache.find(id_str); it != cache.end()) {
            return it->second;
        }
    }

    auto data = TryLoadFromDisk(GetNewsImagePath(news_id, large));
    if (data.empty()) {
        data = large ? default_logo_large : default_logo_small;
    }

    {
        std::lock_guard lock{images_mutex};
        auto& cache = large ? news_images_large : news_images_small;
        cache[id_str] = data;
    }

    return data;
}

std::optional<std::string> ReadCachedJson() {
    const auto path = GetCachePath();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return std::nullopt;

    auto content = Common::FS::ReadStringFromFile(path, Common::FS::FileType::TextFile);
    return content.empty() ? std::nullopt : std::optional{std::move(content)};
}

void WriteCachedJson(std::string_view json) {
    const auto path = GetCachePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    (void)Common::FS::WriteStringToFile(path, Common::FS::FileType::TextFile, json);
}

std::string FormatBody(std::string body, const std::string_view &title) {
    if (body.empty()) {
        return std::string(title);
    }

    body = SanitizeMarkdown(body);

    size_t max_body_length = 4000;
    if (body.size() > max_body_length) {
        size_t cut_pos = body.rfind('\n', max_body_length);
        if (cut_pos == std::string::npos || cut_pos < max_body_length / 2) {
            cut_pos = body.rfind(". ", max_body_length);
        }
        if (cut_pos == std::string::npos || cut_pos < max_body_length / 2) {
            cut_pos = max_body_length;
        }
        body = body.substr(0, cut_pos);

        while (!body.empty() && (body.back() == '\n' || body.back() == ' ')) {
            body.pop_back();
        }

        body += "\n\n... View more on GitHub";
    }

    return body;
}

void ImportReleases(const std::vector<Common::Net::Release> &releases) {
    for (const auto& rel : releases) {
        if (!UpdateChecker::ParseTag(rel.tag)) {
            continue;
        }

        const std::string title = rel.title;
        const std::string body = rel.body;
        const std::string html_url = rel.html_url;

        const u32 news_id = u32(rel.id & 0x7FFFFFFF);
        const u64 published = rel.published;
        const u64 pickup_limit = published + 600000000;
        const u32 priority = rel.prerelease ? 1500 : 2500;

        std::string author = "Eden";

        auto payload = BuildMsgpack(title, FormatBody(body, title), title, published,
                                    pickup_limit, priority, {"en"}, author, {},
                                    html_url, news_id);

        const std::string news_id_str = fmt::format("LA{:020}", rel.id);

        GithubNewsMeta meta{
            .news_id = news_id_str,
            .topic_id = "1",
            .published_at = published,
            .pickup_limit = pickup_limit,
            .essential_pickup_limit = pickup_limit,
            .expire_at = 0,
            .priority = priority,
            .deletion_priority = 100,
            .decoration_type = 1,
            .opted_in = 1,
            .essential_pickup_limit_flag = 1,
            .category = 0,
            .language_mask = 1,
        };

        NewsStorage::Instance().UpsertRaw(meta, std::move(payload));
    }
}

}

std::vector<u8> BuildMsgpack(std::string_view title, std::string_view body,
                             std::string_view topic_name, u64 published_at,
                             u64 pickup_limit, u32 priority,
                             const std::vector<std::string>& languages,
                             const std::string& author,
                             const std::vector<std::pair<std::string, std::string>>& ,
                             const std::string& html_url,
                             std::optional<u32> override_id) {
    MsgPack::Writer w;

    const u32 news_id = override_id.value_or(HashToNewsId(title.empty() ? "eden" : title));
    const std::string news_id_str = fmt::format("{}", news_id);

    const auto img_small = GetNewsImage(news_id_str, false);
    const auto img_large = GetNewsImage(news_id_str, true);

    w.WriteFixMap(23);

    w.WriteKey("version");
    w.WriteFixMap(2);
    w.WriteKey("format");
    w.WriteUInt(1);
    w.WriteKey("semantics");
    w.WriteUInt(1);

    w.WriteKey("news_id");
    w.WriteUInt(news_id);
    w.WriteKey("published_at");
    w.WriteUInt(published_at);
    w.WriteKey("pickup_limit");
    w.WriteUInt(pickup_limit);
    w.WriteKey("priority");
    w.WriteUInt(priority);
    w.WriteKey("deletion_priority");
    w.WriteUInt(100);

    w.WriteKey("language");
    w.WriteString(languages.empty() ? "en" : languages.front());
    w.WriteKey("supported_languages");
    w.WriteFixArray(languages.size());
    for (const auto& lang : languages) w.WriteString(lang);

    w.WriteKey("display_type");
    w.WriteString("NORMAL");
    w.WriteKey("topic_id");
    w.WriteString("eden");

    w.WriteKey("no_photography");
    w.WriteUInt(0);
    w.WriteKey("surprise");
    w.WriteUInt(0);
    w.WriteKey("bashotorya");
    w.WriteUInt(0);
    w.WriteKey("movie");
    w.WriteUInt(0);

    w.WriteKey("subject");
    w.WriteFixMap(2);
    w.WriteKey("caption");
    w.WriteUInt(1);
    w.WriteKey("text");
    w.WriteString(title.empty() ? "No title" : title);

    w.WriteKey("topic_name");
    w.WriteString("Eden");

    w.WriteKey("list_image");
    w.WriteBinary(img_small);

    w.WriteKey("footer");
    w.WriteFixMap(1);
    w.WriteKey("text");
    w.WriteString("");

    w.WriteKey("allow_domains");
    w.WriteString("^https?://github\\.com(/|$)");

    w.WriteKey("more");
    w.WriteFixMap(1);
    w.WriteKey("browser");
    w.WriteFixMap(2);
    w.WriteKey("url");
    w.WriteString(html_url);
    w.WriteKey("text");
    w.WriteString("Open GitHub");

    w.WriteKey("body");
    w.WriteFixMap(4);
    w.WriteKey("text");
    w.WriteString(body);
    w.WriteKey("main_image_height");
    w.WriteUInt(450);
    w.WriteKey("movie_url");
    w.WriteString("");
    w.WriteKey("main_image");
    w.WriteBinary(img_large);

    w.WriteKey("contents_descriptors");
    w.WriteString("");
    w.WriteKey("interactive_elements");
    w.WriteString("");

    return w.Take();
}

void EnsureBuiltinNewsLoaded() {
    static std::once_flag once;
    std::call_once(once, [] {
        LoadDefaultLogos();

        if (const auto cached = ReadCachedJson()) {
            const std::string_view body = cached.value();
            const auto releases = ParseNewsReleases(body);
            ImportReleases(releases);

            LOG_INFO(Service_BCAT, "news: {} entries loaded from cache", NewsStorage::Instance().ListAll().size());
        }

        StartNewsRefresh([] {
            if (const auto fresh = FetchNewsReleases()) {
                const std::string_view body = fresh.value();
                WriteCachedJson(body);
                const auto releases = ParseNewsReleases(body);
                ImportReleases(releases);

                LOG_INFO(Service_BCAT, "news: {} entries updated from GitHub", NewsStorage::Instance().ListAll().size());
            }
        });
    });
}

}

namespace Service::News {

std::string SanitizeMarkdown(std::string_view markdown) {
    std::string text{markdown};
    if (auto pos = text.find("# Packages"); pos != std::string::npos) {
        text = text.substr(0, pos);
    }

    boost::replace_all(text, "\r", "");

    boost::replace_all(text, "`", "");

    static const boost::regex newlines(R"(\n\n\n+)");
    text = boost::regex_replace(text, newlines, "\n\n");

    static const boost::regex headers(R"(^#+ )");
    text = boost::regex_replace(text, headers, "");

    static const boost::regex list1(R"(^- )");
    text = boost::regex_replace(text, list1, "• ");

    static const boost::regex list2(R"(^  \* )");
    text = boost::regex_replace(text, list2, "  • ");

    static const boost::regex list2_dash(R"(^ - )");
    text = boost::regex_replace(text, list2_dash, "  • ");

    static const boost::regex bold(R"(\*\*(.*?)\*\*)");
    text = boost::regex_replace(text, bold, "$1");

    static const boost::regex italic(R"(\*(.*?)\*)");
    text = boost::regex_replace(text, italic, "$1");

    static const boost::regex link(R"(\[([^\]]+)\]\([^)]*\))");
    text = boost::regex_replace(text, link, "$1");

    while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) {
        text.pop_back();
    }

    return text;
}

std::vector<Common::Net::Release> ParseNewsReleases(std::string_view body) {
    return Common::Net::Release::ListFromJson(body, Common::g_build_auto_update_api,
                                             Common::g_build_auto_update_repo);
}

std::optional<std::string> FetchNewsReleases() {
    return Common::Net::GetReleasesBody();
}

void StartNewsRefresh(void (*refresh)()) {
    std::jthread worker{refresh};
    worker.detach();
}

}

namespace Service::News {

void MsgPack::Writer::WriteBytes(std::span<const u8> bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void MsgPack::Writer::WriteFixMap(size_t count) {
    if (count <= 15) {
        out.push_back(static_cast<u8>(0x80 | count));
    } else if (count <= 0xFFFF) {
        out.push_back(0xDE);
        out.push_back(static_cast<u8>((count >> 8) & 0xFF));
        out.push_back(static_cast<u8>(count & 0xFF));
    } else {
        WriteMap32(count);
    }
}

void MsgPack::Writer::WriteMap32(size_t count) {
    out.push_back(0xDF);
    out.push_back(static_cast<u8>((count >> 24) & 0xFF));
    out.push_back(static_cast<u8>((count >> 16) & 0xFF));
    out.push_back(static_cast<u8>((count >> 8) & 0xFF));
    out.push_back(static_cast<u8>(count & 0xFF));
}

void MsgPack::Writer::WriteKey(std::string_view s) {
    WriteString(s);
}

void MsgPack::Writer::WriteString(std::string_view s) {
    if (s.size() <= 31) {
        out.push_back(static_cast<u8>(0xA0 | s.size()));
    } else if (s.size() <= 0xFF) {
        out.push_back(0xD9);
        out.push_back(static_cast<u8>(s.size()));
    } else if (s.size() <= 0xFFFF) {
        out.push_back(0xDA);
        out.push_back(static_cast<u8>((s.size() >> 8) & 0xFF));
        out.push_back(static_cast<u8>(s.size() & 0xFF));
    } else {
        out.push_back(0xDB);
        out.push_back(static_cast<u8>((s.size() >> 24) & 0xFF));
        out.push_back(static_cast<u8>((s.size() >> 16) & 0xFF));
        out.push_back(static_cast<u8>((s.size() >> 8) & 0xFF));
        out.push_back(static_cast<u8>(s.size() & 0xFF));
    }
    WriteBytes({reinterpret_cast<const u8*>(s.data()), s.size()});
}

void MsgPack::Writer::WriteInt64(s64 v) {
    if (v >= 0) {
        WriteUInt(static_cast<u64>(v));
        return;
    }
    if (v >= -32) {
        out.push_back(static_cast<u8>(0xE0 | (v + 32)));
    } else if (v >= -128) {
        out.push_back(0xD0);
        out.push_back(static_cast<u8>(v & 0xFF));
    } else if (v >= -32768) {
        out.push_back(0xD1);
        out.push_back(static_cast<u8>((v >> 8) & 0xFF));
        out.push_back(static_cast<u8>(v & 0xFF));
    } else if (v >= INT32_MIN) {
        out.push_back(0xD2);
        out.push_back(static_cast<u8>((v >> 24) & 0xFF));
        out.push_back(static_cast<u8>((v >> 16) & 0xFF));
        out.push_back(static_cast<u8>((v >> 8) & 0xFF));
        out.push_back(static_cast<u8>(v & 0xFF));
    } else {
        out.push_back(0xD3);
        for (int i = 7; i >= 0; --i) {
            out.push_back(static_cast<u8>((static_cast<u64>(v) >> (8 * i)) & 0xFF));
        }
    }
}

void MsgPack::Writer::WriteUInt(u64 v) {
    if (v < 0x80) {
        out.push_back(static_cast<u8>(v));
    } else if (v <= 0xFF) {
        out.push_back(0xCC);
        out.push_back(static_cast<u8>(v));
    } else if (v <= 0xFFFF) {
        out.push_back(0xCD);
        out.push_back(static_cast<u8>((v >> 8) & 0xFF));
        out.push_back(static_cast<u8>(v & 0xFF));
    } else if (v <= 0xFFFFFFFFULL) {
        out.push_back(0xCE);
        out.push_back(static_cast<u8>((v >> 24) & 0xFF));
        out.push_back(static_cast<u8>((v >> 16) & 0xFF));
        out.push_back(static_cast<u8>((v >> 8) & 0xFF));
        out.push_back(static_cast<u8>(v & 0xFF));
    } else {
        out.push_back(0xCF);
        for (int i = 7; i >= 0; --i) {
            out.push_back(static_cast<u8>((v >> (8 * i)) & 0xFF));
        }
    }
}

void MsgPack::Writer::WriteNil() {
    out.push_back(0xC0);
}

void MsgPack::Writer::WriteFixArray(size_t count) {
    if (count <= 15) {
        out.push_back(static_cast<u8>(0x90 | count));
    } else if (count <= 0xFFFF) {
        out.push_back(0xDC);
        out.push_back(static_cast<u8>((count >> 8) & 0xFF));
        out.push_back(static_cast<u8>(count & 0xFF));
    } else {
        out.push_back(0xDD);
        out.push_back(static_cast<u8>((count >> 24) & 0xFF));
        out.push_back(static_cast<u8>((count >> 16) & 0xFF));
        out.push_back(static_cast<u8>((count >> 8) & 0xFF));
        out.push_back(static_cast<u8>(count & 0xFF));
    }
}

void MsgPack::Writer::WriteBinary(const std::vector<u8>& data) {
    if (data.size() <= 0xFF) {
        out.push_back(0xC4);
        out.push_back(static_cast<u8>(data.size()));
    } else if (data.size() <= 0xFFFF) {
        out.push_back(0xC5);
        out.push_back(static_cast<u8>((data.size() >> 8) & 0xFF));
        out.push_back(static_cast<u8>(data.size() & 0xFF));
    } else {
        out.push_back(0xC6);
        out.push_back(static_cast<u8>((data.size() >> 24) & 0xFF));
        out.push_back(static_cast<u8>((data.size() >> 16) & 0xFF));
        out.push_back(static_cast<u8>((data.size() >> 8) & 0xFF));
        out.push_back(static_cast<u8>(data.size() & 0xFF));
    }
    WriteBytes(data);
}

void MsgPack::Writer::WriteBool(bool v) {
    out.push_back(v ? 0xC3 : 0xC2);
}

std::vector<u8> MsgPack::Writer::Take() {
    return std::move(out);
}

MsgPack::Reader::Reader(std::span<const u8> buffer) : data(buffer) {}

bool MsgPack::Reader::Fail(const char* msg) {
    error = msg;
    return false;
}

bool MsgPack::Reader::Ensure(size_t n) const {
    return offset + n <= data.size();
}

u8 MsgPack::Reader::Peek() const {
    return Ensure(1) ? data[offset] : 0;
}

u8 MsgPack::Reader::ReadByte() {
    if (!Ensure(1)) {
        return 0;
    }
    return data[offset++];
}

bool MsgPack::Reader::ReadSize(size_t byte_count, size_t& out_size) {
    if (!Ensure(byte_count)) {
        return Fail("size out of range");
    }
    size_t value = 0;
    for (size_t i = 0; i < byte_count; ++i) {
        value = (value << 8) | data[offset + i];
    }
    offset += byte_count;
    out_size = value;
    return true;
}

bool MsgPack::Reader::SkipBytes(size_t n) {
    if (!Ensure(n)) {
        return Fail("skip out of range");
    }
    offset += n;
    return true;
}

bool MsgPack::Reader::SkipValue() {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = ReadByte();

    if (byte <= 0x7F || (byte >= 0xE0)) {
        return true;
    }
    if ((byte & 0xE0) == 0xA0) {
        const size_t len = byte & 0x1F;
        return SkipBytes(len);
    }
    if ((byte & 0xF0) == 0x80) {
        const size_t count = byte & 0x0F;
        return SkipContainer(count * 2, true);
    }
    if ((byte & 0xF0) == 0x90) {
        const size_t count = byte & 0x0F;
        return SkipContainer(count, false);
    }

    switch (byte) {
    case 0xC0:
    case 0xC2:
    case 0xC3:
        return true;
    case 0xC4:
    case 0xC5:
    case 0xC6: {
        size_t size = 0;
        if (!ReadSize(static_cast<size_t>(1) << (byte - 0xC4), size)) {
            return false;
        }
        return SkipBytes(size);
    }
    case 0xC7:
    case 0xC8:
    case 0xC9:
        return Fail("ext not supported");
    case 0xCA:
        return SkipBytes(4);
    case 0xCB:
        return SkipBytes(8);
    case 0xCC:
        return SkipBytes(1);
    case 0xCD:
        return SkipBytes(2);
    case 0xCE:
        return SkipBytes(4);
    case 0xCF:
        return SkipBytes(8);
    case 0xD0:
        return SkipBytes(1);
    case 0xD1:
        return SkipBytes(2);
    case 0xD2:
        return SkipBytes(4);
    case 0xD3:
        return SkipBytes(8);
    case 0xD4:
    case 0xD5:
    case 0xD6:
    case 0xD7:
    case 0xD8:
        return Fail("fixext not supported");
    case 0xD9: {
        size_t size = 0;
        if (!ReadSize(1, size)) {
            return false;
        }
        return SkipBytes(size);
    }
    case 0xDA: {
        size_t size = 0;
        if (!ReadSize(2, size)) {
            return false;
        }
        return SkipBytes(size);
    }
    case 0xDB: {
        size_t size = 0;
        if (!ReadSize(4, size)) {
            return false;
        }
        return SkipBytes(size);
    }
    case 0xDC: {
        size_t count = 0;
        if (!ReadSize(2, count)) {
            return false;
        }
        return SkipContainer(count, false);
    }
    case 0xDD: {
        size_t count = 0;
        if (!ReadSize(4, count)) {
            return false;
        }
        return SkipContainer(count, false);
    }
    case 0xDE: {
        size_t count = 0;
        if (!ReadSize(2, count)) {
            return false;
        }
        return SkipContainer(count * 2, true);
    }
    case 0xDF: {
        size_t count = 0;
        if (!ReadSize(4, count)) {
            return false;
        }
        return SkipContainer(count * 2, true);
    }
    default:
        return Fail("unknown type");
    }
}

bool MsgPack::Reader::SkipContainer(size_t count, bool ) {
    for (size_t i = 0; i < count; ++i) {
        if (!SkipValue()) {
            return false;
        }
    }
    return true;
}

bool MsgPack::Reader::SkipAll() {
    while (!End()) {
        if (!SkipValue()) {
            return false;
        }
    }
    return true;
}

bool MsgPack::Reader::ReadMapHeader(size_t& count) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = Peek();
    if ((byte & 0xF0) == 0x80) {
        count = byte & 0x0F;
        offset++;
        return true;
    }
    if (byte == 0xDE) {
        ReadByte();
        return ReadSize(2, count);
    }
    if (byte == 0xDF) {
        ReadByte();
        return ReadSize(4, count);
    }
    return Fail("not a map");
}

bool MsgPack::Reader::ReadArrayHeader(size_t& count) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = Peek();
    if ((byte & 0xF0) == 0x90) {
        count = byte & 0x0F;
        offset++;
        return true;
    }
    if (byte == 0xDC) {
        ReadByte();
        return ReadSize(2, count);
    }
    if (byte == 0xDD) {
        ReadByte();
        return ReadSize(4, count);
    }
    return Fail("not an array");
}

bool MsgPack::Reader::ReadUInt(u64& value) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = Peek();
    if (byte <= 0x7F) {
        value = byte;
        offset++;
        return true;
    }
    if (byte == 0xCC) {
        ReadByte();
        if (!Ensure(1)) {
            return Fail("uint8 truncated");
        }
        value = data[offset++];
        return true;
    }
    if (byte == 0xCD) {
        ReadByte();
        size_t tmp = 0;
        if (!ReadSize(2, tmp)) {
            return false;
        }
        value = tmp;
        return true;
    }
    if (byte == 0xCE) {
        ReadByte();
        size_t tmp = 0;
        if (!ReadSize(4, tmp)) {
            return false;
        }
        value = tmp;
        return true;
    }
    if (byte == 0xCF) {
        ReadByte();
        if (!Ensure(8)) {
            return Fail("uint64 truncated");
        }
        u64 tmp = 0;
        for (int i = 0; i < 8; ++i) {
            tmp = (tmp << 8) | data[offset + i];
        }
        offset += 8;
        value = tmp;
        return true;
    }
    return Fail("not uint");
}

bool MsgPack::Reader::ReadInt(s64& value) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = Peek();
    if (byte <= 0x7F) {
        value = byte;
        offset++;
        return true;
    }
    if (byte >= 0xE0) {
        value = static_cast<int8_t>(byte);
        offset++;
        return true;
    }
    if (byte == 0xD0) {
        ReadByte();
        if (!Ensure(1)) {
            return Fail("int8 truncated");
        }
        value = static_cast<int8_t>(data[offset]);
        offset += 1;
        return true;
    }
    if (byte == 0xD1) {
        ReadByte();
        if (!Ensure(2)) {
            return Fail("int16 truncated");
        }
        value = static_cast<int16_t>((data[offset] << 8) | data[offset + 1]);
        offset += 2;
        return true;
    }
    if (byte == 0xD2) {
        ReadByte();
        if (!Ensure(4)) {
            return Fail("int32 truncated");
        }
        const s32 tmp = static_cast<int32_t>((data[offset] << 24) | (data[offset + 1] << 16) |
                                             (data[offset + 2] << 8) | data[offset + 3]);
        offset += 4;
        value = tmp;
        return true;
    }
    if (byte == 0xD3) {
        ReadByte();
        if (!Ensure(8)) {
            return Fail("int64 truncated");
        }
        s64 tmp = 0;
        for (int i = 0; i < 8; ++i) {
            tmp = (tmp << 8) | data[offset + i];
        }
        offset += 8;
        value = tmp;
        return true;
    }
    return Fail("not int");
}

bool MsgPack::Reader::ReadBool(bool& value) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = ReadByte();
    if (byte == 0xC2) {
        value = false;
        return true;
    }
    if (byte == 0xC3) {
        value = true;
        return true;
    }
    return Fail("not bool");
}

bool MsgPack::Reader::ReadString(std::string& value) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = ReadByte();
    size_t len = 0;
    if ((byte & 0xE0) == 0xA0) {
        len = byte & 0x1F;
    } else if (byte == 0xD9) {
        if (!ReadSize(1, len)) {
            return false;
        }
    } else if (byte == 0xDA) {
        if (!ReadSize(2, len)) {
            return false;
        }
    } else if (byte == 0xDB) {
        if (!ReadSize(4, len)) {
            return false;
        }
    } else {
        return Fail("not string");
    }

    if (!Ensure(len)) {
        return Fail("string truncated");
    }
    value.assign(reinterpret_cast<const char*>(data.data() + offset), len);
    offset += len;
    return true;
}

bool MsgPack::Reader::ReadBinary(std::vector<u8>& value) {
    if (End()) {
        return Fail("unexpected end");
    }
    const u8 byte = ReadByte();
    size_t len = 0;
    if (byte == 0xC4) {
        if (!ReadSize(1, len)) {
            return false;
        }
    } else if (byte == 0xC5) {
        if (!ReadSize(2, len)) {
            return false;
        }
    } else if (byte == 0xC6) {
        if (!ReadSize(4, len)) {
            return false;
        }
    } else {
        return Fail("not binary");
    }
    if (!Ensure(len)) {
        return Fail("binary truncated");
    }
    value.assign(data.begin() + offset, data.begin() + offset + len);
    offset += len;
    return true;
}

bool MsgPack::Reader::ReadBinaryCompat(std::vector<u8>& value) {
    if (!ReadBinary(value)) {
        value.clear();
        return false;
    }
    return true;
}

bool MsgPack::Reader::ReadStringArray(std::vector<std::string>& out) {
    size_t count = 0;
    if (!ReadArrayHeader(count)) {
        return false;
    }
    out.clear();
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        std::string value;
        if (!ReadString(value)) {
            return false;
        }
        out.push_back(std::move(value));
    }
    return true;
}

bool MsgPack::Reader::ReadNewsVersion(NewsStruct::Version& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "format") {
            if (!ReadUInt(out.format)) {
                return false;
            }
        } else if (key == "semantics") {
            if (!ReadUInt(out.semantics)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadNewsSubject(NewsStruct::Subject& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "caption") {
            if (!ReadUInt(out.caption)) {
                return false;
            }
        } else if (key == "text") {
            if (!ReadString(out.text)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadNewsFooter(NewsStruct::Footer& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "text") {
            if (!ReadString(out.text)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadByteArray(std::vector<u8>& out) {
    if (!ReadBinary(out)) {
        out.clear();
        return false;
    }
    return true;
}

bool MsgPack::Reader::ReadNewsBody(NewsStruct::Body& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "text") {
            if (!ReadString(out.text)) {
                return false;
            }
        } else if (key == "main_image_height") {
            if (!ReadUInt(out.main_image_height)) {
                return false;
            }
        } else if (key == "movie_url") {
            if (!ReadString(out.movie_url)) {
                return false;
            }
        } else if (key == "main_image") {
            if (!ReadByteArray(out.main_image)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadNewsBrowser(NewsStruct::More::Browser& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    out.present = true;
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "url") {
            if (!ReadString(out.url)) {
                return false;
            }
        } else if (key == "text") {
            if (!ReadString(out.text)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadNewsMore(NewsStruct::More& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    out.has_browser = false;
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }
        if (key == "browser") {
            out.has_browser = true;
            if (!ReadNewsBrowser(out.browser)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

bool MsgPack::Reader::ReadNewsStruct(NewsStruct& out) {
    size_t count = 0;
    if (!ReadMapHeader(count)) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(key)) {
            return false;
        }

        auto read_u64 = [&](u64& target) -> bool {
            return ReadUInt(target);
        };

        if (key == "version") {
            if (!ReadNewsVersion(out.version)) {
                return false;
            }
        } else if (key == "news_id") {
            if (!read_u64(out.news_id)) {
                return false;
            }
        } else if (key == "published_at") {
            if (!read_u64(out.published_at)) {
                return false;
            }
        } else if (key == "pickup_limit") {
            if (!read_u64(out.pickup_limit)) {
                return false;
            }
        } else if (key == "priority") {
            if (!read_u64(out.priority)) {
                return false;
            }
        } else if (key == "deletion_priority") {
            if (!read_u64(out.deletion_priority)) {
                return false;
            }
        } else if (key == "language") {
            if (!ReadString(out.language)) {
                return false;
            }
        } else if (key == "supported_languages") {
            if (!ReadStringArray(out.supported_languages)) {
                return false;
            }
        } else if (key == "display_type") {
            if (!ReadString(out.display_type)) {
                return false;
            }
        } else if (key == "topic_id") {
            if (!ReadString(out.topic_id)) {
                return false;
            }
        } else if (key == "no_photography") {
            if (!read_u64(out.no_photography)) {
                return false;
            }
        } else if (key == "surprise") {
            if (!read_u64(out.surprise)) {
                return false;
            }
        } else if (key == "bashotorya") {
            if (!read_u64(out.bashotorya)) {
                return false;
            }
        } else if (key == "movie") {
            if (!read_u64(out.movie)) {
                return false;
            }
        } else if (key == "subject") {
            if (!ReadNewsSubject(out.subject)) {
                return false;
            }
        } else if (key == "topic_name") {
            if (!ReadString(out.topic_name)) {
                return false;
            }
        } else if (key == "list_image") {
            if (!ReadByteArray(out.list_image)) {
                return false;
            }
        } else if (key == "footer") {
            if (!ReadNewsFooter(out.footer)) {
                return false;
            }
        } else if (key == "allow_domains") {
            if (!ReadString(out.allow_domains)) {
                return false;
            }
        } else if (key == "more") {
            if (!ReadNewsMore(out.more)) {
                return false;
            }
        } else if (key == "body") {
            if (!ReadNewsBody(out.body)) {
                return false;
            }
        } else if (key == "contents_descriptors") {
            if (!ReadString(out.contents_descriptors)) {
                return false;
            }
        } else if (key == "interactive_elements") {
            if (!ReadString(out.interactive_elements)) {
                return false;
            }
        } else {
            if (!SkipValue()) {
                return false;
            }
        }
    }
    return true;
}

}

namespace Service::News {

INewlyArrivedEventHolder::INewlyArrivedEventHolder(Core::System& system_)
    : ServiceFramework{system_, "INewlyArrivedEventHolder"}, service_context{
                                                                 system_,
                                                                 "INewlyArrivedEventHolder"} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&INewlyArrivedEventHolder::Get>},
    };
    // clang-format on

    RegisterHandlers(Xspe::eglantine::bcat::INewlyArrivedEventHolder, functions);
    arrived_event = service_context.CreateEvent("INewlyArrivedEventHolder::ArrivedEvent");
}

INewlyArrivedEventHolder::~INewlyArrivedEventHolder() {
    service_context.CloseEvent(arrived_event);
}

Result INewlyArrivedEventHolder::Get(OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_INFO(Service_BCAT, "called");

    *out_event = &arrived_event->GetReadableEvent();
    R_SUCCEED();
}

}

namespace Service::News {
namespace {

std::string_view ToStringView(std::span<const char> buf) {
    const std::string_view sv{buf.data(), buf.size()};
    const auto nul = sv.find('\0');
    return nul == std::string_view::npos ? sv : sv.substr(0, nul);
}

}

INewsDataService::~INewsDataService() = default;

bool INewsDataService::TryOpen(std::string_view key, std::string_view user) {
    opened_payload.clear();

    if (auto found = NewsStorage::Instance().FindByNewsId(key, user)) {
        opened_payload = std::move(found->payload);
        return true;
    }

    if (!user.empty()) {
        if (auto found = NewsStorage::Instance().FindByNewsId(key)) {
            opened_payload = std::move(found->payload);
            return true;
        }
    }

    const auto list = NewsStorage::Instance().ListAll();
    if (!list.empty()) {
        if (auto found = NewsStorage::Instance().FindByNewsId(ToStringView(list.front().news_id))) {
            opened_payload = std::move(found->payload);
            return true;
        }
    }

    return false;
}

Result INewsDataService::Open(InBuffer<BufferAttr_HipcMapAlias> name) {
    EnsureBuiltinNewsLoaded();

    const auto key = ToStringView({reinterpret_cast<const char*>(name.data()), name.size()});

    if (TryOpen(key, {})) {
        R_SUCCEED();
    }

    R_RETURN(ResultUnknown);
}

Result INewsDataService::OpenWithNewsRecordV1(NewsRecordV1 record) {
    EnsureBuiltinNewsLoaded();

    const auto key = ToStringView(record.news_id);
    const auto user = ToStringView(record.user_id);

    if (TryOpen(key, user)) {
        R_SUCCEED();
    }

    R_RETURN(ResultUnknown);
}

Result INewsDataService::OpenWithNewsRecord(NewsRecord record) {
    EnsureBuiltinNewsLoaded();

    const auto key = ToStringView(record.news_id);
    const auto user = ToStringView(record.user_id);

    if (TryOpen(key, user)) {
        R_SUCCEED();
    }

    R_RETURN(ResultUnknown);
}

Result INewsDataService::Read(Out<u64> out_size, s64 offset,
                              OutBuffer<BufferAttr_HipcMapAlias> out_buffer) {
    const auto off = static_cast<size_t>(std::max<s64>(0, offset));

    if (off >= opened_payload.size()) {
        *out_size = 0;
        R_SUCCEED();
    }

    const size_t len = (std::min)(out_buffer.size(), opened_payload.size() - off);
    std::memcpy(out_buffer.data(), opened_payload.data() + off, len);
    *out_size = len;
    R_SUCCEED();
}

Result INewsDataService::GetSize(Out<s64> out_size) {
    *out_size = static_cast<s64>(opened_payload.size());
    R_SUCCEED();
}

}

namespace Service::News {
namespace {

std::string_view ToStringView(std::span<const u8> buf) {
    if (buf.empty()) return {};
    auto data = reinterpret_cast<const char*>(buf.data());
    return {data, strnlen(data, buf.size())};
}

bool UpdateField(NewsRecord& rec, std::string_view column, s32 value, bool additive) {
    auto apply = [&](s32& field) {
        field = additive ? field + value : value;
        return true;
    };

    if (column == "read") return apply(rec.read);
    if (column == "newly") return apply(rec.newly);
    if (column == "displayed") return apply(rec.displayed);
    if (column == "extra1" || column == "extra_1") return apply(rec.extra1);
    if (column == "extra2" || column == "extra_2") return apply(rec.extra2);

    return column == "priority" || column == "decoration_type" ||
           column == "feedback" || column == "category";
}

}

INewsDatabaseService::~INewsDatabaseService() = default;

Result INewsDatabaseService::Count(Out<s32> out_count, InBuffer<BufferAttr_HipcPointer> where) {
    EnsureBuiltinNewsLoaded();
    *out_count = static_cast<s32>(NewsStorage::Instance().ListAll().size());
    R_SUCCEED();
}

Result INewsDatabaseService::CountWithKey(Out<s32> out_count,
                                          InBuffer<BufferAttr_HipcPointer> key,
                                          InBuffer<BufferAttr_HipcPointer> where) {
    EnsureBuiltinNewsLoaded();
    *out_count = static_cast<s32>(NewsStorage::Instance().ListAll().size());
    R_SUCCEED();
}

Result INewsDatabaseService::UpdateIntegerValue(u32 value,
                                                InBuffer<BufferAttr_HipcPointer> key,
                                                InBuffer<BufferAttr_HipcPointer> where) {
    const auto column = ToStringView(key);
    for (const auto& rec : NewsStorage::Instance().ListAll()) {
        NewsStorage::Instance().UpdateRecord(
            ToStringView(rec.news_id), {},
            [&](NewsRecord& r) { UpdateField(r, column, static_cast<s32>(value), false); });
    }
    R_SUCCEED();
}

Result INewsDatabaseService::UpdateIntegerValueWithAddition(u32 value,
                                                            InBuffer<BufferAttr_HipcPointer> key,
                                                            InBuffer<BufferAttr_HipcPointer> where) {
    const auto column = ToStringView(key);
    const auto where_str = ToStringView(where);

    auto extract_news_id = [](std::string_view w) -> std::string {
        auto pos = w.find("'LA");
        if (pos == std::string_view::npos) return {};
        pos++;
        auto end = w.find("'", pos);
        if (end == std::string_view::npos) return {};
        return std::string(w.substr(pos, end - pos));
    };

    const auto news_id = extract_news_id(where_str);

    if (column == "read" && value > 0 && !news_id.empty()) {
        NewsStorage::Instance().MarkAsRead(news_id);
    } else if (!news_id.empty()) {
        NewsStorage::Instance().UpdateRecord(news_id, {},
            [&](NewsRecord& r) { UpdateField(r, column, static_cast<s32>(value), true); });
    }

    R_SUCCEED();
}

Result INewsDatabaseService::UpdateStringValue(InBuffer<BufferAttr_HipcPointer> key,
                                               InBuffer<BufferAttr_HipcPointer> value,
                                               InBuffer<BufferAttr_HipcPointer> where) {
    LOG_WARNING(Service_BCAT, "(STUBBED) UpdateStringValue");
    R_SUCCEED();
}

Result INewsDatabaseService::GetListV1(Out<s32> out_count,
                                       OutBuffer<BufferAttr_HipcMapAlias> out_buffer,
                                       InBuffer<BufferAttr_HipcPointer> where,
                                       InBuffer<BufferAttr_HipcPointer> order,
                                       s32 offset) {
    EnsureBuiltinNewsLoaded();

    auto record_size = sizeof(NewsRecordV1);

    if (out_buffer.size() < record_size) {
        *out_count = 0;
        R_SUCCEED();
    }

    std::memset(out_buffer.data(), 0, out_buffer.size());

    const auto list = NewsStorage::Instance().ListAll();
    const size_t start = static_cast<size_t>(std::max(0, offset));
    const size_t max_records = out_buffer.size() / record_size;
    const size_t available = start < list.size() ? list.size() - start : 0;
    const size_t count = (std::min)(max_records, available);

    for (size_t i = 0; i < count; ++i) {
        const auto& src = list[start + i];
        NewsRecordV1 dst{};
        std::memcpy(dst.news_id.data(), src.news_id.data(), dst.news_id.size());
        std::memcpy(dst.user_id.data(), src.user_id.data(), dst.user_id.size());
        dst.received_time = src.received_time;
        dst.read = src.read;
        dst.newly = src.newly;
        dst.displayed = src.displayed;
        dst.extra1 = src.extra1;
        std::memcpy(out_buffer.data() + i * record_size, &dst, record_size);
    }

    *out_count = static_cast<s32>(count);
    R_SUCCEED();
}

Result INewsDatabaseService::GetList(Out<s32> out_count,
                                     OutBuffer<BufferAttr_HipcMapAlias> out_buffer,
                                     InBuffer<BufferAttr_HipcPointer> where,
                                     InBuffer<BufferAttr_HipcPointer> order,
                                     s32 offset) {
    EnsureBuiltinNewsLoaded();
    NewsStorage::Instance().ResetOpenCounter();

    auto record_size = sizeof(NewsRecord);

    if (out_buffer.size() < record_size) {
        *out_count = 0;
        R_SUCCEED();
    }

    std::memset(out_buffer.data(), 0, out_buffer.size());

    const auto list = NewsStorage::Instance().ListAll();
    const size_t start = static_cast<size_t>(std::max(0, offset));
    const size_t max_records = out_buffer.size() / record_size;
    const size_t available = start < list.size() ? list.size() - start : 0;
    const size_t count = (std::min)(max_records, available);

    if (count > 0) {
        std::memcpy(out_buffer.data(), list.data() + start, count * record_size);
    }

    *out_count = static_cast<s32>(count);
    R_SUCCEED();
}

}

namespace Service::News {

INewsService::~INewsService() = default;

Result INewsService::PostLocalNews(InBuffer<BufferAttr_HipcAutoSelect> buffer_data) {
    LOG_WARNING(Service_BCAT, "(STUBBED) PostLocalNews size={}", buffer_data.size());
    R_SUCCEED();
}

Result INewsService::GetSubscriptionStatus(Out<u32> out_status,
                                           InBuffer<BufferAttr_HipcPointer> buffer_data) {
    LOG_WARNING(Service_BCAT, "(STUBBED) called, buffer_size={}", buffer_data.size());
    *out_status = 0;
    R_SUCCEED();
}

Result INewsService::IsSystemUpdateRequired(Out<bool> out_is_system_update_required) {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    *out_is_system_update_required = false;
    R_SUCCEED();
}

Result INewsService::RequestAutoSubscription(u64 value) {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    R_SUCCEED();
}

Result INewsService::SetPassphrase(InBuffer<BufferAttr_HipcPointer> buffer_data) {
    LOG_WARNING(Service_BCAT, "(STUBBED) SetPassphrase called size={}", buffer_data.size());
    R_SUCCEED();
}

Result INewsService::GetTopicList(Out<s32> out_count, OutBuffer<BufferAttr_HipcMapAlias> out_topics, s32 filter) {
    constexpr size_t TopicIdSize = 32;
    constexpr auto EdenTopicId = "eden";

    const size_t max_topics = out_topics.size() / TopicIdSize;

    if (max_topics == 0) {
        *out_count = 0;
        R_SUCCEED();
    }

    std::memset(out_topics.data(), 0, out_topics.size());

    std::memcpy(out_topics.data(), EdenTopicId, std::strlen(EdenTopicId));
    *out_count = 1;

    R_SUCCEED();
}

Result INewsService::ClearStorage() {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    NewsStorage::Instance().Clear();
    R_SUCCEED();
}

Result INewsService::ClearSubscriptionStatusAll() {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    R_SUCCEED();
}

Result INewsService::GetNewsDatabaseDump() {
    LOG_WARNING(Service_BCAT, "(STUBBED) called");
    R_SUCCEED();
}

}

namespace Service::News {
namespace {

std::filesystem::path GetReadCachePath() {
    return Common::FS::GetEdenPath(Common::FS::EdenPath::CacheDir) / "news" / "news_read";
}

std::set<std::string> LoadReadIds() {
    std::set<std::string> ids;
    std::ifstream f(GetReadCachePath());
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty()) ids.insert(line);
    }
    return ids;
}

void SaveReadIds(const std::set<std::string>& ids) {
    const auto path = GetReadCachePath();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream f(path);
    for (const auto& id : ids) {
        f << id << '\n';
    }
}

}

NewsStorage& NewsStorage::Instance() {
    static NewsStorage s;
    return s;
}

void NewsStorage::Clear() {
    std::scoped_lock lk{mtx};
    items.clear();
}

void NewsStorage::CopyZ(std::span<char> dst, std::string_view src) {
    std::memset(dst.data(), 0, dst.size());
    std::memcpy(dst.data(), src.data(), (std::min)(dst.size() - 1, src.size()));
}

std::string NewsStorage::MakeKey(std::string_view news_id, std::string_view user_id) {
    return std::string(news_id) + "|" + std::string(user_id);
}

s64 NewsStorage::Now() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

StoredNews& NewsStorage::Upsert(std::string_view news_id, std::string_view user_id,
                                std::string_view topic_id, s64 time, std::vector<u8> payload) {
    std::scoped_lock lk{mtx};

    const auto key = MakeKey(news_id, user_id);
    auto it = items.find(key);
    const bool exists = it != items.end();

    const auto read_ids = LoadReadIds();
    const bool was_read = read_ids.contains(std::string(news_id));

    NewsRecord rec{};
    CopyZ(rec.news_id, news_id);
    CopyZ(rec.user_id, user_id);
    CopyZ(rec.topic_id, topic_id.empty() ? "nx_notice" : topic_id);

    rec.received_time = exists ? it->second.record.received_time : (time ? time : Now());
    rec.read = was_read ? 1 : (exists ? it->second.record.read : 0);
    rec.newly = was_read ? 0 : 1;
    rec.displayed = exists ? it->second.record.displayed : 0;
    rec.extra1 = exists ? it->second.record.extra1 : 0;
    rec.extra2 = exists ? it->second.record.extra2 : 0;

    auto& entry = items[key];
    entry.record = rec;
    entry.payload = std::move(payload);
    return entry;
}

StoredNews& NewsStorage::UpsertRaw(const GithubNewsMeta& meta, std::vector<u8> payload) {
    return Upsert(meta.news_id, "", meta.topic_id, static_cast<s64>(meta.published_at), std::move(payload));
}

std::vector<NewsRecord> NewsStorage::ListAll() const {
    std::scoped_lock lk{mtx};

    std::vector<NewsRecord> out;
    out.reserve(items.size());
    for (const auto& [_, v] : items) {
        out.push_back(v.record);
    }

    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.received_time > b.received_time;
    });
    return out;
}

std::optional<StoredNews> NewsStorage::FindByNewsId(std::string_view news_id,
                                                    std::string_view user_id) const {
    std::scoped_lock lk{mtx};

    if (auto it = items.find(MakeKey(news_id, user_id)); it != items.end()) {
        return it->second;
    }
    if (!user_id.empty()) {
        if (auto it = items.find(MakeKey(news_id, "")); it != items.end()) {
            return it->second;
        }
    }
    return std::nullopt;
}

bool NewsStorage::UpdateRecord(std::string_view news_id, std::string_view user_id,
                               const std::function<void(NewsRecord&)>& updater) {
    std::scoped_lock lk{mtx};

    if (auto it = items.find(MakeKey(news_id, user_id)); it != items.end()) {
        updater(it->second.record);
        return true;
    }
    return false;
}

void NewsStorage::MarkAsRead(std::string_view news_id) {
    std::scoped_lock lk{mtx};
    for (auto& [_, entry] : items) {
        if (std::string_view(entry.record.news_id.data()) == news_id) {
            entry.record.read = 1;
            entry.record.newly = 0;
            break;
        }
    }
    auto ids = LoadReadIds();
    ids.insert(std::string(news_id));
    SaveReadIds(ids);
}

size_t NewsStorage::GetAndIncrementOpenCounter() {
    std::scoped_lock lk{mtx};
    return open_counter++;
}

void NewsStorage::ResetOpenCounter() {
    std::scoped_lock lk{mtx};
    open_counter = 0;
}


}

namespace Service::News {

IOverwriteEventHolder::IOverwriteEventHolder(Core::System& system_)
    : ServiceFramework{system_, "IOverwriteEventHolder"}, service_context{system_,
                                                                          "IOverwriteEventHolder"} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&IOverwriteEventHolder::Get>},
    };
    // clang-format on

    RegisterHandlers(Xspe::eglantine::bcat::IOverwriteEventHolder, functions);
    overwrite_event = service_context.CreateEvent("IOverwriteEventHolder::OverwriteEvent");
}

IOverwriteEventHolder::~IOverwriteEventHolder() {
    service_context.CloseEvent(overwrite_event);
}

Result IOverwriteEventHolder::Get(OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_INFO(Service_BCAT, "called");

    *out_event = &overwrite_event->GetReadableEvent();
    R_SUCCEED();
}

}

namespace Service::News {

IServiceCreator::~IServiceCreator() = default;

Result IServiceCreator::CreateNewsService(OutInterface<INewsService> out_interface) {
    LOG_INFO(Service_BCAT, "called");
    *out_interface = std::make_shared<INewsService>(system);
    R_SUCCEED();
}

Result IServiceCreator::CreateNewlyArrivedEventHolder(
    OutInterface<INewlyArrivedEventHolder> out_interface) {
    LOG_INFO(Service_BCAT, "called");
    *out_interface = std::make_shared<INewlyArrivedEventHolder>(system);
    R_SUCCEED();
}

Result IServiceCreator::CreateNewsDataService(OutInterface<INewsDataService> out_interface) {
    LOG_INFO(Service_BCAT, "called");
    *out_interface = std::make_shared<INewsDataService>(system);
    R_SUCCEED();
}

Result IServiceCreator::CreateNewsDatabaseService(
    OutInterface<INewsDatabaseService> out_interface) {
    LOG_INFO(Service_BCAT, "called");
    *out_interface = std::make_shared<INewsDatabaseService>(system);
    R_SUCCEED();
}

Result IServiceCreator::CreateOverwriteEventHolder(
    OutInterface<IOverwriteEventHolder> out_interface) {
    LOG_INFO(Service_BCAT, "called");
    *out_interface = std::make_shared<IOverwriteEventHolder>(system);
    R_SUCCEED();
}

}

namespace Service::BCAT {

std::unique_ptr<BcatBackend> CreateBackendFromSettings([[maybe_unused]] Core::System& system,
                                                       DirectoryGetter getter) {
    return std::make_unique<NullBcatBackend>(std::move(getter));
}

IServiceCreator::IServiceCreator(Core::System& system_, const char* name_)
    : ServiceFramework{system_, name_}, fsc{system.GetFileSystemController()} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&IServiceCreator::CreateBcatService>},
        {1, D<&IServiceCreator::CreateDeliveryCacheStorageService>},
        {2, D<&IServiceCreator::CreateDeliveryCacheStorageServiceWithApplicationId>},
    };
    // clang-format on

    RegisterHandlers(Xspe::nn::bcat::detail::ipc::IServiceCreator, functions);

    backend =
        CreateBackendFromSettings(system_, [this](u64 tid) { return fsc.GetBCATDirectory(tid); });
}

IServiceCreator::~IServiceCreator() = default;

Result IServiceCreator::CreateBcatService(ClientProcessId process_id,
                                          OutInterface<IBcatService> out_interface) {
    LOG_INFO(Service_BCAT, "called, process_id={}", process_id.pid);
    *out_interface =
        std::make_shared<IBcatService>(system, *backend, system.ResolveCallerProgramId(*process_id));
    R_SUCCEED();
}

Result IServiceCreator::CreateDeliveryCacheStorageService(
    ClientProcessId process_id, OutInterface<IDeliveryCacheStorageService> out_interface) {
    LOG_INFO(Service_BCAT, "called, process_id={}", process_id.pid);

    const auto title_id = system.ResolveCallerProgramId(*process_id);
    *out_interface =
        std::make_shared<IDeliveryCacheStorageService>(system, fsc.GetBCATDirectory(title_id));
    R_SUCCEED();
}

Result IServiceCreator::CreateDeliveryCacheStorageServiceWithApplicationId(
    u64 application_id, OutInterface<IDeliveryCacheStorageService> out_interface) {
    LOG_DEBUG(Service_BCAT, "called, application_id={:016X}", application_id);
    *out_interface = std::make_shared<IDeliveryCacheStorageService>(
        system, fsc.GetBCATDirectory(application_id));
    R_SUCCEED();
}

}

#include "core/hle/service/bcat_ctors.inc"
