// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <array>
#include <cctype>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/container/unordered_map.h"
#include "common/net/net.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/file_sys/vfs/vfs_types.h"
#include "core/hle/result.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/service.h"

namespace Service::BCAT {

using DirectoryName = std::array<char, 0x20>;
using FileName = std::array<char, 0x20>;
using BcatDigest = std::array<u8, 0x10>;
using Passphrase = std::array<u8, 0x20>;
using DirectoryGetter = std::function<FileSys::VirtualDir(u64)>;

enum class SyncType {
    Normal,
    Directory,
    Count,
};

enum class DeliveryCacheProgressStatus : s32 {
    None = 0x0,
    Queued = 0x1,
    Connecting = 0x2,
    ProcessingDataList = 0x3,
    Downloading = 0x4,
    Committing = 0x5,
    Done = 0x9,
};

struct DeliveryCacheDirectoryEntry {
    FileName name;
    u64 size;
    BcatDigest digest;
};

struct TitleIDVersion {
    u64 title_id;
    u64 build_id;
};

struct DeliveryCacheProgressImpl {
    DeliveryCacheProgressStatus status;
    Result result;
    DirectoryName current_directory;
    FileName current_file;
    s64 current_downloaded_bytes;
    s64 current_total_bytes;
    s64 total_downloaded_bytes;
    s64 total_bytes;
    INSERT_PADDING_BYTES_NOINIT(
        0x198);
};
static_assert(sizeof(DeliveryCacheProgressImpl) == 0x200,
              "DeliveryCacheProgressImpl has incorrect size.");
static_assert((std::is_trivially_default_constructible_v<DeliveryCacheProgressImpl> &&
               std::is_trivially_copyable_v<DeliveryCacheProgressImpl>),
              "DeliveryCacheProgressImpl type must be trivially copyable.");

}

namespace Core {
class System;
}

namespace Kernel {
class KernelCore;
class KEvent;
class KReadableEvent;
}

namespace Service::BCAT {

class ProgressServiceBackend {
    friend class IBcatService;

public:
    ~ProgressServiceBackend();

    void SetTotalSize(Kernel::KernelCore& kernel, u64 size);

    void StartConnecting(Kernel::KernelCore& kernel);
    void StartProcessingDataList(Kernel::KernelCore& kernel);

    void StartDownloadingFile(Kernel::KernelCore& kernel, std::string_view dir_name, std::string_view file_name, u64 file_size);
    void UpdateFileProgress(Kernel::KernelCore& kernel, u64 downloaded);
    void FinishDownloadingFile(Kernel::KernelCore& kernel);

    void CommitDirectory(Kernel::KernelCore& kernel, std::string_view dir_name);

    void FinishDownload(Kernel::KernelCore& kernel, Result result);

private:
    explicit ProgressServiceBackend(Core::System& system, std::string_view event_name);

    Kernel::KReadableEvent& GetEvent();
    DeliveryCacheProgressImpl& GetImpl();

    void SignalUpdate(Kernel::KernelCore& kernel);

    KernelHelpers::ServiceContext service_context;

    DeliveryCacheProgressImpl impl{};
    Kernel::KEvent* update_event;
};

class BcatBackend {
public:
    explicit BcatBackend(DirectoryGetter getter);
    virtual ~BcatBackend();
    virtual bool Synchronize(Kernel::KernelCore& kernel, TitleIDVersion title, ProgressServiceBackend& progress) = 0;
    virtual bool SynchronizeDirectory(Kernel::KernelCore& kernel, TitleIDVersion title, std::string name, ProgressServiceBackend& progress) = 0;
    virtual bool Clear(Kernel::KernelCore& kernel, u64 title_id) = 0;
    virtual void SetPassphrase(Kernel::KernelCore& kernel, u64 title_id, const Passphrase& passphrase) = 0;
    virtual std::optional<std::vector<u8>> GetLaunchParameter(Kernel::KernelCore& kernel, TitleIDVersion title) = 0;
protected:
    DirectoryGetter dir_getter;
};

class NullBcatBackend : public BcatBackend {
public:
    explicit NullBcatBackend(DirectoryGetter getter);
    ~NullBcatBackend() override;

