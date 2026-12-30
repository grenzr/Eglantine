// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include "core/hle/kernel/k_event.h"
#include "core/hle/kernel/k_readable_event.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/olsc.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/olsc.h"
#include "core/hle/service/xspe/sprofile.h"

namespace Service::OLSC {

class ISProfileBgAgentForSystemProcess final : public ServiceFramework<ISProfileBgAgentForSystemProcess> {
public:
    explicit ISProfileBgAgentForSystemProcess(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);
    server_manager->RegisterNamedService("olsc:u", std::make_shared<IOlscServiceForApplication>(system));
    server_manager->RegisterNamedService("olsc:s", std::make_shared<IOlscServiceForSystemService>(system));
    server_manager->RegisterNamedService("spbg:sp", std::make_shared<ISProfileBgAgentForSystemProcess>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::OLSC {

IDaemonController::~IDaemonController() = default;

Result IDaemonController::GetApplicationAutoTransferSetting(Out<bool> out_is_enabled,
                                                            Common::UUID user_id,
                                                            u64 application_id) {
    LOG_INFO(Service_OLSC, "called, user_id={} application_id={:016X}", user_id.FormattedString(),
             application_id);
    AppKey key{user_id, application_id};
    const auto it = app_auto_transfer_.find(key);
    *out_is_enabled = (it != app_auto_transfer_.end()) ? it->second : false;
    R_SUCCEED();
}

Result IDaemonController::SetApplicationAutoTransferSetting(bool is_enabled, Common::UUID user_id,
                                                            u64 application_id) {
    LOG_INFO(Service_OLSC, "called, user_id={} application_id={:016X} is_enabled={}",
             user_id.FormattedString(), application_id, is_enabled);
    AppKey key{user_id, application_id};
    app_auto_transfer_[key] = is_enabled;
    R_SUCCEED();
}

Result IDaemonController::GetGlobalAutoUploadSetting(Out<bool> out_is_enabled,
                                                     Common::UUID user_id) {
    LOG_INFO(Service_OLSC, "called, user_id={}", user_id.FormattedString());
    const auto it = global_auto_upload_.find(user_id);
    *out_is_enabled = (it != global_auto_upload_.end()) ? it->second : false;
    R_SUCCEED();
}

Result IDaemonController::SetGlobalAutoUploadSetting(bool is_enabled, Common::UUID user_id) {
    LOG_INFO(Service_OLSC, "called, user_id={} is_enabled={}", user_id.FormattedString(), is_enabled);
    global_auto_upload_[user_id] = is_enabled;
    R_SUCCEED();
}

Result IDaemonController::RunTransferTaskAutonomyRegistration(Common::UUID user_id,
                                                              u64 application_id) {
    LOG_INFO(Service_OLSC, "called, user_id={} application_id={:016X}", user_id.FormattedString(),
             application_id);
    AppKey key{user_id, application_id};
    autonomy_task_status_[key] = 1;
    autonomy_task_status_[key] = 0;
    R_SUCCEED();
}

Result IDaemonController::GetGlobalAutoDownloadSetting(Out<bool> out_is_enabled,
                                                       Common::UUID user_id) {
    LOG_INFO(Service_OLSC, "called, user_id={}", user_id.FormattedString());
    const auto it = global_auto_download_.find(user_id);
    *out_is_enabled = (it != global_auto_download_.end()) ? it->second : false;
    R_SUCCEED();
}

Result IDaemonController::SetGlobalAutoDownloadSetting(bool is_enabled, Common::UUID user_id) {
    LOG_INFO(Service_OLSC, "called, user_id={} is_enabled={}", user_id.FormattedString(), is_enabled);
    global_auto_download_[user_id] = is_enabled;
    R_SUCCEED();
}

Result IDaemonController::StopAutonomyTaskExecution(Out<SharedPointer<IStopperObject>> out_stopper) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");

    *out_stopper = std::make_shared<IStopperObject>(system);
    R_SUCCEED();
}

Result IDaemonController::GetAutonomyTaskStatus(Out<u8> out_status, Common::UUID user_id) {
    LOG_INFO(Service_OLSC, "called, user_id={}", user_id.FormattedString());

    *out_status = 0;
    R_SUCCEED();
}

}

namespace Service::OLSC {

INativeHandleHolder::INativeHandleHolder(Core::System& system_)
    : ServiceFramework{system_, "INativeHandleHolder"}, service_context{system_, "OLSC"} {
    event = service_context.CreateEvent("OLSC::INativeHandleHolder");
    // clang-format off
    static const HandlerBinding functions[] = {
        {0, D<&INativeHandleHolder::GetNativeHandle>},
    };
    // clang-format on

    RegisterHandlers(Xspe::nn::olsc::srv::INativeHandleHolder, functions);
}

INativeHandleHolder::~INativeHandleHolder() {
    service_context.CloseEvent(event);
    event = nullptr;
}

Result INativeHandleHolder::GetNativeHandle(OutCopyHandle<Kernel::KReadableEvent> out_event) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    if (event) {
        event->Signal(system.Kernel());
        *out_event = std::addressof(event->GetReadableEvent());
    } else {
        *out_event = nullptr;
    }
    R_SUCCEED();
}

}

namespace Service::OLSC {

IOlscServiceForApplication::~IOlscServiceForApplication() = default;

Result IOlscServiceForApplication::Initialize(ClientProcessId process_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    initialized = true;
    R_SUCCEED();
}

Result IOlscServiceForApplication::GetSaveDataBackupSetting(Out<u8> out_save_data_backup_setting) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    *out_save_data_backup_setting = 0;
    R_SUCCEED();
}

Result IOlscServiceForApplication::SetSaveDataBackupSettingEnabled(bool enabled,
                                                                   NS::Uid account_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, enabled={}, account_id={}", enabled,
                account_id.uuid.FormattedString());
    R_SUCCEED();
}

}

