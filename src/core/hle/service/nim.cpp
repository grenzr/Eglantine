// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "core/core.h"
#include "core/hle/kernel/k_event.h"
#include "core/hle/service/cmif_serialization.h"
#include "core/hle/service/cmif_types.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/kernel_helpers.h"
#include "core/hle/service/nim.h"
#include "core/hle/service/os.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/nim.h"
#include "core/hle/service/xspe/ntc.h"

namespace Service::NIM {
class IShopServiceAsync final : public ServiceFramework<IShopServiceAsync> {
public:
    explicit IShopServiceAsync(Core::System& system_)
        : ServiceFramework{system_, "IShopServiceAsync"},
          service_context{system_, "IShopServiceAsync"} {
        // clang-format off
        static const HandlerBinding functions[] = {
            {0, D<&IShopServiceAsync::Cancel>},
            {1, D<&IShopServiceAsync::GetSize>},
            {2, D<&IShopServiceAsync::Read>},
            {3, D<&IShopServiceAsync::GetErrorCode>},
            {4, D<&IShopServiceAsync::Request>},
            {5, D<&IShopServiceAsync::Prepare>},
        };
        // clang-format on

        RegisterHandlers(Xspe::nn::nim::detail::IShopServiceAsync, functions);

        completion_event = service_context.CreateEvent("IShopServiceAsync:Completion");
    }

    ~IShopServiceAsync() override {
        CancelImpl();
        service_context.CloseEvent(completion_event);
    }

    Kernel::KReadableEvent* GetEvent() const {
        return &completion_event->GetReadableEvent();
    }

private:
    KernelHelpers::ServiceContext service_context;
    Kernel::KEvent* completion_event;

    std::jthread worker;
    std::atomic<u32> error_code{0};

    std::mutex data_mutex;
    std::vector<u8> download_data;

    void CancelImpl() {
        worker.request_stop();
        if (worker.joinable()) {
            worker.join();
        }
    }

    Result Cancel() {
        LOG_DEBUG(Service_NIM, "called");
        CancelImpl();
        R_SUCCEED();
    }

    Result GetSize(Out<u64> out_size) {
        LOG_DEBUG(Service_NIM, "called");
        std::scoped_lock lock{data_mutex};
        *out_size = download_data.size();
        R_SUCCEED();
    }

    Result Read(Out<u64> out_size, u64 offset, OutBuffer<BufferAttr_HipcAutoSelect> out_buffer) {
        std::scoped_lock lock{data_mutex};

        u64 actual_read = 0;
        if (offset < download_data.size()) {
            actual_read = std::min<u64>(out_buffer.size(), download_data.size() - offset);
            std::memcpy(out_buffer.data(), download_data.data() + offset, actual_read);
        }

        *out_size = actual_read;
        R_SUCCEED();
    }

    Result GetErrorCode(Out<u32> out_error_code) {
        LOG_DEBUG(Service_NIM, "called");
        *out_error_code = error_code.load();
        R_SUCCEED();
    }

    Result Request() {
        LOG_DEBUG(Service_NIM, "(STUBBED) called");
        CancelImpl();

        error_code.store(0);
        completion_event->Clear(system.Kernel());

        {
            std::scoped_lock lock{data_mutex};
            download_data.clear();
        }

        worker = std::jthread([this](const std::stop_token& stop_token) {
            if (stop_token.stop_requested()) {
                error_code.store(1);
            } else {
                std::scoped_lock lock{data_mutex};
                const std::string dummy_response = "{}";
                download_data.assign(dummy_response.begin(), dummy_response.end());
                error_code.store(0);
            }
            completion_event->Signal(system.Kernel());
        });

        R_SUCCEED();
    }

    Result Prepare(InArray<char, BufferAttr_HipcMapAlias> in_path, InArray<char, BufferAttr_HipcMapAlias> in_post) {
        LOG_DEBUG(Service_NIM, "called");
        if (!in_path.empty()) {
            std::string url(in_path.data(), in_path.size());
            LOG_INFO(Service_NIM, "Preparing request for URL: {}", url);
        }
        R_SUCCEED();
    }
};

class IShopServiceAccessor final : public ServiceFramework<IShopServiceAccessor> {
public:
    explicit IShopServiceAccessor(Core::System& system_);

private:
    void CreateAsyncInterface(HLERequestContext& ctx) {LOG_DEBUG(Service_NIM, "called");
        auto async_interface = std::make_shared<IShopServiceAsync>(system);

        IPC::ResponseBuilder rb{ctx, 2, 1, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, async_interface->GetEvent());
        rb.PushIpcInterface<IShopServiceAsync>(ctx, std::move(async_interface));
    }
};

class IShopServiceAccessServer final : public ServiceFramework<IShopServiceAccessServer> {
public:
    explicit IShopServiceAccessServer(Core::System& system_);

private:
    void CreateAccessorInterface(HLERequestContext& ctx) {
        LOG_WARNING(Service_NIM, "(STUBBED) called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IShopServiceAccessor>(ctx, system);
    }
};

class NIM final : public ServiceFramework<NIM> {
public:
    explicit NIM(Core::System& system_);
};

class NIM_ECA final : public ServiceFramework<NIM_ECA> {
public:
    explicit NIM_ECA(Core::System& system_);

private:
    void CreateServerInterface(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "(STUBBED) called");
        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IShopServiceAccessServer>(ctx, system);
    }