    bool Synchronize(Kernel::KernelCore& kernel, TitleIDVersion title, ProgressServiceBackend& progress) override;
    bool SynchronizeDirectory(Kernel::KernelCore& kernel, TitleIDVersion title, std::string name, ProgressServiceBackend& progress) override;
    bool Clear(Kernel::KernelCore& kernel, u64 title_id) override;
    void SetPassphrase(Kernel::KernelCore& kernel, u64 title_id, const Passphrase& passphrase) override;
    std::optional<std::vector<u8>> GetLaunchParameter(Kernel::KernelCore& kernel, TitleIDVersion title) override;
};

std::unique_ptr<BcatBackend> CreateBackendFromSettings(Core::System& system, DirectoryGetter getter);

}

namespace Core {
class System;
}

namespace Service::BCAT {

void LoopProcess(Core::System& system);

}

namespace Service::BCAT {

#include "core/hle/results/bcat.inc"

}

namespace Core {
class System;
}

namespace Service::BCAT {
class BcatBackend;
class IDeliveryCacheStorageService;
class IDeliveryCacheProgressService;

class IBcatService final : public ServiceFramework<IBcatService> {
public:
    explicit IBcatService(Core::System& system_, BcatBackend& backend_, u64 program_id_);
    ~IBcatService() override;

private:
    Result RequestSyncDeliveryCache(OutInterface<IDeliveryCacheProgressService> out_interface);

    Result RequestSyncDeliveryCacheWithDirectoryName(
        const DirectoryName& name, OutInterface<IDeliveryCacheProgressService> out_interface);

    Result SetPassphrase(u64 application_id, InBuffer<BufferAttr_HipcPointer> passphrase_buffer);

    Result RegisterSystemApplicationDeliveryTasks();

    Result ClearDeliveryCacheStorage(u64 application_id);

private:
    ProgressServiceBackend& GetProgressBackend(SyncType type);
    const ProgressServiceBackend& GetProgressBackend(SyncType type) const;

    BcatBackend& backend;
    u64 program_id;
    std::array<ProgressServiceBackend, static_cast<size_t>(SyncType::Count)> progress;
};

}

namespace Service::BCAT {

constexpr Result VerifyNameValidInternal(std::array<char, 0x20> name, char match_char) {
    const auto null_chars = std::count(name.begin(), name.end(), 0);
    const auto bad_chars = std::count_if(name.begin(), name.end(), [match_char](char c) {
        return !std::isalnum(static_cast<u8>(c)) && c != '_' && c != match_char && c != '\0';
    });
    if (null_chars == 0x20 || null_chars == 0 || bad_chars != 0 || name[0x1F] != '\0') {
        LOG_ERROR(Service_BCAT, "Name passed was invalid!");
        return ResultInvalidArgument;
    }

    return ResultSuccess;
}

constexpr Result VerifyNameValidDir(DirectoryName name) {
    return VerifyNameValidInternal(name, '-');
}

constexpr Result VerifyNameValidFile(FileName name) {
    return VerifyNameValidInternal(name, '.');
}

}

namespace Core {
class System;
}

namespace Service::BCAT {

class IDeliveryCacheDirectoryService final
    : public ServiceFramework<IDeliveryCacheDirectoryService> {
public:
    explicit IDeliveryCacheDirectoryService(Core::System& system_, FileSys::VirtualDir root_);
    ~IDeliveryCacheDirectoryService() override;

private:
    Result Open(const DirectoryName& dir_name_raw);
    Result Read(Out<s32> out_count,
                OutArray<DeliveryCacheDirectoryEntry, BufferAttr_HipcMapAlias> out_buffer);
    Result GetCount(Out<s32> out_count);

    FileSys::VirtualDir root;
    FileSys::VirtualDir current_dir;
};

}

