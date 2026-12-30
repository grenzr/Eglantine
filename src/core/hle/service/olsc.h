// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#pragma once

#include <array>

#include "common/container/unordered_map.h"
#include "common/uuid.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/ns.h"
#include "core/hle/service/service.h"

namespace Service::OLSC {

class IStopperObject final : public ServiceFramework<IStopperObject> {
public:
    explicit IStopperObject(Core::System& system_);
    ~IStopperObject() override;
};

}

namespace Service::OLSC {

class IDaemonController final : public ServiceFramework<IDaemonController> {
public:
    explicit IDaemonController(Core::System& system_);
    ~IDaemonController() override;

private:
    Result GetApplicationAutoTransferSetting(Out<bool> out_is_enabled, Common::UUID user_id,
                                             u64 application_id);
    Result SetApplicationAutoTransferSetting(bool is_enabled, Common::UUID user_id,
                                             u64 application_id);

    Result GetGlobalAutoUploadSetting(Out<bool> out_is_enabled, Common::UUID user_id);
    Result SetGlobalAutoUploadSetting(bool is_enabled, Common::UUID user_id);

    Result RunTransferTaskAutonomyRegistration(Common::UUID user_id, u64 application_id);

    Result GetGlobalAutoDownloadSetting(Out<bool> out_is_enabled, Common::UUID user_id);
    Result SetGlobalAutoDownloadSetting(bool is_enabled, Common::UUID user_id);

    Result StopAutonomyTaskExecution(Out<SharedPointer<IStopperObject>> out_stopper);

    Result GetAutonomyTaskStatus(Out<u8> out_status, Common::UUID user_id);

    struct AppKey {
        Common::UUID user_id;
        u64 application_id{};
        friend constexpr bool operator==(const AppKey& a, const AppKey& b) {
            return a.user_id == b.user_id && a.application_id == b.application_id;
        }
    };
    struct AppKeyHash {
        size_t operator()(const AppKey& k) const noexcept {
            size_t h1 = std::hash<Common::UUID>{}(k.user_id);
            size_t h2 = std::hash<u64>{}(k.application_id);
            return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
        }
    };

    ::Common::unordered_map<AppKey, bool, AppKeyHash> app_auto_transfer_{};
    ::Common::unordered_map<Common::UUID, bool> global_auto_upload_{};
    ::Common::unordered_map<Common::UUID, bool> global_auto_download_{};
    ::Common::unordered_map<AppKey, u8, AppKeyHash> autonomy_task_status_{};
};

}

namespace Kernel {
class KReadableEvent;
class KEvent;
}

namespace Service::OLSC {

class INativeHandleHolder final : public ServiceFramework<INativeHandleHolder> {
public:
    explicit INativeHandleHolder(Core::System& system_);
    ~INativeHandleHolder() override;

private:
    Result GetNativeHandle(OutCopyHandle<Kernel::KReadableEvent> out_event);

    Service::KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* event{};
};

}

namespace Core {
class System;
}

namespace Service::OLSC {

void LoopProcess(Core::System& system);

}

namespace Service::OLSC {

class IOlscServiceForApplication final : public ServiceFramework<IOlscServiceForApplication> {
public:
    explicit IOlscServiceForApplication(Core::System& system_);
    ~IOlscServiceForApplication() override;

private:
    Result Initialize(ClientProcessId process_id);
    Result GetSaveDataBackupSetting(Out<u8> out_save_data_backup_setting);
    Result SetSaveDataBackupSettingEnabled(bool enabled, NS::Uid account_id);

    bool initialized{};
};

}

namespace Service::OLSC {

class IDaemonController;
class IRemoteStorageController;
class ITransferTaskListController;

struct DataTransferPolicy {
    u8 upload_policy;
    u8 download_policy;
};

struct TransferTaskErrorInfo {
    Common::UUID uid;
    u64 application_id;
    u8 unknown_0x18;
    std::array<u8, 7> reserved_0x19;
    u64 unknown_0x20;
    u32 error_code;
    u32 reserved_0x2C;
};
static_assert(sizeof(TransferTaskErrorInfo) == 0x30, "TransferTaskErrorInfo has incorrect size.");

class IOlscServiceForSystemService final : public ServiceFramework<IOlscServiceForSystemService> {
public:
    explicit IOlscServiceForSystemService(Core::System& system_);
    ~IOlscServiceForSystemService() override;

private:
    Result GetTransferTaskListController(
        Out<SharedPointer<ITransferTaskListController>> out_interface);
    Result GetRemoteStorageController(Out<SharedPointer<IRemoteStorageController>> out_interface);
    Result GetDaemonController(Out<SharedPointer<IDaemonController>> out_interface);
    Result GetDataTransferPolicy(Out<DataTransferPolicy> out_policy, u64 application_id);
    Result GetTransferTaskErrorInfo(Out<TransferTaskErrorInfo> out_info, Common::UUID uid, u64 application_id);
    Result GetOlscServiceForSystemService(
        Out<SharedPointer<IOlscServiceForSystemService>> out_interface);
};

}

namespace Service::OLSC {

class IRemoteStorageController final : public ServiceFramework<IRemoteStorageController> {
public:
    explicit IRemoteStorageController(Core::System& system_);
    ~IRemoteStorageController() override;

private:
    Result GetSecondarySave(Out<bool> out_has_secondary_save, Out<std::array<u64, 3>> out_unknown,
                            u64 application_id);
    Result GetDataNewnessByApplicationId(Out<u8> out_newness, u64 application_id);
    Result GetDataInfo(Out<std::array<u8, 0x38>> out_data, u64 application_id);
};

}

namespace Service::OLSC {

class INativeHandleHolder;
class IStopperObject;

class ITransferTaskListController final : public ServiceFramework<ITransferTaskListController> {
public:
    explicit ITransferTaskListController(Core::System& system_);
    ~ITransferTaskListController() override;

private:
    Result GetTransferTaskEndEventNativeHandleHolder(Out<SharedPointer<INativeHandleHolder>> out_holder);
    Result GetTransferTaskStartEventNativeHandleHolder(Out<SharedPointer<INativeHandleHolder>> out_holder);
    Result StopNextTransferTaskExecution(Out<SharedPointer<IStopperObject>> out_stopper);
    Result GetTransferTaskCount(Out<u32> out_count, u8 unknown);
    Result GetTransferTaskProgress();
    Result GetCurrentTransferTaskInfo(Out<std::array<u8, 0x30>> out_info, u8 unknown);
    Result FindTransferTaskInfo(Out<std::array<u8, 0x30>> out_info, InBuffer<BufferAttr_HipcAutoSelect> in);
};

}
