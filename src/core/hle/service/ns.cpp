// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <boost/container/static_vector.hpp>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "common/alignment.h"
#include "common/assert.h"
#include "common/common_funcs.h"
#include "common/common_types.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/stb.h"
#include "common/swap.h"
#include "common/uuid.h"
#include "core/core.h"
#include "core/file_sys/content_archive.h"
#include "core/file_sys/control_metadata.h"
#include "core/file_sys/nca_metadata.h"
#include "core/file_sys/patch_manager.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/romfs.h"
#include "core/file_sys/system_archive.h"
#include "core/file_sys/vfs/vfs.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_shared_memory.h"
#include "core/hle/kernel/k_transfer_memory.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/svc_results.h"
#include "core/hle/result.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/filesystem_types.h"
#include "core/hle/service/hle_ipc.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/ns.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/set.h"
#include "core/hle/service/xspe/eglantine.h"
#include "core/hle/service/xspe/nim.h"
#include "core/hle/service/xspe/ns.h"
#include "core/hle/service/xspe/pdm.h"
#include "core/hle/service/xspe/pl.h"
#include "core/launch_timestamp_cache.h"
#include "core/memory.h"
#include "frontend_common/firmware_manager.h"
#include "frontend_common/play_time_manager.h"

namespace Service::NS {

class INotifyService final : public ServiceFramework<INotifyService> {
public:
    explicit INotifyService(Core::System& system_);
};

class IVulnerabilityManagerInterface final
    : public ServiceFramework<IVulnerabilityManagerInterface> {
public:
    explicit IVulnerabilityManagerInterface(Core::System& system_);
    ~IVulnerabilityManagerInterface() override = default;

    Result NeedsUpdateVulnerability(Out<bool> out_needs_update_vulnerability) {
        LOG_WARNING(Service_NS, "(STUBBED)");
        *out_needs_update_vulnerability = false;
        R_SUCCEED();
    }

    Result GetSafeSystemVersionCheckInfo(Out<std::array<u8, 0x20>> out_system_version_check_info) {
        LOG_WARNING(Service_NS, "(STUBBED)");
        *out_system_version_check_info = {};
        R_SUCCEED();
    }

    Result ResetSafeSystemVersionCheckInfo() {
        LOG_WARNING(Service_NS, "(STUBBED)");
        R_SUCCEED();
    }
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("ns:am2", std::make_shared<IServiceGetterInterface>(system, "ns:am2"), 5);
    server_manager->RegisterNamedService("ns:ec", std::make_shared<IServiceGetterInterface>(system, "ns:ec"), 5);
    server_manager->RegisterNamedService("ns:rid", std::make_shared<IServiceGetterInterface>(system, "ns:rid"), 5);
    server_manager->RegisterNamedService("ns:rt", std::make_shared<IServiceGetterInterface>(system, "ns:rt"), 5);
    server_manager->RegisterNamedService("ns:web", std::make_shared<IServiceGetterInterface>(system, "ns:web"), 5);
    server_manager->RegisterNamedService("ns:ro", std::make_shared<IServiceGetterInterface>(system, "ns:ro"), 5);

    server_manager->RegisterNamedService("ns:dev", std::make_shared<IDevelopInterface>(system), 5);
    server_manager->RegisterNamedService("ns:su", std::make_shared<ISystemUpdateInterface>(system), 5);
    server_manager->RegisterNamedService("ns:vm", std::make_shared<IVulnerabilityManagerInterface>(system), 5);
    server_manager->RegisterNamedService("pdm:ntfy", std::make_shared<INotifyService>(system));
    server_manager->RegisterNamedService("pdm:qry", std::make_shared<IQueryService>(system));

    server_manager->RegisterNamedService("pl:s", std::make_shared<IPlatformServiceManager>(system, "pl:s"));
    server_manager->RegisterNamedService("pl:u", std::make_shared<IPlatformServiceManager>(system, "pl:u"));
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::NS {

IAccountProxyInterface::~IAccountProxyInterface() = default;

}

namespace Service::NS {

IApplicationManagerInterface::IApplicationManagerInterface(Core::System& system_)
    : ServiceFramework{system_, "IApplicationManagerInterface"},
      service_context{system, "IApplicationManagerInterface"},
      record_update_system_event{service_context}, sd_card_mount_status_event{service_context},
      gamecard_update_detection_event{service_context},
      gamecard_mount_status_event{service_context}, gamecard_mount_failure_event{service_context},
      gamecard_waken_ready_event{service_context}, unknown_event{service_context} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&IApplicationManagerInterface::ListApplicationRecord>},
        {2, D<&IApplicationManagerInterface::GetApplicationRecordUpdateSystemEvent>},
        {4, D<&IApplicationManagerInterface::DeleteApplicationEntity>},
        {5, D<&IApplicationManagerInterface::DeleteApplicationCompletely>},
        {16, &IApplicationManagerInterface::PushApplicationRecord},
        {38, D<&IApplicationManagerInterface::CheckApplicationLaunchVersion>},
        {40, D<&IApplicationManagerInterface::GetApplicationLogoData>},
        {43, D<&IApplicationManagerInterface::CheckSdCardMountStatus>},
        {44, D<&IApplicationManagerInterface::GetSdCardMountStatusChangedEvent>},
        {47, D<&IApplicationManagerInterface::GetTotalSpaceSize>},
        {48, D<&IApplicationManagerInterface::GetFreeSpaceSize>},
        {52, D<&IApplicationManagerInterface::GetGameCardUpdateDetectionEvent>},
        {55, D<&IApplicationManagerInterface::GetApplicationDesiredLanguage>},
        {59, D<&IApplicationManagerInterface::ConvertApplicationLanguageToLanguageCode>},
        {70, D<&IApplicationManagerInterface::ResumeAll>},
        {71, D<&IApplicationManagerInterface::GetStorageSize>},
        {221, D<&IApplicationManagerInterface::UnregisterNetworkServiceAccountWithUserSaveDataDeletion>},
        {400, D<&IApplicationManagerInterface::GetApplicationControlData>},
        {407, &IApplicationManagerInterface::ListApplicationTitle},
        {408, &IApplicationManagerInterface::ListApplicationIcon},
        {419, D<&IApplicationManagerInterface::RequestDownloadApplicationControlDataInBackground>},
        {505, D<&IApplicationManagerInterface::GetGameCardMountFailureEvent>},
        {511, D<&IApplicationManagerInterface::GetGameCardWakenReadyEvent>},
        {512, D<&IApplicationManagerInterface::IsGameCardApplicationRunning>},
        {904, D<&IApplicationManagerInterface::TouchApplication>},
        {906, D<&IApplicationManagerInterface::IsApplicationUpdateRequested>},
        {936, D<&IApplicationManagerInterface::Unknown936>},
        {1300, D<&IApplicationManagerInterface::IsAnyApplicationEntityInstalled>},
        {1701, D<&IApplicationManagerInterface::GetApplicationViewDeprecated>},
        {1704, D<&IApplicationManagerInterface::GetApplicationViewWithPromotionInfo>},
        {1706, D<&IApplicationManagerInterface::GetApplicationView>},
        {2050, D<&IApplicationManagerInterface::GetApplicationRightsOnClient>},
        {2100, D<&IApplicationManagerInterface::GetApplicationTerminateResult>},
        {2520, D<&IApplicationManagerInterface::IsQualificationTransitionSupportedByProcessId>},
        {3250, D<&IApplicationManagerInterface::Unknown3250>},
        {3251, D<&IApplicationManagerInterface::Unknown3251>},
        {3254, D<&IApplicationManagerInterface::Unknown3254>},
        {4022, D<&IApplicationManagerInterface::Unknown4022>},
        {4023, D<&IApplicationManagerInterface::Unknown4023>},
        {4042, D<&IApplicationManagerInterface::Unknown4042>},
        {4053, D<&IApplicationManagerInterface::Unknown4053>},
        {4088, D<&IApplicationManagerInterface::Unknown4022>},
        {4105, D<&IApplicationManagerInterface::Unknown4105>},
    };
    // clang-format on

    RegisterHandlers(Xspe::nn::ns::detail::IApplicationManagerInterface, functions);

    unknown_3250_event =
        service_context.CreateEvent("IApplicationManagerInterface:Unknown3250Event");
}

IApplicationManagerInterface::~IApplicationManagerInterface() {
    service_context.CloseEvent(unknown_3250_event);
}

Result IApplicationManagerInterface::UnregisterNetworkServiceAccountWithUserSaveDataDeletion(Common::UUID user_id) {
    LOG_DEBUG(Service_NS, "called, user_id={}", user_id.FormattedString());
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationLogoData(
    Out<s64> out_size, OutBuffer<BufferAttr_HipcMapAlias> out_buffer, u64 application_id,
    InBuffer<BufferAttr_HipcMapAlias> logo_path_buffer) {
    const std::string path_view{reinterpret_cast<const char*>(logo_path_buffer.data()),
                                logo_path_buffer.size()};

    auto null_pos = path_view.find('\0');
    std::string path = (null_pos != std::string::npos) ? path_view.substr(0, null_pos) : path_view;

    LOG_DEBUG(Service_NS, "called, application_id={:016X}, logo_path={}", application_id, path);

    auto& content_provider = system.GetContentProviderUnion();

    auto program = content_provider.GetEntry(application_id, FileSys::ContentRecordType::Program);
    if (!program) {
        LOG_WARNING(Service_NS, "Application program not found for id={:016X}", application_id);
        R_RETURN(ResultUnknown);
    }

    const auto logo_dir = program->GetLogoPartition();
    if (!logo_dir) {
        LOG_WARNING(Service_NS, "Logo partition not found for id={:016X}", application_id);
        R_RETURN(ResultUnknown);
    }

    const auto file = logo_dir->GetFile(path);
    if (!file) {
        LOG_WARNING(Service_NS, "Logo path not found: {} for id={:016X}", path,
                    application_id);
        R_RETURN(ResultUnknown);
    }

    const auto data = file->ReadAllBytes();
    if (data.size() > out_buffer.size()) {
        LOG_WARNING(Service_NS, "Logo buffer too small: have={}, need={}", out_buffer.size(),
                    data.size());
        R_RETURN(ResultUnknown);
    }

    std::memcpy(out_buffer.data(), data.data(), data.size());
    *out_size = static_cast<s64>(data.size());

    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationControlData(
    OutBuffer<BufferAttr_HipcMapAlias> out_buffer, Out<u32> out_actual_size,
    ApplicationControlSource application_control_source, u64 application_id) {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(IReadOnlyApplicationControlDataInterface(system).GetApplicationControlData(
        out_buffer, out_actual_size, application_control_source, application_id));
}

Result IApplicationManagerInterface::GetApplicationDesiredLanguage(
    Out<ApplicationLanguage> out_desired_language, u32 supported_languages) {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(IReadOnlyApplicationControlDataInterface(system).GetApplicationDesiredLanguage(
        out_desired_language, supported_languages));
}

Result IApplicationManagerInterface::ConvertApplicationLanguageToLanguageCode(
    Out<u64> out_language_code, ApplicationLanguage application_language) {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(
        IReadOnlyApplicationControlDataInterface(system).ConvertApplicationLanguageToLanguageCode(
            out_language_code, application_language));
}

Result IApplicationManagerInterface::ListApplicationRecord(
    OutArray<ApplicationRecord, BufferAttr_HipcMapAlias> out_records, Out<s32> out_count,
    s32 offset) {
    const auto limit = out_records.size();

    LOG_DEBUG(Service_NS, "called");
    const auto& cache = system.GetContentProviderUnion();
    const auto installed_games = cache.ListEntriesFilterOrigin(
        std::nullopt, FileSys::TitleType::Application, FileSys::ContentRecordType::Program);

    std::vector<ApplicationRecord> records;
    records.reserve(installed_games.size());

    for (const auto& [slot, game] : installed_games) {
         if (game.title_id == 0 || game.title_id < 0x0100000000001FFFull) {
             continue;
         }
         if ((game.title_id & 0xFFF) != 0) {
             continue;
         }

         ApplicationRecord record{};
         record.application_id = game.title_id;
         record.last_event = ApplicationEvent::Installed;
         record.attributes = 0;
         record.last_updated = Core::LaunchTimestampCache::GetLaunchTimestamp(game.title_id);

         records.push_back(record);
     }

     std::sort(records.begin(), records.end(), [](const ApplicationRecord& lhs, const ApplicationRecord& rhs) {
         if (lhs.last_updated == rhs.last_updated) {
             return lhs.application_id < rhs.application_id;
         }
         return lhs.last_updated > rhs.last_updated;
     });

    size_t i = 0;
    const size_t start = static_cast<size_t>(std::max(0, offset));
    for (size_t idx = start; idx < records.size() && i < limit; ++idx) {
        out_records[i++] = records[idx];
    }

    *out_count = static_cast<s32>(i);
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationRecordUpdateSystemEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");

    record_update_system_event.Signal(system.Kernel());
    *out_event = record_update_system_event.GetHandle();

    R_SUCCEED();
}

Result IApplicationManagerInterface::GetGameCardMountFailureEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = gamecard_mount_failure_event.GetHandle();
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetGameCardWakenReadyEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = gamecard_waken_ready_event.GetHandle();
    R_SUCCEED();
}

Result IApplicationManagerInterface::IsGameCardApplicationRunning(Out<bool> out_is_running) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_is_running = false;
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown936(Out<u64> out_result) {
    LOG_WARNING(Service_NS, "(STUBBED) called.");
    *out_result = 0;
    R_SUCCEED();
}

Result IApplicationManagerInterface::IsAnyApplicationEntityInstalled(
    Out<bool> out_is_any_application_entity_installed) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_is_any_application_entity_installed = true;
    R_SUCCEED();
}