namespace Core {
class System;
}

namespace Service::BCAT {

class IDeliveryCacheFileService final : public ServiceFramework<IDeliveryCacheFileService> {
public:
    explicit IDeliveryCacheFileService(Core::System& system_, FileSys::VirtualDir root_);
    ~IDeliveryCacheFileService() override;

private:
    Result Open(const DirectoryName& dir_name_raw, const FileName& file_name_raw);
    Result Read(Out<u64> out_buffer_size, u64 offset,
                OutBuffer<BufferAttr_HipcMapAlias> out_buffer);
    Result GetSize(Out<u64> out_size);
    Result GetDigest(Out<BcatDigest> out_digest);

    FileSys::VirtualDir root;
    FileSys::VirtualFile current_file;
};

}

namespace Core {
class System;
}

namespace Kernel {
class KEvent;
class KReadableEvent;
}

namespace Service::BCAT {
struct DeliveryCacheProgressImpl;

class IDeliveryCacheProgressService final : public ServiceFramework<IDeliveryCacheProgressService> {
public:
    explicit IDeliveryCacheProgressService(Core::System& system_, Kernel::KReadableEvent& event_,
                                           const DeliveryCacheProgressImpl& impl_);
    ~IDeliveryCacheProgressService() override;

private:
    Result GetEvent(OutCopyHandle<Kernel::KReadableEvent> out_event);
    Result GetImpl(OutLargeData<DeliveryCacheProgressImpl, BufferAttr_HipcPointer> out_impl);

    Kernel::KReadableEvent& event;
    const DeliveryCacheProgressImpl& impl;
};

}

namespace Core {
class System;
}

namespace Service::BCAT {
class IDeliveryCacheFileService;
class IDeliveryCacheDirectoryService;

class IDeliveryCacheStorageService final : public ServiceFramework<IDeliveryCacheStorageService> {
public:
    explicit IDeliveryCacheStorageService(Core::System& system_, FileSys::VirtualDir root_);
    ~IDeliveryCacheStorageService() override;

private:
    Result CreateFileService(OutInterface<IDeliveryCacheFileService> out_interface);
    Result CreateDirectoryService(OutInterface<IDeliveryCacheDirectoryService> out_interface);
    Result EnumerateDeliveryCacheDirectory(
        Out<s32> out_directory_count,
        OutArray<DirectoryName, BufferAttr_HipcMapAlias> out_directories);

    FileSys::VirtualDir root;
    std::vector<DirectoryName> entries;
    std::size_t next_read_index = 0;
};

}

namespace Service::News {

void EnsureBuiltinNewsLoaded();

    std::vector<u8> BuildMsgpack(std::string_view title, std::string_view body,
                                 std::string_view topic_name,
                                 u64 published_at,
                                 u64 pickup_limit,
                                 u32 priority,
                                 const std::vector<std::string>& languages,
                                 const std::string& author_name,
                                 const std::vector<std::pair<std::string, std::string>>& assets,
                                 const std::string& html_url,
                                 std::optional<u32> override_news_id = std::nullopt);

}

namespace Service::News {

[[nodiscard]] std::string SanitizeMarkdown(std::string_view markdown);
[[nodiscard]] std::vector<Common::Net::Release> ParseNewsReleases(std::string_view body);
[[nodiscard]] std::optional<std::string> FetchNewsReleases();
void StartNewsRefresh(void (*refresh)());

}

namespace Service::News {

struct NewsStruct {
    struct Version {
        u64 format{};
        u64 semantics{};
    };

    struct Subject {
        u64 caption{};
        std::string text;
    };

    struct Footer {
        std::string text;
    };

    struct Body {
        std::string text;
        u64 main_image_height{};
        std::string movie_url;
        std::vector<u8> main_image;
    };

    struct More {
        struct Browser {
            std::string url;
            std::string text;
            bool present{};
        } browser;
        bool has_browser{};
    };