    void IsLargeResourceAvailable(HLERequestContext& ctx) {
        IPC::RequestParser rp{ctx};

        const auto unknown{rp.Pop<u64>()};

        LOG_INFO(Service_NIM, "(STUBBED) called, unknown={}", unknown);

        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.Push(false);
    }

    void CreateServerInterface2(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "(STUBBED) called.");

        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IShopServiceAccessServer>(ctx, system);
    }
};

class NIM_SHP final : public ServiceFramework<NIM_SHP> {
public:
    explicit NIM_SHP(Core::System& system_);
};

class IEnsureNetworkClockAvailabilityService final
    : public ServiceFramework<IEnsureNetworkClockAvailabilityService> {
public:
    explicit IEnsureNetworkClockAvailabilityService(Core::System& system_)
        : ServiceFramework{system_, "IEnsureNetworkClockAvailabilityService"},
          service_context{system_, "IEnsureNetworkClockAvailabilityService"} {
        static const HandlerBinding functions[] = {
            {0, &IEnsureNetworkClockAvailabilityService::StartTask},
            {1, &IEnsureNetworkClockAvailabilityService::GetFinishNotificationEvent},
            {2, &IEnsureNetworkClockAvailabilityService::GetResult},
            {3, &IEnsureNetworkClockAvailabilityService::Cancel},
            {4, &IEnsureNetworkClockAvailabilityService::IsProcessing},
            {5, &IEnsureNetworkClockAvailabilityService::GetServerTime},
        };
        RegisterHandlers(Xspe::nn::ntc::detail::service::IEnsureNetworkClockAvailabilityService, functions);

        finished_event =
            service_context.CreateEvent("IEnsureNetworkClockAvailabilityService:FinishEvent");
    }

    ~IEnsureNetworkClockAvailabilityService() override {
        service_context.CloseEvent(finished_event);
    }

private:
    void StartTask(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");
        finished_event->Signal(system.Kernel());
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void GetFinishNotificationEvent(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");

        IPC::ResponseBuilder rb{ctx, 2, 1};
        rb.Push(ResultSuccess);
        rb.PushCopyObjects(ctx, finished_event->GetReadableEvent());
    }

    void GetResult(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");

        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void Cancel(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");
        finished_event->Clear(system.Kernel());
        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void IsProcessing(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");

        IPC::ResponseBuilder rb{ctx, 3};
        rb.Push(ResultSuccess);
        rb.PushRaw<u32>(0);
    }

    void GetServerTime(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");

        const s64 server_time{std::chrono::duration_cast<std::chrono::seconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count()};
        IPC::ResponseBuilder rb{ctx, 4};
        rb.Push(ResultSuccess);
        rb.PushRaw<s64>(server_time);
    }

    KernelHelpers::ServiceContext service_context;

    Kernel::KEvent* finished_event;
};

class NTC final : public ServiceFramework<NTC> {
public:
    explicit NTC(Core::System& system_);

private:
    void OpenEnsureNetworkClockAvailabilityService(HLERequestContext& ctx) {
        LOG_DEBUG(Service_NIM, "called");

        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IEnsureNetworkClockAvailabilityService>(ctx, system);
    }

    void SuspendAutonomicTimeCorrection(HLERequestContext& ctx) {
        LOG_WARNING(Service_NIM, "(STUBBED) called");

        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }

    void ResumeAutonomicTimeCorrection(HLERequestContext& ctx) {
        LOG_WARNING(Service_NIM, "(STUBBED) called");

        IPC::ResponseBuilder rb{ctx, 2};
        rb.Push(ResultSuccess);
    }
};

class NIM_ECAS final : public ServiceFramework<NIM_ECAS> {
public:
    explicit NIM_ECAS(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("nim", std::make_shared<NIM>(system));
    server_manager->RegisterNamedService("nim:eca", std::make_shared<NIM_ECA>(system));
    server_manager->RegisterNamedService("nim:ecas", std::make_shared<NIM_ECAS>(system));
    server_manager->RegisterNamedService("nim:shp", std::make_shared<NIM_SHP>(system));
    server_manager->RegisterNamedService("ntc", std::make_shared<NTC>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

#include "core/hle/service/nim_ctors.inc"