namespace Service::OLSC {

IOlscServiceForSystemService::~IOlscServiceForSystemService() = default;

Result IOlscServiceForSystemService::GetTransferTaskListController(
    Out<SharedPointer<ITransferTaskListController>> out_interface) {
    LOG_INFO(Service_OLSC, "called");
    *out_interface = std::make_shared<ITransferTaskListController>(system);
    R_SUCCEED();
}

Result IOlscServiceForSystemService::GetRemoteStorageController(
    Out<SharedPointer<IRemoteStorageController>> out_interface) {
    LOG_INFO(Service_OLSC, "called");
    *out_interface = std::make_shared<IRemoteStorageController>(system);
    R_SUCCEED();
}

Result IOlscServiceForSystemService::GetDaemonController(
    Out<SharedPointer<IDaemonController>> out_interface) {
    LOG_INFO(Service_OLSC, "called");
    *out_interface = std::make_shared<IDaemonController>(system);
    R_SUCCEED();
}

Result IOlscServiceForSystemService::GetDataTransferPolicy(
    Out<DataTransferPolicy> out_policy, u64 application_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    DataTransferPolicy policy{};
    policy.upload_policy = 0;
    policy.download_policy = 0;
    *out_policy = policy;
    R_SUCCEED();
}

Result IOlscServiceForSystemService::GetTransferTaskErrorInfo(Out<TransferTaskErrorInfo> out_info,
                                                             Common::UUID uuid, u64 application_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, uuid={} application_id={:016X}",
                uuid.FormattedString(), application_id);

    TransferTaskErrorInfo info{};
    info.uid = uuid;
    info.application_id = application_id;
    info.unknown_0x18 = 0;
    info.reserved_0x19.fill(0);
    info.unknown_0x20 = 0;
    info.error_code = 0;
    info.reserved_0x2C = 0;

    *out_info = info;
    R_SUCCEED();
}

Result IOlscServiceForSystemService::GetOlscServiceForSystemService(
    Out<SharedPointer<IOlscServiceForSystemService>> out_interface) {
    LOG_INFO(Service_OLSC, "called");
    *out_interface = std::static_pointer_cast<IOlscServiceForSystemService>(shared_from_this());
    R_SUCCEED();
}

}

namespace Service::OLSC {

IRemoteStorageController::~IRemoteStorageController() = default;

Result IRemoteStorageController::GetSecondarySave(Out<bool> out_has_secondary_save,
                                                  Out<std::array<u64, 3>> out_unknown,
                                                  u64 application_id) {
    LOG_ERROR(Service_OLSC, "(STUBBED) called, application_id={:016X}", application_id);
    *out_has_secondary_save = false;
    *out_unknown = {};
    R_SUCCEED();
}

Result IRemoteStorageController::GetDataNewnessByApplicationId(Out<u8> out_newness,
                                                              u64 application_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, application_id={:016X}", application_id);
    *out_newness = 0;
    R_SUCCEED();
}

Result IRemoteStorageController::GetDataInfo(Out<std::array<u8, 0x38>> out_data, u64 application_id) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, application_id={:016X}", application_id);
    out_data->fill(0);
    R_SUCCEED();
}

}

namespace Service::OLSC {

IStopperObject::IStopperObject(Core::System& system_) : ServiceFramework{system_, "IStopperObject"} {
}

IStopperObject::~IStopperObject() = default;

}

namespace Service::OLSC {

ITransferTaskListController::~ITransferTaskListController() = default;

Result ITransferTaskListController::GetTransferTaskEndEventNativeHandleHolder(
    Out<SharedPointer<INativeHandleHolder>> out_holder) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    *out_holder = std::make_shared<INativeHandleHolder>(system);
    R_SUCCEED();
}

Result ITransferTaskListController::StopNextTransferTaskExecution(
    Out<SharedPointer<IStopperObject>> out_stopper) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    *out_stopper = std::make_shared<IStopperObject>(system);
    R_SUCCEED();
}

Result ITransferTaskListController::GetTransferTaskStartEventNativeHandleHolder(
    Out<SharedPointer<INativeHandleHolder>> out_holder) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called");
    *out_holder = std::make_shared<INativeHandleHolder>(system);
    R_SUCCEED();
}

Result ITransferTaskListController::GetCurrentTransferTaskInfo(Out<std::array<u8, 0x30>> out_info,
                                                              u8 unknown) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, unknown={:#x}", unknown);
    out_info->fill(0);
    R_SUCCEED();
}

Result ITransferTaskListController::GetTransferTaskProgress() {
    LOG_WARNING(Service_OLSC, "(STUBBED) called.");
    R_SUCCEED();
}

Result ITransferTaskListController::FindTransferTaskInfo(Out<std::array<u8, 0x30>> out_info,
                                                        InBuffer<BufferAttr_HipcAutoSelect> in) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, in_size={}", in.size());
    out_info->fill(0);
    R_SUCCEED();
}

Result ITransferTaskListController::GetTransferTaskCount(Out<u32> out_count, u8 unknown) {
    LOG_WARNING(Service_OLSC, "(STUBBED) called, unknown={:#x}", unknown);
    *out_count = 0;
    R_SUCCEED();
}

}

#include "core/hle/service/olsc_ctors.inc"