    Version version;
    u64 news_id{};
    u64 published_at{};
    u64 pickup_limit{};
    u64 priority{};
    u64 deletion_priority{};
    std::string language;
    std::vector<std::string> supported_languages;
    std::string display_type;
    std::string topic_id;
    u64 no_photography{};
    u64 surprise{};
    u64 bashotorya{};
    u64 movie{};
    Subject subject;
    std::string topic_name;
    std::vector<u8> list_image;
    Footer footer;
    std::string allow_domains;
    More more;
    Body body;
    std::string contents_descriptors;
    std::string interactive_elements;
};

class MsgPack {
public:
    class Writer {
    public:
        void WriteFixMap(size_t count);
        void WriteMap32(size_t count);
        void WriteKey(std::string_view key);
        void WriteString(std::string_view value);
        void WriteInt64(s64 value);
        void WriteUInt(u64 value);
        void WriteNil();
        void WriteFixArray(size_t count);
        void WriteBinary(const std::vector<u8>& data);
        void WriteBool(bool value);

        std::vector<u8> Take();
        const std::vector<u8>& Buffer() const { return out; }
        void Clear() { out.clear(); }

    private:
        void WriteBytes(std::span<const u8> bytes);

        std::vector<u8> out;
    };

    class Reader {
    public:
        explicit Reader(std::span<const u8> buffer);

        template <typename T>
        bool Read(T& out) {
            if constexpr (std::is_same_v<T, NewsStruct>) {
                return ReadNewsStruct(out);
            } else {
                static_assert(sizeof(T) == 0, "Unsupported MsgPack::Reader::Read type");
            }
        }

        bool SkipValue();
        bool SkipAll();

        bool ReadMapHeader(size_t& count);
        bool ReadArrayHeader(size_t& count);
        bool ReadUInt(u64& value);
        bool ReadInt(s64& value);
        bool ReadBool(bool& value);
        bool ReadString(std::string& value);
        bool ReadBinary(std::vector<u8>& value);

        bool End() const { return offset >= data.size(); }
        std::string_view Error() const { return error; }

    private:
        bool Fail(const char* msg);
        bool Ensure(size_t n) const;
        u8 Peek() const;
        u8 ReadByte();
        bool ReadSize(size_t byte_count, size_t& out_size);
        bool SkipBytes(size_t n);
        bool SkipContainer(size_t count, bool map_mode);
        bool ReadNewsStruct(NewsStruct& out);
        bool ReadNewsVersion(NewsStruct::Version& out);
        bool ReadNewsSubject(NewsStruct::Subject& out);
        bool ReadNewsFooter(NewsStruct::Footer& out);
        bool ReadNewsBody(NewsStruct::Body& out);
        bool ReadNewsMore(NewsStruct::More& out);
        bool ReadNewsBrowser(NewsStruct::More::Browser& out);
        bool ReadStringArray(std::vector<std::string>& out);
        bool ReadBinaryCompat(std::vector<u8>& out);
        bool ReadByteArray(std::vector<u8>& out);

        std::span<const u8> data;
        size_t offset{0};
        std::string error;
    };
};

}

namespace Core {
class System;
}

namespace Kernel {
class KEvent;
class KReadableEvent;
}

namespace Service::News {

class INewlyArrivedEventHolder final : public ServiceFramework<INewlyArrivedEventHolder> {
public:
    explicit INewlyArrivedEventHolder(Core::System& system_);
    ~INewlyArrivedEventHolder() override;

private:
    Result Get(OutCopyHandle<Kernel::KReadableEvent> out_event);

    Kernel::KEvent* arrived_event;
    KernelHelpers::ServiceContext service_context;
};

}