Result IApplicationManagerInterface::DeleteApplicationEntity(u64 application_id) {
    LOG_DEBUG(Service_NS, "called, application_id={:016X}", application_id);

    auto& fsc = system.GetFileSystemController();
    if (auto* const user_cache = fsc.GetUserNANDContents(); user_cache != nullptr) {
        user_cache->RemoveExistingEntry(application_id);
        user_cache->Refresh();
    }
    if (auto* const sdmc_cache = fsc.GetSDMCContents(); sdmc_cache != nullptr) {
        sdmc_cache->RemoveExistingEntry(application_id);
        sdmc_cache->Refresh();
    }

    record_update_system_event.Signal(system.Kernel());
    R_SUCCEED();
}

Result IApplicationManagerInterface::DeleteApplicationCompletely(u64 application_id) {
    R_RETURN(DeleteApplicationEntity(application_id));
}

Result IApplicationManagerInterface::GetApplicationViewDeprecated(
    OutArray<ApplicationViewV19, BufferAttr_HipcMapAlias> out_application_views,
    InArray<u64, BufferAttr_HipcMapAlias> application_ids) {
    const auto size = (std::min)(out_application_views.size(), application_ids.size());
    LOG_WARNING(Service_NS, "(STUBBED) called, size={}", application_ids.size());

    for (size_t i = 0; i < size; i++) {
        ApplicationViewV19 view{};
        view.application_id = application_ids[i];
        view.version = 0x70000;
        view.flags = 0x401f17;

        out_application_views[i] = view;
    }

    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationViewWithPromotionInfo(
    OutBuffer<BufferAttr_HipcMapAlias> out_buffer,
    Out<u32> out_count,
    InArray<u64, BufferAttr_HipcMapAlias> application_ids) {
    const auto requested = application_ids.size();
    LOG_WARNING(Service_NS, "called, size={}", requested);

    const auto fw_pair = FirmwareManager::GetFirmwareVersion(system);
    const bool is_fw20 = fw_pair.first.major >= 20;

    const size_t per_entry_size = is_fw20 ? (sizeof(ApplicationViewV20) + sizeof(PromotionInfo))
                                             : (sizeof(ApplicationViewV19) + sizeof(PromotionInfo));
    const size_t capacity_entries = out_buffer.size() / per_entry_size;
    const size_t to_write_entries = (std::min)(requested, capacity_entries);

    u8* dst = out_buffer.data();
    for (size_t i = 0; i < to_write_entries; ++i) {
        ApplicationViewWithPromotionData data{};
        data.view.application_id = application_ids[i];
        data.view.version = 0x70000;
        data.view.unk = 0;
        data.view.flags = 0x401f17;
        data.view.download_state = {};
        data.view.download_progress = {};
        data.promotion = {};

        const size_t written = WriteApplicationViewWithPromotion(dst, out_buffer.size() - (dst - out_buffer.data()), data, is_fw20);
        if (written == 0) {
            break;
        }
        dst += written;
    }

    *out_count = static_cast<u32>(dst - out_buffer.data()) / static_cast<u32>(per_entry_size);
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationView(
    OutArray<ApplicationViewV20, BufferAttr_HipcMapAlias> out_application_views,
    InArray<u64, BufferAttr_HipcMapAlias> application_ids) {
    const auto size = (std::min)(out_application_views.size(), application_ids.size());
    LOG_WARNING(Service_NS, "(STUBBED) called, size={}", application_ids.size());

    for (size_t i = 0; i < size; i++) {
        ApplicationViewV20 view{};
        view.application_id = application_ids[i];
        view.version = 0x70000;
        view.unk = 0;
        view.flags = 0x401f17;

        out_application_views[i] = view;
    }

    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationRightsOnClient(
    OutArray<ApplicationRightsOnClient, BufferAttr_HipcMapAlias> out_rights, Out<u32> out_count,
    u32 flags, u64 application_id, Uid account_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called, flags={}, application_id={:016X}, account_id={}",
                flags, application_id, account_id.uuid.FormattedString());

    if (!out_rights.empty()) {
        ApplicationRightsOnClient rights{};
        rights.application_id = application_id;
        rights.uid = account_id.uuid;
        rights.flags = 0;
        rights.flags2 = 0;

        out_rights[0] = rights;
        *out_count = 1;
    } else {
        *out_count = 0;
    }

    R_SUCCEED();
}

Result IApplicationManagerInterface::CheckSdCardMountStatus() {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(IContentManagementInterface(system).CheckSdCardMountStatus());
}

Result IApplicationManagerInterface::GetSdCardMountStatusChangedEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = sd_card_mount_status_event.GetHandle();
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetTotalSpaceSize(Out<s64> out_total_space_size, FileSys::StorageId storage_id) {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(IContentManagementInterface(system).GetTotalSpaceSize(out_total_space_size, storage_id));
}

Result IApplicationManagerInterface::GetFreeSpaceSize(Out<s64> out_free_space_size, FileSys::StorageId storage_id) {
    LOG_DEBUG(Service_NS, "called");
    R_RETURN(IContentManagementInterface(system).GetFreeSpaceSize(out_free_space_size, storage_id));
}

Result IApplicationManagerInterface::GetGameCardUpdateDetectionEvent(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = gamecard_update_detection_event.GetHandle();
    R_SUCCEED();
}

Result IApplicationManagerInterface::ResumeAll() {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    R_SUCCEED();
}

Result IApplicationManagerInterface::IsQualificationTransitionSupportedByProcessId(
    Out<bool> out_is_supported, u64 process_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called, process_id={}", process_id);
    *out_is_supported = true;
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetStorageSize(Out<s64> out_total_space_size,
                                                    Out<s64> out_free_space_size,
                                                    FileSys::StorageId storage_id) {
    LOG_INFO(Service_NS, "called, storage_id={}", storage_id);
    *out_total_space_size = system.GetFileSystemController().GetTotalSpaceSize(storage_id);
    *out_free_space_size = system.GetFileSystemController().GetFreeSpaceSize(storage_id);
    R_SUCCEED();
}

Result IApplicationManagerInterface::TouchApplication(u64 application_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called. application_id={:016X}", application_id);
    R_SUCCEED();
}

Result IApplicationManagerInterface::IsApplicationUpdateRequested(Out<bool> out_update_required,
                                                                  Out<u32> out_update_version,
                                                                  u64 application_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called. application_id={:016X}", application_id);
    *out_update_required = false;
    *out_update_version = 0;
    R_SUCCEED();
}

Result IApplicationManagerInterface::CheckApplicationLaunchVersion(u64 application_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called. application_id={:016X}", application_id);
    R_SUCCEED();
}

Result IApplicationManagerInterface::GetApplicationTerminateResult(Out<Result> out_result,
                                                                   u64 application_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called. application_id={:016X}", application_id);
    *out_result = ResultSuccess;
    R_SUCCEED();
}

Result IApplicationManagerInterface::RequestDownloadApplicationControlDataInBackground(
    u64 control_source, u64 application_id) {
    LOG_INFO(Service_NS, "called, control_source={} app={:016X}",
             control_source, application_id);

    unknown_event.Signal(system.Kernel());
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown4022(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    unknown_event.Signal(system.Kernel());
    *out_event = unknown_event.GetHandle();
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown3250(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = &unknown_3250_event->GetReadableEvent();
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown3251(
    OutBuffer<BufferAttr_HipcMapAlias> out_buffer) {
    LOG_WARNING(Service_NS, "(STUBBED) called, buffer_size={:#x}", out_buffer.size());
    std::memset(out_buffer.data(), 0, out_buffer.size());
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown3254(
    Out<s32> out_count, OutBuffer<BufferAttr_HipcMapAlias> out_buffer) {
    LOG_WARNING(Service_NS, "(STUBBED) called, buffer_size={:#x}", out_buffer.size());
    std::memset(out_buffer.data(), 0, out_buffer.size());
    *out_count = 0;
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown4023(Out<u64> out_result) {
    LOG_WARNING(Service_NS, "(STUBBED) called.");
    *out_result = 0;
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown4042(OutInterface<IAsyncResult> out_interface,
                                                 OutCopyHandle<Kernel::KReadableEvent> out_event,
                                                 u64 arg1, u64 arg2) {
    LOG_WARNING(Service_NS, "(STUBBED) called, arg1={:016X}, arg2={:016X}", arg1, arg2);
    *out_event = unknown_event.GetHandle();
    *out_interface = std::make_shared<IAsyncResult>(system, &unknown_event);
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown4053() {
    LOG_WARNING(Service_NS, "(STUBBED) called.");
    R_SUCCEED();
}

Result IApplicationManagerInterface::Unknown4105() {
    LOG_WARNING(Service_NS, "(STUBBED) called.");
    R_SUCCEED();
}

void IApplicationManagerInterface::PushApplicationRecord(HLERequestContext& ctx) {
    const auto record = ctx.ReadBuffer();
    u64 application_id{};
    if (record.size() >= sizeof(application_id)) {
        std::memcpy(&application_id, record.data(), sizeof(application_id));
    }

    LOG_DEBUG(Service_NS, "called, application_id={:016X}, size={}", application_id, record.size());

    auto& fsc = system.GetFileSystemController();
    if (auto* const user_cache = fsc.GetUserNANDContents(); user_cache != nullptr) {
        user_cache->Refresh();
    }
    if (auto* const sdmc_cache = fsc.GetSDMCContents(); sdmc_cache != nullptr) {
        sdmc_cache->Refresh();
    }

    record_update_system_event.Signal(system.Kernel());

    IPC::ResponseBuilder rb{ctx, 2};
    rb.Push(ResultSuccess);
}

void IApplicationManagerInterface::ListApplicationTitle(HLERequestContext& ctx) {
    LOG_DEBUG(Service_NS, "called");
    IReadOnlyApplicationControlDataInterface(system).ListApplicationTitle(ctx);
}

void IApplicationManagerInterface::ListApplicationIcon(HLERequestContext& ctx) {
    LOG_DEBUG(Service_NS, "called");
    IReadOnlyApplicationControlDataInterface(system).ListApplicationIcon(ctx);
}

}

namespace Service::NS {

IApplicationVersionInterface::~IApplicationVersionInterface() = default;

}

namespace Service::NS {

IAsyncResult::~IAsyncResult() = default;

Result IAsyncResult::Cancel() {
    LOG_DEBUG(Service_NS, "called");
    if (event != nullptr) {
        event->Signal(system.Kernel());
    }

    R_SUCCEED();
}

}

namespace Service::NS {

IContentManagementInterface::~IContentManagementInterface() = default;

Result IContentManagementInterface::CalculateApplicationOccupiedSize(
    Out<ApplicationOccupiedSize> out_size, u64 application_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called, application_id={:016X}", application_id);

    using namespace Common::Literals;

    constexpr ApplicationOccupiedSizeEntity stub_entity{
        .storage_id = FileSys::StorageId::SdCard,
        .app_size = 8_GiB,
        .patch_size = 2_GiB,
        .aoc_size = 12_MiB,
    };

    for (auto& entity : out_size->entities) {
        entity = stub_entity;
    }

    R_SUCCEED();
}

Result IContentManagementInterface::CheckSdCardMountStatus() {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    R_SUCCEED();
}

Result IContentManagementInterface::GetTotalSpaceSize(Out<s64> out_total_space_size,
                                                      FileSys::StorageId storage_id) {
    LOG_INFO(Service_NS, "(STUBBED) called, storage_id={}", storage_id);
    *out_total_space_size = system.GetFileSystemController().GetTotalSpaceSize(storage_id);
    R_SUCCEED();
}

Result IContentManagementInterface::GetFreeSpaceSize(Out<s64> out_free_space_size,
                                                     FileSys::StorageId storage_id) {
    LOG_INFO(Service_NS, "(STUBBED) called, storage_id={}", storage_id);
    *out_free_space_size = system.GetFileSystemController().GetFreeSpaceSize(storage_id);
    R_SUCCEED();
}

Result IContentManagementInterface::GetUnknown71(Out<u64> out_value_a, Out<u64> out_value_b,
                                                 u8 flag) {
    LOG_INFO(Service_NS, "(STUBBED) called, flag={:02X}", flag);
    *out_value_a = 0;
    *out_value_b = 0;
    R_SUCCEED();
}

}

namespace Service::NS {

IDevelopInterface::~IDevelopInterface() = default;

}

namespace Service::NS {

IDocumentInterface::~IDocumentInterface() = default;

Result IDocumentInterface::ResolveApplicationContentPath(ContentPath content_path) {
    LOG_WARNING(Service_NS, "(STUBBED) called, file_system_proxy_type={}, program_id={:016X}",
                content_path.file_system_proxy_type, content_path.program_id);
    R_SUCCEED();
}

Result IDocumentInterface::GetRunningApplicationProgramId(Out<u64> out_program_id,
                                                          u64 caller_program_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called, caller_program_id={:016X}", caller_program_id);
    *out_program_id = system.GetApplicationProcessProgramID();
    R_SUCCEED();
}

}

namespace Service::NS {

IDownloadTaskInterface::~IDownloadTaskInterface() = default;

Result IDownloadTaskInterface::EnableAutoCommit() {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    R_SUCCEED();
}
Result IDownloadTaskInterface::DisableAutoCommit() {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    R_SUCCEED();
}

}

namespace Service::NS {

IDynamicRightsInterface::~IDynamicRightsInterface() = default;

Result IDynamicRightsInterface::NotifyApplicationRightsCheckStart() {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    R_SUCCEED();
}

Result IDynamicRightsInterface::GetRunningApplicationStatus(Out<u32> out_status,
                                                            u64 rights_handle) {
    LOG_WARNING(Service_NS, "(STUBBED) called, rights_handle={:#x}", rights_handle);
    *out_status = 0;
    R_SUCCEED();
}

Result IDynamicRightsInterface::VerifyActivatedRightsOwners(u64 rights_handle) {
    LOG_WARNING(Service_NS, "(STUBBED) called, rights_handle={:#x}", rights_handle);
    R_SUCCEED();
}

Result IDynamicRightsInterface::HasAccountRestrictedRightsInRunningApplications(
    Out<bool> out_is_restricted) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_is_restricted = 0;
    R_SUCCEED();
}

}

namespace Service::NS {

IECommerceInterface::~IECommerceInterface() = default;

}

namespace Service::NS {

IFactoryResetInterface::~IFactoryResetInterface() = default;

}

namespace Service::NS {

namespace {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

std::uint16_t Be16(View data, std::size_t offset) {
    return static_cast<std::uint16_t>((data[offset] << 8) | data[offset + 1]);
}

std::uint32_t Be32(View data, std::size_t offset) {
    return (std::uint32_t{data[offset]} << 24) | (std::uint32_t{data[offset + 1]} << 16) |
           (std::uint32_t{data[offset + 2]} << 8) | data[offset + 3];
}

void Put16(Bytes& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

void Put32(Bytes& out, std::uint32_t value) {
    Put16(out, value >> 16);
    Put16(out, value & 0xffff);
}

void Set16(Bytes& data, std::size_t offset, std::uint32_t value) {
    data[offset] = static_cast<std::uint8_t>(value >> 8);
    data[offset + 1] = static_cast<std::uint8_t>(value);
}

void Set32(Bytes& data, std::size_t offset, std::uint32_t value) {
    Set16(data, offset, value >> 16);
    Set16(data, offset + 2, value & 0xffff);
}

struct Font {
    std::map<std::string, View> tables;

    View Table(const char* tag) const {
        const auto it = tables.find(tag);
        return it == tables.end() ? View{} : it->second;
    }
};

std::optional<Font> ParseFont(View data) {
    if (data.size() < 12) {
        return std::nullopt;
    }
    const std::uint32_t version = Be32(data, 0);
    if (version != 0x00010000 && version != 0x74727565) {
        return std::nullopt;
    }
    const std::size_t count = Be16(data, 4);
    if (data.size() < 12 + count * 16) {
        return std::nullopt;
    }
    Font font;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t entry = 12 + i * 16;
        const std::string tag(reinterpret_cast<const char*>(data.data() + entry), 4);
        const std::size_t offset = Be32(data, entry + 8);
        const std::size_t length = Be32(data, entry + 12);
        if (offset > data.size() || length > data.size() - offset) {
            return std::nullopt;
        }
        font.tables[tag] = data.subspan(offset, length);
    }
    return font;
}

std::optional<std::map<std::uint32_t, std::uint16_t>> ReadCmap(View cmap) {
    if (cmap.size() < 4) {
        return std::nullopt;
    }
    const std::size_t subtables = Be16(cmap, 2);
    for (std::size_t i = 0; i < subtables && 4 + (i + 1) * 8 <= cmap.size(); ++i) {
        const std::size_t record = 4 + i * 8;
        const std::uint16_t platform = Be16(cmap, record);
        const std::uint16_t encoding = Be16(cmap, record + 2);
        const std::size_t offset = Be32(cmap, record + 4);
        if (!((platform == 3 && encoding == 1) || platform == 0) || offset + 14 > cmap.size() ||
            Be16(cmap, offset) != 4) {
            continue;
        }
        const std::size_t length = Be16(cmap, offset + 2);
        if (offset + length > cmap.size()) {
            return std::nullopt;
        }
        const View sub = cmap.subspan(offset, length);
        const std::size_t segments = Be16(sub, 6) / 2;
        const std::size_t ends = 14;
        const std::size_t starts = ends + segments * 2 + 2;
        const std::size_t deltas = starts + segments * 2;
        const std::size_t ranges = deltas + segments * 2;
        if (ranges + segments * 2 > sub.size()) {
            return std::nullopt;
        }
        std::map<std::uint32_t, std::uint16_t> map;
        for (std::size_t s = 0; s < segments; ++s) {
            const std::uint32_t end = Be16(sub, ends + s * 2);
            const std::uint32_t start = Be16(sub, starts + s * 2);
            const std::uint16_t delta = Be16(sub, deltas + s * 2);
            const std::uint16_t range = Be16(sub, ranges + s * 2);
            for (std::uint32_t c = start; c <= end && c != 0xffff; ++c) {
                std::uint32_t glyph;
                if (range == 0) {
                    glyph = (c + delta) & 0xffff;
                } else {
                    const std::size_t at = ranges + s * 2 + range + (c - start) * 2;
                    if (at + 2 > sub.size()) {
                        return std::nullopt;
                    }
                    glyph = Be16(sub, at);
                    if (glyph != 0) {
                        glyph = (glyph + delta) & 0xffff;
                    }
                }
                if (glyph != 0) {
                    map[c] = static_cast<std::uint16_t>(glyph);
                }
            }
        }
        return map;
    }
    return std::nullopt;
}

std::optional<Bytes> WriteCmap(const std::map<std::uint32_t, std::uint16_t>& map) {
    struct Segment {
        std::uint32_t start;
        std::uint32_t end;
        std::uint16_t delta;
    };
    std::vector<Segment> segments;
    for (const auto& [codepoint, glyph] : map) {
        if (codepoint >= 0xffff) {
            continue;
        }
        const auto delta = static_cast<std::uint16_t>(glyph - codepoint);
        if (segments.empty() || segments.back().end + 1 != codepoint ||
            segments.back().delta != delta) {
            segments.push_back({codepoint, codepoint, delta});
        } else {
            segments.back().end = codepoint;
        }
    }
    segments.push_back({0xffff, 0xffff, 1});
    const std::size_t count = segments.size();
    const std::size_t length = 16 + count * 8;
    if (length > 0xffff || count > 0x7fff) {
        return std::nullopt;
    }
    std::uint32_t search_range = 2;
    std::uint32_t entry_selector = 1;
    while (search_range * 2 <= count * 2) {
        search_range *= 2;
        ++entry_selector;
    }
    --entry_selector;
    Bytes sub;
    Put16(sub, 4);
    Put16(sub, static_cast<std::uint32_t>(length));
    Put16(sub, 0);
    Put16(sub, static_cast<std::uint32_t>(count * 2));
    Put16(sub, search_range);
    Put16(sub, entry_selector);
    Put16(sub, static_cast<std::uint32_t>(count * 2 - search_range));
    for (const auto& segment : segments) {
        Put16(sub, segment.end);
    }
    Put16(sub, 0);
    for (const auto& segment : segments) {
        Put16(sub, segment.start);
    }
    for (const auto& segment : segments) {
        Put16(sub, segment.delta);
    }
    for (std::size_t i = 0; i < count; ++i) {
        Put16(sub, 0);
    }
    Bytes out;
    Put16(out, 0);
    Put16(out, 2);
    Put16(out, 0);
    Put16(out, 3);
    Put32(out, 20);
    Put16(out, 3);
    Put16(out, 1);
    Put32(out, 20);
    out.insert(out.end(), sub.begin(), sub.end());
    return out;
}

std::uint32_t Checksum(View data) {
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i < data.size(); i += 4) {
        std::uint32_t word = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            word = (word << 8) | (i + j < data.size() ? data[i + j] : 0);
        }
        sum += word;
    }
    return sum;
}

struct GlyphData {
    View outline;
    std::uint16_t advance;
    std::int16_t lsb;
};

std::optional<GlyphData> ReadGlyph(const Font& font, std::uint16_t id) {
    const View head = font.Table("head");
    const View loca = font.Table("loca");
    const View glyf = font.Table("glyf");
    const View hhea = font.Table("hhea");
    const View hmtx = font.Table("hmtx");
    const View maxp = font.Table("maxp");
    if (head.size() < 54 || hhea.size() < 36 || maxp.size() < 6) {
        return std::nullopt;
    }
    const std::size_t glyphs = Be16(maxp, 4);
    const bool long_loca = Be16(head, 50) != 0;
    if (id >= glyphs || loca.size() < (glyphs + 1) * (long_loca ? 4 : 2)) {
        return std::nullopt;
    }
    const auto location = [&](std::size_t index) -> std::size_t {
        return long_loca ? Be32(loca, index * 4) : std::size_t{Be16(loca, index * 2)} * 2;
    };
    const std::size_t begin = location(id);
    const std::size_t end = location(id + 1);
    if (end < begin || end > glyf.size() || (end != begin && end - begin < 10)) {
        return std::nullopt;
    }
    const std::size_t metrics = Be16(hhea, 34);
    if (metrics == 0 || hmtx.size() < metrics * 4) {
        return std::nullopt;
    }
    GlyphData glyph{glyf.subspan(begin, end - begin), 0, 0};
    if (id < metrics) {
        glyph.advance = Be16(hmtx, id * 4);
        glyph.lsb = static_cast<std::int16_t>(Be16(hmtx, id * 4 + 2));
    } else {
        const std::size_t at = metrics * 4 + (id - metrics) * 2;
        if (at + 2 > hmtx.size()) {
            return std::nullopt;
        }
        glyph.advance = Be16(hmtx, (metrics - 1) * 4);
        glyph.lsb = static_cast<std::int16_t>(Be16(hmtx, at));
    }
    return glyph;
}

struct GlyphLimits {
    std::uint16_t points{};
    std::uint16_t contours{};
    std::uint16_t components{};
    std::uint16_t depth{};
};

struct ImportedGlyph {
    Bytes outline;
    std::uint16_t advance;
    std::int16_t lsb;
    GlyphLimits limits;
};

struct GlyphImport {
    const Font& donor;
    std::size_t first_id;
    std::vector<ImportedGlyph> glyphs;
    std::map<std::uint16_t, std::uint16_t> ids;
};

std::optional<std::uint16_t> ImportGlyph(GlyphImport& imported, std::uint16_t donor_id,
                                         int nesting = 0);

bool CopySimpleOutline(View source, ImportedGlyph& glyph) {
    const auto contours = static_cast<std::size_t>(Be16(source, 0));
    const std::size_t length_at = 10 + contours * 2;
    if (length_at + 2 > source.size()) {
        return false;
    }
    const std::size_t points_at = length_at + 2 + Be16(source, length_at);
    if (points_at > source.size()) {
        return false;
    }
    if (contours != 0) {
        glyph.limits.points = static_cast<std::uint16_t>(Be16(source, length_at - 2) + 1);
        glyph.limits.contours = static_cast<std::uint16_t>(contours);
    }
    glyph.outline.assign(source.begin(), source.begin() + length_at);
    Put16(glyph.outline, 0);
    glyph.outline.insert(glyph.outline.end(), source.begin() + points_at, source.end());
    return true;
}

bool CopyCompositeOutline(GlyphImport& imported, View source, ImportedGlyph& glyph, int nesting) {
    constexpr std::uint16_t ArgsAreWords = 0x0001;
    constexpr std::uint16_t HasScale = 0x0008;
    constexpr std::uint16_t MoreComponents = 0x0020;
    constexpr std::uint16_t HasXYScale = 0x0040;
    constexpr std::uint16_t HasTransform = 0x0080;
    constexpr std::uint16_t HasInstructions = 0x0100;

    glyph.outline.assign(source.begin(), source.begin() + 10);
    std::size_t at = 10;
    std::uint16_t flags = 0;
    do {
        if (at + 4 > source.size()) {
            return false;
        }
        flags = Be16(source, at);
        std::size_t size = (flags & ArgsAreWords) != 0 ? 8 : 6;
        if ((flags & HasScale) != 0) {
            size += 2;
        } else if ((flags & HasXYScale) != 0) {
            size += 4;
        } else if ((flags & HasTransform) != 0) {
            size += 8;
        }
        if (at + size > source.size()) {
            return false;
        }
        const auto component = ImportGlyph(imported, Be16(source, at + 2), nesting + 1);
        if (!component) {
            return false;
        }
        const GlyphLimits& child = imported.glyphs[*component - imported.first_id].limits;
        glyph.limits.points = static_cast<std::uint16_t>(glyph.limits.points + child.points);
        glyph.limits.contours = static_cast<std::uint16_t>(glyph.limits.contours + child.contours);
        glyph.limits.components++;
        glyph.limits.depth =
            std::max(glyph.limits.depth, static_cast<std::uint16_t>(child.depth + 1));
        Put16(glyph.outline, static_cast<std::uint32_t>(flags & ~HasInstructions));
        Put16(glyph.outline, *component);
        glyph.outline.insert(glyph.outline.end(), source.begin() + at + 4,
                             source.begin() + at + size);
        at += size;
    } while ((flags & MoreComponents) != 0);
    return true;
}

std::optional<std::uint16_t> ImportGlyph(GlyphImport& imported, std::uint16_t donor_id,
                                         int nesting) {
    if (const auto known = imported.ids.find(donor_id); known != imported.ids.end()) {
        return known->second;
    }
    const auto source = ReadGlyph(imported.donor, donor_id);
    if (!source || nesting > 8) {
        return std::nullopt;
    }
    ImportedGlyph glyph{{}, source->advance, source->lsb, {}};
    if (!source->outline.empty()) {
        const bool composite = static_cast<std::int16_t>(Be16(source->outline, 0)) < 0;
        if (composite ? !CopyCompositeOutline(imported, source->outline, glyph, nesting)
                      : !CopySimpleOutline(source->outline, glyph)) {
            return std::nullopt;
        }
    }
    const std::size_t id = imported.first_id + imported.glyphs.size();
    if (id >= 0xffff) {
        return std::nullopt;
    }
    imported.glyphs.push_back(std::move(glyph));
    imported.ids.emplace(donor_id, static_cast<std::uint16_t>(id));
    return static_cast<std::uint16_t>(id);
}

bool IsBlankIcon(const std::map<std::uint32_t, std::uint16_t>& map, std::uint32_t codepoint,
                 std::uint16_t glyph) {
    const auto space = map.find(' ');
    return codepoint >= 0xe000 && codepoint <= 0xe1ff && space != map.end() &&
           space->second == glyph;
}

bool CompatibleEmSize(std::uint16_t base, std::uint16_t donor) {
    return std::abs(int{base} - int{donor}) * 32 <= int{base};
}

}

Bytes MergeGlyphs(View base_data, View donor_data, std::span<const std::uint32_t> codepoints) {
    const auto base = ParseFont(base_data);
    const auto donor = ParseFont(donor_data);
    if (!base || !donor) {
        return {};
    }
    for (const char* tag : {"head", "maxp", "loca", "glyf", "hhea", "hmtx", "cmap"}) {
        if (base->Table(tag).empty() || donor->Table(tag).empty()) {
            return {};
        }
    }
    const View head = base->Table("head");
    const View maxp = base->Table("maxp");
    const View hhea = base->Table("hhea");
    if (head.size() < 54 || maxp.size() < 32 || hhea.size() < 36 ||
        !CompatibleEmSize(Be16(head, 18), Be16(donor->Table("head"), 18))) {
        return {};
    }

    auto base_map = ReadCmap(base->Table("cmap"));
    const auto donor_map = ReadCmap(donor->Table("cmap"));
    if (!base_map || !donor_map) {
        return {};
    }

    const std::size_t old_glyphs = Be16(maxp, 4);
    GlyphImport imported{*donor, old_glyphs, {}, {}};
    std::vector<std::pair<std::uint32_t, std::uint16_t>> added;
    for (const std::uint32_t codepoint : codepoints) {
        const auto mapped = base_map->find(codepoint);
        if (codepoint >= 0xffff ||
            (mapped != base_map->end() && !IsBlankIcon(*base_map, codepoint, mapped->second))) {
            continue;
        }
        const auto found = donor_map->find(codepoint);
        if (found == donor_map->end() || IsBlankIcon(*donor_map, codepoint, found->second)) {
            continue;
        }
        if (const auto id = ImportGlyph(imported, found->second)) {
            added.emplace_back(codepoint, *id);
        }
    }
    if (added.empty()) {
        return {};
    }

    const std::size_t new_glyphs = old_glyphs + imported.glyphs.size();
    const bool long_loca = Be16(head, 50) != 0;
    const View old_loca = base->Table("loca");
    if (old_loca.size() < (old_glyphs + 1) * (long_loca ? 4 : 2)) {
        return {};
    }
    const View old_glyf = base->Table("glyf");

    Bytes glyf(old_glyf.begin(), old_glyf.end());
    std::vector<std::uint32_t> offsets(old_glyphs + 1);
    for (std::size_t i = 0; i <= old_glyphs; ++i) {
        offsets[i] = long_loca ? Be32(old_loca, i * 4) : Be16(old_loca, i * 2) * 2u;
    }
    glyf.resize((glyf.size() + 1) & ~std::size_t{1});
    offsets[old_glyphs] = static_cast<std::uint32_t>(glyf.size());
    for (const auto& item : imported.glyphs) {
        glyf.insert(glyf.end(), item.outline.begin(), item.outline.end());
        glyf.resize((glyf.size() + 1) & ~std::size_t{1});
        offsets.push_back(static_cast<std::uint32_t>(glyf.size()));
    }
    Bytes loca;
    for (const auto offset : offsets) {
        Put32(loca, offset);
    }

    const auto widen = [&](View metrics, View header,
                           const auto& new_values) -> std::optional<Bytes> {
        const std::size_t long_count = Be16(header, 34);
        if (long_count == 0 || metrics.size() < long_count * 4) {
            return std::nullopt;
        }
        Bytes out;
        for (std::size_t i = 0; i < old_glyphs; ++i) {
            if (i < long_count) {
                if ((i + 1) * 4 > metrics.size()) {
                    return std::nullopt;
                }
                Put16(out, Be16(metrics, i * 4));
                Put16(out, Be16(metrics, i * 4 + 2));
            } else {
                const std::size_t at = long_count * 4 + (i - long_count) * 2;
                if (at + 2 > metrics.size()) {
                    return std::nullopt;
                }
                Put16(out, Be16(metrics, (long_count - 1) * 4));
                Put16(out, Be16(metrics, at));
            }
        }
        for (const auto& value : new_values) {
            Put16(out, value.first);
            Put16(out, static_cast<std::uint16_t>(value.second));
        }
        return out;
    };
    std::vector<std::pair<std::uint16_t, std::int16_t>> horizontal;
    for (const auto& item : imported.glyphs) {
        horizontal.emplace_back(item.advance, item.lsb);
    }
    const auto hmtx = widen(base->Table("hmtx"), hhea, horizontal);
    if (!hmtx) {
        return {};
    }
    std::optional<Bytes> vmtx;
    const View vhea = base->Table("vhea");
    if (!vhea.empty()) {
        if (vhea.size() < 36 || base->Table("vmtx").empty()) {
            return {};
        }
        std::vector<std::pair<std::uint16_t, std::int16_t>> vertical(
            imported.glyphs.size(), {Be16(head, 18), std::int16_t{0}});
        vmtx = widen(base->Table("vmtx"), vhea, vertical);
        if (!vmtx) {
            return {};
        }
    }

    for (const auto& [codepoint, id] : added) {
        (*base_map)[codepoint] = id;
    }
    const auto cmap = WriteCmap(*base_map);
    if (!cmap) {
        return {};
    }

    std::map<std::string, Bytes> changed;
    changed["glyf"] = std::move(glyf);
    changed["loca"] = std::move(loca);
    changed["hmtx"] = *hmtx;
    changed["cmap"] = *cmap;

    Bytes new_head(head.begin(), head.end());
    Set32(new_head, 8, 0);
    Set16(new_head, 50, 1);
    changed["head"] = std::move(new_head);

    Bytes new_maxp(maxp.begin(), maxp.end());
    Set16(new_maxp, 4, static_cast<std::uint32_t>(new_glyphs));
    const auto raise = [&](std::size_t at, std::uint16_t value) {
        Set16(new_maxp, at, std::max(Be16(new_maxp, at), value));
    };
    Bytes new_bounds(head.begin() + 36, head.begin() + 44);
    for (const auto& item : imported.glyphs) {
        const bool composite = item.limits.components != 0;
        raise(composite ? 10 : 6, item.limits.points);
        raise(composite ? 12 : 8, item.limits.contours);
        raise(28, item.limits.components);
        raise(30, item.limits.depth);
        for (std::size_t i = 0; !item.outline.empty() && i < 4; ++i) {
            const auto bound = static_cast<std::int16_t>(Be16(new_bounds, i * 2));
            const auto value = static_cast<std::int16_t>(Be16(item.outline, 2 + i * 2));
            if (i < 2 ? value < bound : value > bound) {
                Set16(new_bounds, i * 2, static_cast<std::uint16_t>(value));
            }
        }
    }
    std::ranges::copy(new_bounds, changed["head"].begin() + 36);
    changed["maxp"] = std::move(new_maxp);

    Bytes new_hhea(hhea.begin(), hhea.end());
    Set16(new_hhea, 34, static_cast<std::uint32_t>(new_glyphs));
    std::uint16_t advance_max = Be16(hhea, 10);
    for (const auto& item : imported.glyphs) {
        advance_max = std::max(advance_max, item.advance);
    }
    Set16(new_hhea, 10, advance_max);
    changed["hhea"] = std::move(new_hhea);

    if (vmtx) {
        Bytes new_vhea(vhea.begin(), vhea.end());
        Set16(new_vhea, 34, static_cast<std::uint32_t>(new_glyphs));
        changed["vhea"] = std::move(new_vhea);
        changed["vmtx"] = std::move(*vmtx);
    }

    const View post = base->Table("post");
    if (post.size() >= 32) {
        Bytes new_post(post.begin(), post.begin() + 32);
        Set32(new_post, 0, 0x00030000);
        changed["post"] = std::move(new_post);
    }

    std::map<std::string, View> all = base->tables;
    for (const auto& [tag, data] : changed) {
        all[tag] = data;
    }
    const std::size_t count = all.size();
    std::uint32_t search_range = 16;
    std::uint32_t entry_selector = 0;
    while (search_range * 2 <= count * 16) {
        search_range *= 2;
        ++entry_selector;
    }
    Bytes out;
    Put32(out, 0x00010000);
    Put16(out, static_cast<std::uint32_t>(count));
    Put16(out, search_range);
    Put16(out, entry_selector);
    Put16(out, static_cast<std::uint32_t>(count * 16 - search_range));
    std::size_t data_offset = 12 + count * 16;
    for (const auto& [tag, data] : all) {
        for (const char c : tag) {
            out.push_back(static_cast<std::uint8_t>(c));
        }
        Put32(out, Checksum(data));
        Put32(out, static_cast<std::uint32_t>(data_offset));
        Put32(out, static_cast<std::uint32_t>(data.size()));
        data_offset += (data.size() + 3) & ~std::size_t{3};
    }
    std::size_t head_offset = 0;
    for (const auto& [tag, data] : all) {
        if (tag == "head") {
            head_offset = out.size();
        }
        out.insert(out.end(), data.begin(), data.end());
        out.resize((out.size() + 3) & ~std::size_t{3});
    }
    Set32(out, head_offset + 8, 0);
    Set32(out, head_offset + 8, 0xb1b0afba - Checksum(out));
    return out;
}

Bytes MergeFallbackGlyphs(View base_data, View donor_data) {
    const auto donor = ParseFont(donor_data);
    if (!donor) {
        return {};
    }
    const auto donor_map = ReadCmap(donor->Table("cmap"));
    if (!donor_map) {
        return {};
    }
    std::vector<std::uint32_t> codepoints;
    for (const auto& [codepoint, glyph] : *donor_map) {
        codepoints.push_back(codepoint);
    }
    return MergeGlyphs(base_data, donor_data, codepoints);
}

}

namespace Service::NS {

constexpr ApplicationLanguagePriorityList priority_list_american_english = {{
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_british_english = {{
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_japanese = {{
    ApplicationLanguage::Japanese,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_french = {{
    ApplicationLanguage::French,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_german = {{
    ApplicationLanguage::German,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_latin_american_spanish = {{
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::Italian,
    ApplicationLanguage::German,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_spanish = {{
    ApplicationLanguage::Spanish,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_italian = {{
    ApplicationLanguage::Italian,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_dutch = {{
    ApplicationLanguage::Dutch,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_canadian_french = {{
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::German,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_portuguese = {{
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Russian,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_russian = {{
    ApplicationLanguage::Russian,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_korean = {{
    ApplicationLanguage::Korean,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_traditional_chinese = {{
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_simplified_chinese = {{
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Korean,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_brazilian_portuguese = {{
    ApplicationLanguage::BrazilianPortuguese,
    ApplicationLanguage::Portuguese,
    ApplicationLanguage::LatinAmericanSpanish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Korean,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Polish,
    ApplicationLanguage::Thai,
}};

constexpr ApplicationLanguagePriorityList priority_list_thai = {{
    ApplicationLanguage::Thai,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Korean,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
    ApplicationLanguage::Polish,
}};

constexpr ApplicationLanguagePriorityList priority_list_polish = {{
    ApplicationLanguage::Polish,
    ApplicationLanguage::AmericanEnglish,
    ApplicationLanguage::BritishEnglish,
    ApplicationLanguage::Japanese,
    ApplicationLanguage::French,
    ApplicationLanguage::German,
    ApplicationLanguage::Spanish,
    ApplicationLanguage::Italian,
    ApplicationLanguage::Dutch,
    ApplicationLanguage::CanadianFrench,
    ApplicationLanguage::Russian,
    ApplicationLanguage::Korean,
    ApplicationLanguage::SimplifiedChinese,
    ApplicationLanguage::TraditionalChinese,
}};

const ApplicationLanguagePriorityList* GetApplicationLanguagePriorityList(
    const ApplicationLanguage lang) {
    switch (lang) {
    case ApplicationLanguage::AmericanEnglish:
        return &priority_list_american_english;
    case ApplicationLanguage::BritishEnglish:
        return &priority_list_british_english;
    case ApplicationLanguage::Japanese:
        return &priority_list_japanese;
    case ApplicationLanguage::French:
        return &priority_list_french;
    case ApplicationLanguage::German:
        return &priority_list_german;
    case ApplicationLanguage::LatinAmericanSpanish:
        return &priority_list_latin_american_spanish;
    case ApplicationLanguage::Spanish:
        return &priority_list_spanish;
    case ApplicationLanguage::Italian:
        return &priority_list_italian;
    case ApplicationLanguage::Dutch:
        return &priority_list_dutch;
    case ApplicationLanguage::CanadianFrench:
        return &priority_list_canadian_french;
    case ApplicationLanguage::Portuguese:
        return &priority_list_portuguese;
    case ApplicationLanguage::Russian:
        return &priority_list_russian;
    case ApplicationLanguage::Korean:
        return &priority_list_korean;
    case ApplicationLanguage::TraditionalChinese:
        return &priority_list_traditional_chinese;
    case ApplicationLanguage::SimplifiedChinese:
        return &priority_list_simplified_chinese;
    case ApplicationLanguage::BrazilianPortuguese:
        return &priority_list_brazilian_portuguese;
    case ApplicationLanguage::Polish:
        return &priority_list_polish;
    case ApplicationLanguage::Thai:
        return &priority_list_thai;
    default:
        return nullptr;
    }
}

std::optional<ApplicationLanguage> ConvertToApplicationLanguage(
    const Set::LanguageCode language_code) {
    switch (language_code) {
    case Set::LanguageCode::EN_US:
        return ApplicationLanguage::AmericanEnglish;
    case Set::LanguageCode::EN_GB:
        return ApplicationLanguage::BritishEnglish;
    case Set::LanguageCode::JA:
        return ApplicationLanguage::Japanese;
    case Set::LanguageCode::FR:
        return ApplicationLanguage::French;
    case Set::LanguageCode::DE:
        return ApplicationLanguage::German;
    case Set::LanguageCode::ES_419:
        return ApplicationLanguage::LatinAmericanSpanish;
    case Set::LanguageCode::ES:
        return ApplicationLanguage::Spanish;
    case Set::LanguageCode::IT:
        return ApplicationLanguage::Italian;
    case Set::LanguageCode::NL:
        return ApplicationLanguage::Dutch;
    case Set::LanguageCode::FR_CA:
        return ApplicationLanguage::CanadianFrench;
    case Set::LanguageCode::PT:
        return ApplicationLanguage::Portuguese;
    case Set::LanguageCode::RU:
        return ApplicationLanguage::Russian;
    case Set::LanguageCode::KO:
        return ApplicationLanguage::Korean;
    case Set::LanguageCode::ZH_TW:
    case Set::LanguageCode::ZH_HANT:
        return ApplicationLanguage::TraditionalChinese;
    case Set::LanguageCode::ZH_CN:
    case Set::LanguageCode::ZH_HANS:
        return ApplicationLanguage::SimplifiedChinese;
    case Set::LanguageCode::PT_BR:
        return ApplicationLanguage::BrazilianPortuguese;
    case Set::LanguageCode::TH:
        return ApplicationLanguage::Thai;
    case Set::LanguageCode::PL:
        return ApplicationLanguage::Polish;
    default:
        return std::nullopt;
    }
}

std::optional<Set::LanguageCode> ConvertToLanguageCode(const ApplicationLanguage lang) {
    switch (lang) {
    case ApplicationLanguage::AmericanEnglish:
        return Set::LanguageCode::EN_US;
    case ApplicationLanguage::BritishEnglish:
        return Set::LanguageCode::EN_GB;
    case ApplicationLanguage::Japanese:
        return Set::LanguageCode::JA;
    case ApplicationLanguage::French:
        return Set::LanguageCode::FR;
    case ApplicationLanguage::German:
        return Set::LanguageCode::DE;
    case ApplicationLanguage::LatinAmericanSpanish:
        return Set::LanguageCode::ES_419;
    case ApplicationLanguage::Spanish:
        return Set::LanguageCode::ES;
    case ApplicationLanguage::Italian:
        return Set::LanguageCode::IT;
    case ApplicationLanguage::Dutch:
        return Set::LanguageCode::NL;
    case ApplicationLanguage::CanadianFrench:
        return Set::LanguageCode::FR_CA;
    case ApplicationLanguage::Portuguese:
        return Set::LanguageCode::PT;
    case ApplicationLanguage::Russian:
        return Set::LanguageCode::RU;
    case ApplicationLanguage::Korean:
        return Set::LanguageCode::KO;
    case ApplicationLanguage::TraditionalChinese:
        return Set::LanguageCode::ZH_HANT;
    case ApplicationLanguage::SimplifiedChinese:
        return Set::LanguageCode::ZH_HANS;
    case ApplicationLanguage::BrazilianPortuguese:
        return Set::LanguageCode::PT_BR;
    case ApplicationLanguage::Thai:
        return Set::LanguageCode::TH;
    case ApplicationLanguage::Polish:
        return Set::LanguageCode::PL;
    default:
        return std::nullopt;
    }
}
}

namespace Service::NS {

struct FontRegion {
    u32 offset;
    u32 size;
};

[[maybe_unused]] constexpr VAddr SHARED_FONT_MEM_VADDR{0x00000009d3016000ULL};
constexpr u32 EXPECTED_RESULT{0x7f9a0218};
constexpr u32 EXPECTED_MAGIC{0x36f81a1e};
constexpr u64 SHARED_FONT_MEM_SIZE{0x1100000};
constexpr FontRegion EMPTY_REGION{0, 0};

static void DecryptSharedFont(const std::span<u32 const> input, std::span<u8> output, std::size_t& offset) {
    ASSERT(offset + (input.size() * sizeof(u32)) < SHARED_FONT_MEM_SIZE && "Shared fonts exceeds 17mb!");
    ASSERT(input[0] == EXPECTED_MAGIC && "Failed to derive key, unexpected magic number");
    const u32 KEY = input[0] ^ EXPECTED_RESULT;
    std::vector<u32> transformed_font(input.size());
    std::transform(input.begin(), input.end(), transformed_font.begin(), [&KEY](u32 font_data) { return Common::swap32(font_data ^ KEY); });
    transformed_font[1] = Common::swap32(transformed_font[1]) ^ KEY;
    std::memcpy(output.data() + offset, transformed_font.data(), transformed_font.size() * sizeof(u32));
    offset += transformed_font.size() * sizeof(u32);
}

void DecryptSharedFontToTTF(const std::vector<u32>& input, std::vector<u8>& output) {
    ASSERT_MSG(input[0] == EXPECTED_MAGIC, "Failed to derive key, unexpected magic number");
    if (input.size() < 2) {
        LOG_ERROR(Service_NS, "Input font is empty");
        return;
    }
    const u32 KEY = input[0] ^ EXPECTED_RESULT;
    std::vector<u32> transformed_font(input.size());
    std::transform(input.begin(), input.end(), transformed_font.begin(), [&KEY](u32 font_data) { return Common::swap32(font_data ^ KEY); });
    std::memcpy(output.data(), transformed_font.data() + 2, (transformed_font.size() - 2) * sizeof(u32));
}

void EncryptSharedFont(const std::vector<u32>& input, std::vector<u8>& output, std::size_t& offset) {
    ASSERT(offset + (input.size() * sizeof(u32)) < SHARED_FONT_MEM_SIZE && "Shared fonts exceeds 17mb!");
    const auto key = Common::swap32(EXPECTED_RESULT ^ EXPECTED_MAGIC);
    std::vector<u32> transformed_font(input.size() + 2);
    transformed_font[0] = Common::swap32(EXPECTED_MAGIC);
    transformed_font[1] = Common::swap32(static_cast<u32>(input.size() * sizeof(u32))) ^ key;
    std::transform(input.begin(), input.end(), transformed_font.begin() + 2, [key](u32 in) { return in ^ key; });
    std::memcpy(output.data() + offset, transformed_font.data(), transformed_font.size() * sizeof(u32));
    offset += transformed_font.size() * sizeof(u32);
}

class INx2FontService final : public ServiceFramework<INx2FontService> {
public:
    explicit INx2FontService(Core::System& system_, Kernel::KTransferMemory* memory_,
                             std::vector<FontRegion> regions_)
        : ServiceFramework{system_, "nx2:pl:font"}, memory{memory_}, regions{std::move(regions_)} {
        memory->Open(kernel);
        static const HandlerBinding functions[] = {
            {0, &INx2FontService::GetFontData},
            {1, &INx2FontService::GetFontDataSet},
        };
        RegisterHandlers(Xspe::nn::pl::sharedresource::detail::IFontService, functions);
    }

    ~INx2FontService() override {
        memory->Close(kernel);
    }

private:
    struct Descriptor {
        u32_le flags;
        u32_le offset;
        u32_le size;
    };
    static_assert(sizeof(Descriptor) == 12);

    void GetFontData(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};
        const u32 type = rp.Pop<u32>() & 0xff;
        const bool found = type < regions.size() && regions[type].size != 0;
        const FontRegion region = found ? regions[type] : EMPTY_REGION;
        LOG_INFO(Service_NS, "Switch 2 font type {}: found {}, offset {:#x}, size {:#x}",
                 type, found, region.offset, region.size);
        IPC::ResponseBuilder rb{ctx, 6};
        rb.Push(ResultSuccess);
        rb.Push<u32>(found ? 1 : 0);
        rb.Push<u32>(0);
        rb.Push<u32>(region.offset);
        rb.Push<u32>(region.size);
    }

    void GetFontDataSet(HLERequestContext& ctx) {
        const auto types = ctx.CanReadBuffer() ? ctx.ReadBuffer() : std::span<const u8>{};
        const auto capacity = ctx.CanWriteBuffer() ? ctx.GetWriteBufferNumElements<Descriptor>() : 0;
        std::vector<Descriptor> descriptors;
        for (const auto type : types) {
            if (descriptors.size() == capacity) {
                break;
            }
            if (type < regions.size() && regions[type].size != 0) {
                descriptors.push_back({0, regions[type].offset, regions[type].size});
            }
        }
        if (!descriptors.empty()) {
            ctx.WriteBuffer(descriptors);
        }
        LOG_INFO(Service_NS, "Switch 2 font set: {} requested, {} available", types.size(),
                 descriptors.size());
        IPC::ResponseBuilder rb{ctx, 4};
        rb.Push(ResultSuccess);
        rb.Push<u32>(descriptors.empty() ? 0 : 1);
        rb.Push<u32>(static_cast<u32>(descriptors.size()));
    }

    Kernel::KTransferMemory* memory;
    std::vector<FontRegion> regions;
};

struct IPlatformServiceManager::Impl {
    const FontRegion& GetSharedFontRegion(std::size_t index) const {
        return index < shared_font_regions.size() ? shared_font_regions[index] : EMPTY_REGION;
    }
    boost::container::static_vector<FontRegion, 8> shared_font_regions;
    boost::container::static_vector<FontRegion, 8> builtin_font_regions;
    boost::container::static_vector<u32, 8> builtin_font_sources;
    std::vector<u8> builtin_standard_font;
    u32 builtin_font_memory_size{};
    Kernel::KSharedMemory* builtin_font_memory{};
    std::array<u8, SHARED_FONT_MEM_SIZE> shared_font;
};

IPlatformServiceManager::IPlatformServiceManager(Core::System& system_, const char* service_name_)
    : ServiceFramework{system_, service_name_}, impl{std::make_unique<Impl>()} {
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&IPlatformServiceManager::RequestLoad>},
        {1, D<&IPlatformServiceManager::GetLoadState>},
        {2, D<&IPlatformServiceManager::GetSize>},
        {3, D<&IPlatformServiceManager::GetSharedMemoryAddressOffset>},
        {4, D<&IPlatformServiceManager::GetSharedMemoryNativeHandle>},
        {5, D<&IPlatformServiceManager::GetSharedFontInOrderOfPriority>},
        {6, D<&IPlatformServiceManager::GetSharedFontInOrderOfPriority>},
        {2100, &IPlatformServiceManager::RequestLoadNxFont},
        {2000, &IPlatformServiceManager::GetBuiltInFontSharedMemory},
        {2010, &IPlatformServiceManager::GetBuiltInFontData},
        {2020, &IPlatformServiceManager::GetBuiltInFontDataSet},
    };
    // clang-format on
    RegisterHandlers(Xspe::nn::pl::detail::IPlatformServiceManagerForSystem, functions);

    auto& fsc = system.GetFileSystemController();

    const auto* nand = fsc.GetSystemNANDContents();
    std::size_t offset = 0;
    std::array<FontRegion, SHARED_FONTS.size()> type_regions{};
    for (size_t font_index = 0; font_index < SHARED_FONTS.size(); ++font_index) {
        const auto& font = SHARED_FONTS[font_index];
        FileSys::VirtualFile romfs;
        const auto nca =
            nand->GetEntry(static_cast<u64>(font.first), FileSys::ContentRecordType::Data);
        if (nca) {
            romfs = nca->GetRomFS();
        }

        if (!romfs) {
            romfs = FileSys::SystemArchive::SynthesizeSystemArchive(static_cast<u64>(font.first));
        }

        if (!romfs) {
            LOG_ERROR(Service_NS, "Failed to find or synthesize {:016X}! Skipping", font.first);
            continue;
        }

        const auto extracted_romfs = FileSys::ExtractRomFS(romfs);
        if (!extracted_romfs) {
            LOG_ERROR(Service_NS, "Failed to extract RomFS for {:016X}! Skipping", font.first);
            continue;
        }
        const auto font_fp = extracted_romfs->GetFile(font.second);
        if (!font_fp) {
            LOG_ERROR(Service_NS, "{:016X} has no file \"{}\"! Skipping", font.first, font.second);
            continue;
        }
        std::vector<u32> font_data_u32(font_fp->GetSize() / sizeof(u32));
        font_fp->ReadBytes<u32>(font_data_u32.data(), font_fp->GetSize());
        std::transform(font_data_u32.begin(), font_data_u32.end(), font_data_u32.begin(),
                       Common::swap32);
        const FontRegion region{u32(offset + 8), u32((font_data_u32.size() * sizeof(u32)) - 8)};
        DecryptSharedFont(font_data_u32, impl->shared_font, offset);
        impl->shared_font_regions.push_back(region);
        type_regions[font_index] = region;
    }

    constexpr size_t standard_type = static_cast<size_t>(SharedFontType::JapanUSEuropeStandard);
    constexpr size_t extension_type = static_cast<size_t>(SharedFontType::NintendoExtended);
    if (type_regions[standard_type].size != 0 && type_regions[extension_type].size != 0) {
        const auto font_data = [&](const FontRegion& region) {
            return std::span<const u8>{impl->shared_font.data() + region.offset, region.size};
        };
        impl->builtin_standard_font = MergeGlyphs(font_data(type_regions[standard_type]),
                                                  font_data(type_regions[extension_type]),
                                                  BUTTON_GLYPHS);
    }

    u32 builtin_offset = 0;
    for (size_t type_index = 0; type_index < type_regions.size(); ++type_index) {
        const auto& region = type_regions[type_index];
        const u32 size = type_index == standard_type && !impl->builtin_standard_font.empty()
                             ? static_cast<u32>(impl->builtin_standard_font.size())
                             : region.size;
        impl->builtin_font_sources.push_back(region.offset);
        impl->builtin_font_regions.push_back({builtin_offset, size});
        builtin_offset = Common::AlignUp(builtin_offset + size, 0x1000);
    }
    impl->builtin_font_memory_size = std::max<u32>(builtin_offset, 0x1000);
}

void IPlatformServiceManager::RequestLoadNxFont(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const u32 flags = rp.Pop<u32>();
    const u32 requested_size = rp.Pop<u32>();
    auto transfer_object = ctx.GetObjectFromHandle<Kernel::KTransferMemory>(ctx.GetCopyHandle(0));
    auto* const transfer = transfer_object.GetPointerUnsafe();
    if (!transfer || !transfer->GetOwner()) {
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(Kernel::ResultInvalidHandle);
        return;
    }
    if (requested_size > transfer->GetSize() || requested_size < impl->builtin_font_memory_size) {
        LOG_ERROR(Service_NS, "Font transfer memory too small: requested {:#x}, transfer {:#x}, fonts {:#x}",
                  requested_size, transfer->GetSize(), impl->builtin_font_memory_size);
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(Kernel::ResultInvalidSize);
        return;
    }
    LOG_INFO(Service_NS, "Loading Switch 2 Nx fonts into transfer memory: flags {:#x}, size {:#x}",
             flags, requested_size);
    auto& memory = transfer->GetOwner()->GetMemory();
    const auto address = transfer->GetSourceAddress();
    for (size_t i = 0; i < impl->builtin_font_regions.size(); ++i) {
        const auto& region = impl->builtin_font_regions[i];
        if (region.size != 0) {
            memory.WriteBlock(address + region.offset,
                              impl->shared_font.data() + impl->builtin_font_sources[i], region.size);
        }
    }
    std::vector<FontRegion> regions{impl->builtin_font_regions.begin(),
                                    impl->builtin_font_regions.end()};
    IPC::ResponseBuilder rb{ctx, 2, 0, 1};
    rb.Push(ResultSuccess);
    rb.PushIpcInterface<INx2FontService>(ctx, system, transfer, std::move(regions));
}

void IPlatformServiceManager::GetBuiltInFontSharedMemory(HLERequestContext& ctx) {
    LOG_WARNING(Service_NS, "(STUBBED) Switch 2 GetBuiltInFontSharedMemory, {:#x} bytes",
                impl->builtin_font_memory_size);
    if (impl->builtin_font_memory == nullptr) {
        auto* const memory = Kernel::KSharedMemory::Create(kernel);
        if (const Result result = memory->Initialize(kernel, system.DeviceMemory(), nullptr,
                                                     Kernel::Svc::MemoryPermission::None,
                                                     Kernel::Svc::MemoryPermission::Read,
                                                     impl->builtin_font_memory_size);
            result.IsError()) {
            LOG_ERROR(Service_NS, "Failed to make {:#x} bytes of built-in font memory: {:#x}",
                      impl->builtin_font_memory_size, result.raw);
            memory->Close(kernel);
            IPC::ResponseBuilder rb{ctx, 2};
            rb.Push(result);
            return;
        }
        Kernel::KSharedMemory::Register(kernel, memory);
        u8* const data = memory->GetPointer();
        std::memset(data, 0, impl->builtin_font_memory_size);
        for (size_t i = 0; i < impl->builtin_font_regions.size(); ++i) {
            const u8* source = impl->shared_font.data() + impl->builtin_font_sources[i];
            if (i == static_cast<size_t>(SharedFontType::JapanUSEuropeStandard) &&
                !impl->builtin_standard_font.empty()) {
                source = impl->builtin_standard_font.data();
            }
            std::memcpy(data + impl->builtin_font_regions[i].offset, source,
                        impl->builtin_font_regions[i].size);
        }
        impl->builtin_font_memory = memory;
    }
    IPC::ResponseBuilder rb{ctx, 3, 1};
    rb.Push(ResultSuccess);
    rb.Push<u32>(impl->builtin_font_memory_size);
    rb.PushCopyObjects(ctx, *impl->builtin_font_memory);
}

void IPlatformServiceManager::GetBuiltInFontData(HLERequestContext& ctx) {
    IPC::RequestParser rp{ctx};
    const u32 args = rp.Pop<u32>();
    const u32 type = args & 0xff;
    const bool flag = ((args >> 8) & 1) != 0;
    const auto& regions = impl->builtin_font_regions;
    const bool found = type < regions.size() && regions[type].size != 0;
    const FontRegion region = found ? regions[type] : EMPTY_REGION;
    LOG_WARNING(Service_NS, "(STUBBED) Switch 2 GetBuiltInFontData type={} flag={} -> offset={:#x} size={:#x}",
                type, flag, region.offset, region.size);
    IPC::ResponseBuilder rb{ctx, 2 + 6};
    rb.Push(ResultSuccess);
    rb.Push<u32>(found ? 1 : 0);
    rb.Push<u32>(0);
    rb.Push<u32>(region.offset);
    rb.Push<u32>(region.size);
    rb.Push<u32>(0);
    rb.Push<u32>(0);
}

void IPlatformServiceManager::GetBuiltInFontDataSet(HLERequestContext& ctx) {
    struct Descriptor {
        u32_le flags;
        u32_le offset;
        u32_le size;
    };
    static_assert(sizeof(Descriptor) == 12);
    const auto all_types = ctx.ReadBuffer();
    const auto types = all_types.first((std::min<std::size_t>)(all_types.size(), 6));
    const auto capacity = std::min<std::size_t>(6, ctx.GetWriteBufferSize() / sizeof(Descriptor));
    const auto& regions = impl->builtin_font_regions;
    std::vector<Descriptor> descriptors;
    for (const u8 type : types) {
        if (descriptors.size() == capacity) {
            break;
        }
        if (type < regions.size() && regions[type].size != 0) {
            descriptors.push_back({0, regions[type].offset, regions[type].size});
        }
    }
    if (!descriptors.empty()) {
        ctx.WriteBuffer(descriptors);
    }
    LOG_DEBUG(Service_NS, "Switch 2 GetBuiltInFontDataSet: {} types requested, {} found",
              types.size(), descriptors.size());
    IPC::ResponseBuilder rb{ctx, 4};
    rb.Push(ResultSuccess);
    rb.Push<u32>(descriptors.empty() ? 0 : 1);
    rb.Push<u32>(static_cast<u32>(descriptors.size()));
}

IPlatformServiceManager::~IPlatformServiceManager() {
    if (impl->builtin_font_memory != nullptr) {
        impl->builtin_font_memory->Close(kernel);
    }
}

Result IPlatformServiceManager::RequestLoad(SharedFontType type) {
    LOG_DEBUG(Service_NS, "called, shared_font_type={}", type);
    R_SUCCEED();
}

Result IPlatformServiceManager::GetLoadState(Out<LoadState> out_load_state, SharedFontType type) {
    LOG_DEBUG(Service_NS, "called, shared_font_type={}", type);
    *out_load_state = LoadState::Loaded;
    R_SUCCEED();
}

Result IPlatformServiceManager::GetSize(Out<u32> out_size, SharedFontType type) {
    LOG_DEBUG(Service_NS, "called, shared_font_type={}", type);
    *out_size = impl->GetSharedFontRegion(static_cast<size_t>(type)).size;
    R_SUCCEED();
}

Result IPlatformServiceManager::GetSharedMemoryAddressOffset(Out<u32> out_shared_memory_offset,
                                                             SharedFontType type) {
    LOG_DEBUG(Service_NS, "called, shared_font_type={}", type);
    *out_shared_memory_offset = impl->GetSharedFontRegion(static_cast<size_t>(type)).offset;
    R_SUCCEED();
}

Result IPlatformServiceManager::GetSharedMemoryNativeHandle(OutCopyHandle<Kernel::KSharedMemory> out_shared_memory_native_handle) {
    LOG_DEBUG(Service_NS, "called");

    std::memcpy(kernel.GetFontSharedMem().GetPointer(), impl->shared_font.data(), impl->shared_font.size());

    *out_shared_memory_native_handle = &kernel.GetFontSharedMem();
    R_SUCCEED();
}

Result IPlatformServiceManager::GetSharedFontInOrderOfPriority(
    OutArray<u32, BufferAttr_HipcMapAlias> out_font_codes,
    OutArray<u32, BufferAttr_HipcMapAlias> out_font_offsets,
    OutArray<u32, BufferAttr_HipcMapAlias> out_font_sizes, Out<bool> out_fonts_are_loaded,
    Out<u32> out_font_count, Set::LanguageCode language_code) {
    LOG_DEBUG(Service_NS, "called, language_code={:#x}", language_code);

    constexpr size_t MaxElementCount = 6;

    const auto max_size = (std::min)({MaxElementCount, out_font_codes.size(), out_font_offsets.size(),
                                    out_font_sizes.size(), impl->shared_font_regions.size()});

    for (size_t i = 0; i < max_size; i++) {
        auto& region = impl->GetSharedFontRegion(i);

        out_font_codes[i] = static_cast<u32>(i);
        out_font_offsets[i] = region.offset;
        out_font_sizes[i] = region.size;
    }

    *out_fonts_are_loaded = true;
    *out_font_count = static_cast<u32>(max_size);
    R_SUCCEED();
}

}

namespace Service::NS {

IQueryService::~IQueryService() = default;

Result IQueryService::QueryPlayStatisticsByApplicationIdAndUserAccountId(
    Out<PlayStatistics> out_play_statistics, bool unknown, u64 application_id, Uid account_id) {
    *out_play_statistics = {
        .application_id = application_id,
        .total_launches = 1,
    };

    LOG_WARNING(Service_NS, "(STUBBED) called. unknown={}. application_id={:016X}, account_id={}",
                unknown, application_id, account_id.uuid.FormattedString());
    R_SUCCEED();
}

Result IQueryService::QueryLastPlayTime(
    Out<s32> out_entries, u8 unknown,
    OutArray<LastPlayTime, BufferAttr_HipcMapAlias> out_last_play_times,
    InArray<s32, BufferAttr_HipcMapAlias> application_ids) {
    *out_entries = 1;
    *out_last_play_times = {};
    R_SUCCEED();
}

Result IQueryService::QueryApplicationPlayStatisticsForSystem(
    Out<s32> out_entries, u8 flag,
    OutArray<ApplicationPlayStatistics, BufferAttr_HipcMapAlias> out_stats,
    InArray<u64, BufferAttr_HipcMapAlias> application_ids) {
    const size_t count = std::min(out_stats.size(), application_ids.size());
    s32 written = 0;
    for (size_t i = 0; i < count; ++i) {
        const u64 app_id = application_ids[i];
        ApplicationPlayStatistics stats{};
        stats.application_id = app_id;
        stats.play_time_ns = play_time_manager->GetPlayTime(app_id) * 1'000'000'000ULL;
        stats.launch_count = Core::LaunchTimestampCache::GetLaunchCount(app_id);
        out_stats[i] = stats;
        ++written;
    }
    *out_entries = written;
    LOG_DEBUG(Service_NS, "called, entries={} flag={}", written, flag);
    R_SUCCEED();
}

Result IQueryService::QueryApplicationPlayStatisticsByUserAccountIdForSystem(
    Out<s32> out_entries, u8 flag, Common::UUID user_id,
    OutArray<ApplicationPlayStatistics, BufferAttr_HipcMapAlias> out_stats,
    InArray<u64, BufferAttr_HipcMapAlias> application_ids) {
    return QueryApplicationPlayStatisticsForSystem(out_entries, flag, out_stats, application_ids);
}

}

namespace Service::NS {

namespace {

void JPGToMemory(void* context, void* data, int size) {
    auto* buffer = static_cast<std::vector<u8>*>(context);
    const auto* char_data = static_cast<const u8*>(data);
    buffer->insert(buffer->end(), char_data, char_data + size);
}

void SanitizeJPEGImageSize(std::vector<u8>& image) {
    constexpr std::size_t max_jpeg_image_size = 0x20000;
    constexpr int profile_dimensions = 174;
    int original_width, original_height, color_channels;

    auto* plain_image =
        stbi_load_from_memory(image.data(), static_cast<int>(image.size()), &original_width,
                              &original_height, &color_channels, STBI_rgb);

    if (plain_image == nullptr) {
        LOG_ERROR(Service_NS, "Failed to load JPEG for sanitization.");
        return;
    }

    if (original_width != profile_dimensions || original_height != profile_dimensions) {
        std::vector<u8> out_image(profile_dimensions * profile_dimensions * STBI_rgb);
        stbir_resize_uint8_srgb(plain_image, original_width, original_height, 0, out_image.data(),
                                profile_dimensions, profile_dimensions, 0, STBI_rgb, 0,
                                STBIR_FILTER_BOX);
        image.clear();
        if (!stbi_write_jpg_to_func(JPGToMemory, &image, profile_dimensions, profile_dimensions,
                                    STBI_rgb, out_image.data(), 90)) {
            LOG_ERROR(Service_NS, "Failed to resize the user provided image.");
        }
    }

    stbi_image_free(plain_image);

    if (image.size() > max_jpeg_image_size) {
        image.resize(max_jpeg_image_size);
    }
}

FileSys::PatchManager::Metadata GetApplicationControlMetadata(Core::System& system,
                                                              u64 application_id) {
    const FileSys::PatchManager pm{application_id, system.GetFileSystemController(),
                                   system.GetContentProvider()};
    auto control = pm.GetControlMetadata();
    if (control.first == nullptr) {
        auto loader =
            FileSys::PatchManager::GetRunningApplicationLoaderMetadata(system, application_id);
        if (loader.first != nullptr) {
            control = std::move(loader);
        }
    }
    return control;
}

}


class IAsyncValue final : public ServiceFramework<IAsyncValue> {
public:
    explicit IAsyncValue(Core::System& system_, s32 offset, s32 size)
        : ServiceFramework{system_, "IAsyncValue"}
        , service_context{system_, "IAsyncValue"}
        , data_offset{offset}
        , data_size{size}
    {
        static const HandlerBinding functions[] = {
            {0, D<&IAsyncValue::GetSize>},
            {1, D<&IAsyncValue::Get>},
            {2, D<&IAsyncValue::Cancel>},
            {3, D<&IAsyncValue::GetErrorContext>},
        };
        RegisterHandlers(Xspe::nn::nim::detail::IAsyncValue, functions);
        completion_event = service_context.CreateEvent("IAsyncValue:Completion");
        completion_event->GetReadableEvent().Signal(system.Kernel());
    }

    ~IAsyncValue() override {
        service_context.CloseEvent(completion_event);
    }

    Kernel::KReadableEvent& ReadableEvent() const {
        return completion_event->GetReadableEvent();
    }

private:
    Result GetSize(Out<s64> out_data_size) {
        LOG_DEBUG(Service_NS, "called");
        *out_data_size = data_size;
        R_SUCCEED();
    }
    Result Get(OutBuffer<BufferAttr_HipcMapAlias> out_data_offset) {
        LOG_DEBUG(Service_NS, "called");
        std::memcpy(out_data_offset.data(), &data_offset, sizeof(s32));
        R_SUCCEED();
    }
    Result Cancel() {
        LOG_DEBUG(Service_NS, "called");
        R_SUCCEED();
    }
    Result GetErrorContext() {
        LOG_DEBUG(Service_NS, "called");
        R_SUCCEED();
    }
    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* completion_event{};
    s32 data_offset;
    s32 data_size;
};

IReadOnlyApplicationControlDataInterface::~IReadOnlyApplicationControlDataInterface() = default;

Result IReadOnlyApplicationControlDataInterface::GetApplicationControlData(
    OutBuffer<BufferAttr_HipcMapAlias> out_buffer, Out<u32> out_actual_size,
    ApplicationControlSource application_control_source, u64 application_id) {
    LOG_INFO(Service_NS, "called with control_source={}, application_id={:016X}",
             application_control_source, application_id);

    const auto control = GetApplicationControlMetadata(system, application_id);
    const auto size = out_buffer.size();

    const auto icon_size = control.second ? control.second->GetSize() : 0;
    const auto total_size = sizeof(FileSys::RawNACP) + icon_size;

    if (size < total_size) {
        LOG_ERROR(Service_NS, "output buffer is too small! (actual={:016X}, expected_min=0x4000)", size);
        R_THROW(ResultUnknown);
    }

    if (control.first != nullptr) {
        const auto bytes = control.first->GetRawBytes();
        std::memcpy(out_buffer.data(), bytes.data(), bytes.size());
    } else {
        LOG_WARNING(Service_NS, "missing NACP data for application_id={:016X}, defaulting to zero", application_id);
        std::memset(out_buffer.data(), 0, sizeof(FileSys::RawNACP));
    }

    if (control.second != nullptr) {
        control.second->Read(out_buffer.data() + sizeof(FileSys::RawNACP), icon_size);
    } else {
        LOG_WARNING(Service_NS, "missing icon data for application_id={:016X}", application_id);
    }

    *out_actual_size = static_cast<u32>(total_size);
    R_SUCCEED();
}

Result IReadOnlyApplicationControlDataInterface::GetApplicationDesiredLanguage(
    Out<ApplicationLanguage> out_desired_language, u32 supported_languages) {
    LOG_INFO(Service_NS, "called with supported_languages={:08X}", supported_languages);

    const auto language_code =
        Set::GetLanguageCodeFromIndex(static_cast<s32>(Settings::values.language_index.GetValue()));

    const auto application_language = ConvertToApplicationLanguage(language_code);
    if (application_language == std::nullopt) {
        LOG_ERROR(Service_NS, "Could not convert application language! language_code={}", language_code);
        R_THROW(Service::NS::ResultApplicationLanguageNotFound);
    }
    const auto priority_list = GetApplicationLanguagePriorityList(*application_language);
    if (!priority_list) {
        LOG_ERROR(Service_NS, "Could not find application language priorities! application_language={}", *application_language);
        R_THROW(Service::NS::ResultApplicationLanguageNotFound);
    }

    for (const auto lang : *priority_list) {
        const auto supported_flag = GetSupportedLanguageFlag(lang);
        if (supported_languages == 0 || (supported_languages & supported_flag) == supported_flag) {
            *out_desired_language = lang;
            R_SUCCEED();
        }
    }

    LOG_ERROR(Service_NS, "Could not find a valid language! supported_languages={:08X}",
              supported_languages);
    R_THROW(Service::NS::ResultApplicationLanguageNotFound);
}

Result IReadOnlyApplicationControlDataInterface::ConvertApplicationLanguageToLanguageCode(
    Out<u64> out_language_code, ApplicationLanguage application_language) {
    const auto language_code = ConvertToLanguageCode(application_language);
    if (language_code == std::nullopt) {
        LOG_ERROR(Service_NS, "Language not found! application_language={}", application_language);
        R_THROW(Service::NS::ResultApplicationLanguageNotFound);
    }

    *out_language_code = static_cast<u64>(*language_code);
    R_SUCCEED();
}

Result IReadOnlyApplicationControlDataInterface::GetApplicationControlData2(
    OutBuffer<BufferAttr_HipcMapAlias> out_buffer, Out<u64> out_total_size,
    ApplicationControlSource application_control_source, u8 flag1, u8 flag2, u64 application_id) {
    LOG_INFO(Service_NS, "called with control_source={}, flags=({:02X},{:02X}), application_id={:016X}",
             application_control_source, flag1, flag2, application_id);

    const auto control = GetApplicationControlMetadata(system, application_id);
    const auto size = out_buffer.size();

    const auto nacp_size = sizeof(FileSys::RawNACP);

    if (size < nacp_size) {
        LOG_ERROR(Service_NS, "output buffer is too small! (actual={:016X}, expected_min={:08X})", size, nacp_size);
        R_THROW(ResultUnknown);
    }

    if (control.first != nullptr) {
        const auto bytes = control.first->GetRawBytes();
        const auto copy_len = (std::min)(static_cast<size_t>(bytes.size()), static_cast<size_t>(nacp_size));
        std::memcpy(out_buffer.data(), bytes.data(), copy_len);
        if (copy_len < nacp_size) {
            std::memset(out_buffer.data() + copy_len, 0, nacp_size - copy_len);
        }
    } else {
        LOG_WARNING(Service_NS, "missing NACP data for application_id={:016X}", application_id);
        std::memset(out_buffer.data(), 0, nacp_size);
    }

    const auto icon_area_size = size - nacp_size;
    std::vector<u8> final_icon_data;

    if (control.second != nullptr) {
        size_t full_size = control.second->GetSize();
        if (full_size > 0) {
            final_icon_data.resize(full_size);
            control.second->Read(final_icon_data.data(), full_size);

            if (flag1 == 1) {
                SanitizeJPEGImageSize(final_icon_data);
            }
        }
    }

    size_t available_icon_bytes = final_icon_data.size();

    if (icon_area_size > 0) {
        const size_t to_copy = (std::min)(available_icon_bytes, icon_area_size);

        if (to_copy > 0) {
            std::memcpy(out_buffer.data() + nacp_size, final_icon_data.data(), to_copy);
        }

        if (to_copy < icon_area_size) {
            std::memset(out_buffer.data() + nacp_size + to_copy, 0, icon_area_size - to_copy);
        }
    }

    const u32 total_available = static_cast<u32>(nacp_size + available_icon_bytes);

    *out_total_size = (static_cast<u64>(total_available) << 32) | static_cast<u64>(flag1);
    R_SUCCEED();
}

void IReadOnlyApplicationControlDataInterface::ListApplicationIcon(HLERequestContext& ctx) {
    LOG_WARNING(Service_NS, "(stubbed)");
    const auto app_ids_buffer = ctx.ReadBuffer();
    const u64 app_count = app_ids_buffer.size() / sizeof(u64);
    auto t_mem_obj = ctx.GetObjectFromHandle<Kernel::KTransferMemory>(ctx.GetCopyHandle(0));
    auto* t_mem = t_mem_obj.GetPointerUnsafe();
    size_t out_length = 0;
    if (t_mem != nullptr && t_mem->GetOwner() != nullptr && app_count > 0) {
        auto& memory = t_mem->GetOwner()->GetMemory();
        const auto t_mem_address = t_mem->GetSourceAddress();
        memory.WriteBlock(t_mem_address + out_length, &app_count, sizeof(u64));
        out_length += sizeof(u64);
        ASSERT(out_length <= t_mem->GetSize());
        for (size_t i = 0; i < app_count; ++i) {
            const u64 app_id = app_ids_buffer[i];
            const FileSys::PatchManager pm{app_id, system.GetFileSystemController(), system.GetContentProvider()};
            if (const auto control = pm.GetControlMetadata(); control.second) {
                u64 full_size = control.second->GetSize();
                memory.WriteBlock(t_mem_address + out_length, &full_size, sizeof(u64));
            }
            out_length += sizeof(u64);
            ASSERT(out_length <= t_mem->GetSize());
        }
        for (size_t i = 0; i < app_count; ++i) {
            const u64 app_id = app_ids_buffer[i];
            const FileSys::PatchManager pm{app_id, system.GetFileSystemController(), system.GetContentProvider()};
            if (const auto control = pm.GetControlMetadata(); control.second) {
                if (auto const full_size = control.second->GetSize(); full_size > 0) {
                    std::vector<u8> full_icon_data(full_size);
                    control.second->Read(full_icon_data.data(), full_size, 0);
                    memory.WriteBlock(t_mem_address + out_length, full_icon_data.data(), full_size);
                    out_length += full_size;
                    ASSERT(out_length <= t_mem->GetSize());
                }
            }
        }
    }
    auto async_value = std::make_shared<IAsyncValue>(system, 0, s32(out_length));
    IPC::ResponseBuilder rb{ctx, 2, 1, 1};
    rb.Push(ResultSuccess);
    rb.PushCopyObjects(ctx, async_value->ReadableEvent());
    rb.PushIpcInterface(ctx, std::move(async_value));
}

void IReadOnlyApplicationControlDataInterface::ListApplicationTitle(HLERequestContext& ctx) {
    const auto app_ids_buffer = ctx.ReadBuffer();
    const size_t app_count = app_ids_buffer.size() / sizeof(u64);

    std::vector<u64> application_ids(app_count);
    if (app_count > 0) {
        std::memcpy(application_ids.data(), app_ids_buffer.data(), app_count * sizeof(u64));
    }

    auto t_mem_obj = ctx.GetObjectFromHandle<Kernel::KTransferMemory>(ctx.GetCopyHandle(0));
    auto* t_mem = t_mem_obj.GetPointerUnsafe();
    constexpr size_t title_entry_size = sizeof(FileSys::LanguageEntry);
    const size_t total_data_size = app_count * title_entry_size;
    constexpr s32 data_offset = 0;
    if (t_mem != nullptr && app_count > 0) {
        auto& memory = system.ApplicationMemory();
        const auto t_mem_address = t_mem->GetSourceAddress();
        for (size_t i = 0; i < app_count; ++i) {
            const u64 app_id = application_ids[i];
            const FileSys::PatchManager pm{app_id, system.GetFileSystemController(),
                                           system.GetContentProvider()};
            const auto control = pm.GetControlMetadata();
            FileSys::LanguageEntry entry{};
            if (control.first != nullptr) {
                entry = control.first->GetLanguageEntry();
            }
            const size_t offset = i * title_entry_size;
            memory.WriteBlock(t_mem_address + offset, &entry, title_entry_size);
        }
    }
    auto async_value = std::make_shared<IAsyncValue>(system, data_offset, s32(total_data_size));
    IPC::ResponseBuilder rb{ctx, 2, 1, 1};
    rb.Push(ResultSuccess);
    rb.PushCopyObjects(ctx, async_value->ReadableEvent());
    rb.PushIpcInterface(ctx, std::move(async_value));
}

Result IReadOnlyApplicationControlDataInterface::GetApplicationControlData3(OutBuffer<BufferAttr_HipcMapAlias> out_buffer, Out<u32> out_flags_a, Out<u32> out_flags_b, Out<u32> out_actual_size, ApplicationControlSource application_control_source, u8 flag1, u8 flag2, u64 application_id) {
    LOG_INFO(Service_NS, "called with control_source={}, flags=({:02X},{:02X}), application_id={:016X}",
             application_control_source, flag1, flag2, application_id);

    const auto control = GetApplicationControlMetadata(system, application_id);
    const auto size = out_buffer.size();

    const auto nacp_size = sizeof(FileSys::RawNACP);

    if (size < nacp_size) {
        LOG_ERROR(Service_NS, "output buffer is too small! (actual={:016X}, expected_min={:08X})",
                  size, nacp_size);
        R_THROW(ResultUnknown);
    }

    if (control.first != nullptr) {
        const auto bytes = control.first->GetRawBytes();
        const auto copy_len = (std::min)(static_cast<size_t>(bytes.size()), static_cast<size_t>(nacp_size));
        std::memcpy(out_buffer.data(), bytes.data(), copy_len);
        if (copy_len < nacp_size) {
            std::memset(out_buffer.data() + copy_len, 0, nacp_size - copy_len);
        }
    } else {
        LOG_WARNING(Service_NS, "missing NACP data for application_id={:016X}, defaulting to zero",
                    application_id);
        std::memset(out_buffer.data(), 0, nacp_size);
    }

    const auto icon_area_size = size - nacp_size;
    std::vector<u8> final_icon_data;

    if (control.second != nullptr) {
        size_t full_size = control.second->GetSize();
        if (full_size > 0) {
            final_icon_data.resize(full_size);
            control.second->Read(final_icon_data.data(), full_size);

            if (flag1 == 1) {
                SanitizeJPEGImageSize(final_icon_data);
            }
        }
    }

    size_t available_icon_bytes = final_icon_data.size();

    if (icon_area_size > 0) {
        const size_t to_copy = (std::min)(available_icon_bytes, icon_area_size);
        if (to_copy > 0) {
            std::memcpy(out_buffer.data() + nacp_size, final_icon_data.data(), to_copy);
        }
        if (to_copy < icon_area_size) {
            std::memset(out_buffer.data() + nacp_size + to_copy, 0, icon_area_size - to_copy);
        }
    } else {
        std::memset(out_buffer.data() + nacp_size, 0, icon_area_size);
    }

    const u32 actual_total_size = static_cast<u32>(nacp_size + available_icon_bytes);

    *out_flags_a = 0x10001;
    *out_flags_b = (flag1 == 1) ? 0x10001 : 0;
    *out_actual_size = actual_total_size;

    R_SUCCEED();
}

}

namespace Service::NS {

IReadOnlyApplicationRecordInterface::~IReadOnlyApplicationRecordInterface() = default;

Result IReadOnlyApplicationRecordInterface::HasApplicationRecord(
    Out<bool> out_has_application_record, u64 program_id) {
    LOG_WARNING(Service_NS, "(STUBBED) called, program_id={:016X}", program_id);
    *out_has_application_record = true;
    R_SUCCEED();
}

Result IReadOnlyApplicationRecordInterface::IsDataCorruptedResult(
    Out<bool> out_is_data_corrupted_result, Result result) {
    LOG_WARNING(Service_NS, "(STUBBED) called, result={:#x}", result.GetInnerValue());
    *out_is_data_corrupted_result = false;
    R_SUCCEED();
}

Result IReadOnlyApplicationRecordInterface::ListApplicationRecord(
    OutArray<ApplicationRecord, BufferAttr_HipcMapAlias> out_records, Out<s32> out_count,
    s32 entry_offset) {
    LOG_DEBUG(Service_NS, "delegating to IApplicationManagerInterface::ListApplicationRecord, offset={} limit={}",
              entry_offset, out_records.size());

    R_RETURN(IApplicationManagerInterface(system).ListApplicationRecord(out_records, out_count,
                                                                        entry_offset));
}

}

namespace Service::NS {

IServiceGetterInterface::~IServiceGetterInterface() = default;

Result IServiceGetterInterface::GetDynamicRightsInterface(
    Out<SharedPointer<IDynamicRightsInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IDynamicRightsInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetReadOnlyApplicationControlDataInterface(
    Out<SharedPointer<IReadOnlyApplicationControlDataInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IReadOnlyApplicationControlDataInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetReadOnlyApplicationRecordInterface(
    Out<SharedPointer<IReadOnlyApplicationRecordInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IReadOnlyApplicationRecordInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetECommerceInterface(
    Out<SharedPointer<IECommerceInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IECommerceInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetApplicationVersionInterface(
    Out<SharedPointer<IApplicationVersionInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IApplicationVersionInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetFactoryResetInterface(
    Out<SharedPointer<IFactoryResetInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IFactoryResetInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetAccountProxyInterface(
    Out<SharedPointer<IAccountProxyInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IAccountProxyInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetApplicationManagerInterface(
    Out<SharedPointer<IApplicationManagerInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IApplicationManagerInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetDownloadTaskInterface(
    Out<SharedPointer<IDownloadTaskInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IDownloadTaskInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetContentManagementInterface(
    Out<SharedPointer<IContentManagementInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IContentManagementInterface>(system);
    R_SUCCEED();
}

Result IServiceGetterInterface::GetDocumentInterface(
    Out<SharedPointer<IDocumentInterface>> out_interface) {
    LOG_DEBUG(Service_NS, "called");
    *out_interface = std::make_shared<IDocumentInterface>(system);
    R_SUCCEED();
}

}

namespace Service::NS {

ISystemUpdateControl::~ISystemUpdateControl() = default;

}

namespace Service::NS {

ISystemUpdateInterface::~ISystemUpdateInterface() = default;

Result ISystemUpdateInterface::GetBackgroundNetworkUpdateState(
    Out<BackgroundNetworkUpdateState> out_background_network_update_state) {
    LOG_WARNING(Service_AM, "(STUBBED) called");
    *out_background_network_update_state = BackgroundNetworkUpdateState::None;
    R_SUCCEED();
}

Result ISystemUpdateInterface::OpenSystemUpdateControl(
    Out<SharedPointer<ISystemUpdateControl>> out_system_update_control) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_system_update_control = std::make_shared<ISystemUpdateControl>(system);
    R_SUCCEED();
}

Result ISystemUpdateInterface::GetSystemUpdateNotificationEventForContentDelivery(
    OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_NS, "(STUBBED) called");
    *out_event = update_notification_event.GetHandle();
    R_SUCCEED();
}

}

#include "core/hle/service/ns_ctors.inc"