namespace Service::News {

struct GithubNewsMeta {
    std::string news_id;
    std::string topic_id;
    u64 published_at{};
    u64 pickup_limit{};
    u64 essential_pickup_limit{};
    u64 expire_at{};
    u32 priority{};
    u32 deletion_priority{100};
    u32 decoration_type{1};
    u32 opted_in{1};
    u32 essential_pickup_limit_flag{1};
    u32 category{};
    u32 language_mask{1};
};

struct NewsRecordV1 {
    std::array<char, 24> news_id{};
    std::array<char, 24> user_id{};
    s64 received_time{};
    s32 read{};
    s32 newly{};
    s32 displayed{};
    s32 extra1{};
};
static_assert(sizeof(NewsRecordV1) == 72);

struct NewsRecord {
    std::array<char, 24> news_id{};
    std::array<char, 24> user_id{};
    std::array<char, 32> topic_id{};
    s64 received_time{};
    std::array<u8, 12> _pad1{};
    s32 read{};
    s32 newly{};
    s32 displayed{};
    std::array<u8, 8> _pad2{};
    s32 extra1{};
    s32 extra2{};
};
static_assert(sizeof(NewsRecord) == 128);

struct StoredNews {
    NewsRecord record{};
    std::vector<u8> payload;
};

class NewsStorage {
public:
    static NewsStorage& Instance();

    void Clear();
    StoredNews& Upsert(std::string_view news_id, std::string_view user_id,
                       std::string_view topic_id, s64 time, std::vector<u8> payload);
    StoredNews& UpsertRaw(const GithubNewsMeta& meta, std::vector<u8> payload);

    std::vector<NewsRecord> ListAll() const;
    std::optional<StoredNews> FindByNewsId(std::string_view news_id,
                                           std::string_view user_id = {}) const;
    bool UpdateRecord(std::string_view news_id, std::string_view user_id,
                      const std::function<void(NewsRecord&)>& updater);
    void MarkAsRead(std::string_view news_id);

    size_t GetAndIncrementOpenCounter();
    void ResetOpenCounter();

private:
    NewsStorage() = default;

    static std::string MakeKey(std::string_view news_id, std::string_view user_id);
    static void CopyZ(std::span<char> dst, std::string_view src);
    static s64 Now();

    mutable std::mutex mtx;
    ::Common::unordered_map<std::string, StoredNews> items;
    size_t open_counter{};
};

}

namespace Core {
class System;
}

namespace Service::News {

class INewsDataService final : public ServiceFramework<INewsDataService> {
public:
    explicit INewsDataService(Core::System& system_);
    ~INewsDataService() override;

private:
    bool TryOpen(std::string_view key, std::string_view user);

    Result Open(InBuffer<BufferAttr_HipcMapAlias> name);
    Result OpenWithNewsRecordV1(NewsRecordV1 record_buffer);
    Result OpenWithNewsRecord(NewsRecord record_buffer);
    Result Read(Out<u64> out_size, s64 offset, OutBuffer<BufferAttr_HipcMapAlias> out_buffer);
    Result GetSize(Out<s64> out_size);

    std::vector<u8> opened_payload;
};

}

namespace Core {
class System;
}

namespace Service::News {

class INewsDatabaseService final : public ServiceFramework<INewsDatabaseService> {
public:
    explicit INewsDatabaseService(Core::System& system_);
    ~INewsDatabaseService() override;

private:
    Result Count(Out<s32> out_count, InBuffer<BufferAttr_HipcPointer> buffer_data);

    Result CountWithKey(Out<s32> out_count, InBuffer<BufferAttr_HipcPointer> key,
                        InBuffer<BufferAttr_HipcPointer> where);

    Result UpdateIntegerValue(u32 value, InBuffer<BufferAttr_HipcPointer> key,
                              InBuffer<BufferAttr_HipcPointer> where);

    Result UpdateIntegerValueWithAddition(u32 value, InBuffer<BufferAttr_HipcPointer> buffer_data_1,
                                          InBuffer<BufferAttr_HipcPointer> buffer_data_2);

    Result UpdateStringValue(InBuffer<BufferAttr_HipcPointer> key,
                             InBuffer<BufferAttr_HipcPointer> value,
                             InBuffer<BufferAttr_HipcPointer> where);

    Result GetListV1(Out<s32> out_count,
                     OutBuffer<BufferAttr_HipcMapAlias> out_buffer_data,
                     InBuffer<BufferAttr_HipcPointer> where_phrase,
                     InBuffer<BufferAttr_HipcPointer> order_by_phrase,
                     s32 offset);

    Result GetList(Out<s32> out_count,
                   OutBuffer<BufferAttr_HipcMapAlias> out_buffer_data,
                   InBuffer<BufferAttr_HipcPointer> where_phrase,
                   InBuffer<BufferAttr_HipcPointer> order_by_phrase,
                   s32 offset);
};

}

namespace Core {
class System;
}

namespace Service::News {

class INewsService final : public ServiceFramework<INewsService> {
public:
    explicit INewsService(Core::System& system_);
    ~INewsService() override;

private:
    Result PostLocalNews(InBuffer<BufferAttr_HipcAutoSelect> buffer_data);

    Result SetPassphrase(InBuffer<BufferAttr_HipcPointer> buffer_data);

    Result GetSubscriptionStatus(Out<u32> out_status, InBuffer<BufferAttr_HipcPointer> buffer_data);

    Result GetTopicList(Out<s32> out_count, OutBuffer<BufferAttr_HipcMapAlias> out_topics, s32 filter);

    Result IsSystemUpdateRequired(Out<bool> out_is_system_update_required);

    Result RequestAutoSubscription(u64 value);

    Result ClearStorage();

    Result ClearSubscriptionStatusAll();

    Result GetNewsDatabaseDump();
};

}

namespace Core {
class System;
}

namespace Kernel {
class KEvent;
class KReadableEvent;
}

namespace Service::News {

class IOverwriteEventHolder final : public ServiceFramework<IOverwriteEventHolder> {
public:
    explicit IOverwriteEventHolder(Core::System& system_);
    ~IOverwriteEventHolder() override;

private:
    Result Get(OutCopyHandle<Kernel::KReadableEvent> out_event);

    Kernel::KEvent* overwrite_event;
    KernelHelpers::ServiceContext service_context;
};

}

namespace Core {
class System;
}

namespace Service::News {
class INewsService;
class INewlyArrivedEventHolder;
class INewsDataService;
class INewsDatabaseService;
class IOverwriteEventHolder;

class IServiceCreator final : public ServiceFramework<IServiceCreator> {
public:
    explicit IServiceCreator(Core::System& system_, u32 permissions_, const char* name_);
    ~IServiceCreator() override;

private:
    Result CreateNewsService(OutInterface<INewsService> out_interface);
    Result CreateNewlyArrivedEventHolder(OutInterface<INewlyArrivedEventHolder> out_interface);
    Result CreateNewsDataService(OutInterface<INewsDataService> out_interface);
    Result CreateNewsDatabaseService(OutInterface<INewsDatabaseService> out_interface);
    Result CreateOverwriteEventHolder(OutInterface<IOverwriteEventHolder> out_interface);

    u32 permissions;
};

}

namespace Core {
class System;
}

namespace Service::FileSystem {
class FileSystemController;
}

namespace Service::BCAT {
class BcatBackend;
class IBcatService;
class IDeliveryCacheStorageService;

class IServiceCreator final : public ServiceFramework<IServiceCreator> {
public:
    explicit IServiceCreator(Core::System& system_, const char* name_);
    ~IServiceCreator() override;

private:
    Result CreateBcatService(ClientProcessId process_id, OutInterface<IBcatService> out_interface);

    Result CreateDeliveryCacheStorageService(
        ClientProcessId process_id, OutInterface<IDeliveryCacheStorageService> out_interface);

    Result CreateDeliveryCacheStorageServiceWithApplicationId(
        u64 application_id, OutInterface<IDeliveryCacheStorageService> out_interface);

    std::unique_ptr<BcatBackend> backend;
    Service::FileSystem::FileSystemController& fsc;
};

}
