// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <memory>

#include "common/logging.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/usb.h"
#include "core/hle/service/xspe/usb.h"
#include "frontend_common/firmware_manager.h"

namespace Service::USB {

class IDsInterface final : public ServiceFramework<IDsInterface> {
public:
    explicit IDsInterface(Core::System& system_);
};

class IDsRootSession final : public ServiceFramework<IDsRootSession> {
public:
    explicit IDsRootSession(Core::System& system_);
};

class IClientEpSession final : public ServiceFramework<IClientEpSession> {
public:
    explicit IClientEpSession(Core::System& system_);
};

class IClientIfSession final : public ServiceFramework<IClientIfSession> {
public:
    explicit IClientIfSession(Core::System& system_);
};

class IClientRootSession final : public ServiceFramework<IClientRootSession> {
public:
    explicit IClientRootSession(Core::System& system_);
};

class IPdSession final : public ServiceFramework<IPdSession> {
public:
    explicit IPdSession(Core::System& system_);
};

class IPdManager final : public ServiceFramework<IPdManager> {
public:
    explicit IPdManager(Core::System& system_);

private:
    void OpenSession(HLERequestContext& ctx) {
        LOG_DEBUG(Service_USB, "called");

        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IPdSession>(ctx, system);
    }
};

class IPdCradleSession final : public ServiceFramework<IPdCradleSession> {
public:
    explicit IPdCradleSession(Core::System& system_);
};

class IPdCradleManager final : public ServiceFramework<IPdCradleManager> {
public:
    explicit IPdCradleManager(Core::System& system_);

private:
    void OpenCradleSession(HLERequestContext& ctx) {
        LOG_DEBUG(Service_USB, "called");

        IPC::ResponseBuilder rb{ctx, 2, 0, 1};
        rb.Push(ResultSuccess);
        rb.PushIpcInterface<IPdCradleSession>(ctx, system);
    }
};

class IPmMainService final : public ServiceFramework<IPmMainService> {
public:
    explicit IPmMainService(Core::System& system_);
};

class IPdManufactureManager final : public ServiceFramework<IPdManufactureManager> {
public:
    explicit IPdManufactureManager(Core::System& system_);
};

class IQdbManager final : public ServiceFramework<IQdbManager> {
public:
    explicit IQdbManager(Core::System& system_);
};

class IPmObserverService final : public ServiceFramework<IPmObserverService> {
public:
    explicit IPmObserverService(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("usb:ds", std::make_shared<IDsRootSession>(system));
    server_manager->RegisterNamedService("usb:hs", std::make_shared<IClientRootSession>(system));
    server_manager->RegisterNamedService("usb:pd", std::make_shared<IPdManager>(system), 6);
    server_manager->RegisterNamedService("usb:pd:c", std::make_shared<IPdCradleManager>(system), 4);
    server_manager->RegisterNamedService("usb:pd:m", std::make_shared<IPdManufactureManager>(system));
    server_manager->RegisterNamedService("usb:pm", std::make_shared<IPmMainService>(system), 5);
    if (FirmwareManager::GetFirmwareVersion(system).first.major >= 7) {
        server_manager->RegisterNamedService("usb:qdb", std::make_shared<IQdbManager>(system));
    }
    if (FirmwareManager::GetFirmwareVersion(system).first.major >= 8) {
        server_manager->RegisterNamedService("usb:obsv", std::make_shared<IPmObserverService>(system), 2);
    }
    ServerManager::RunServer(std::move(server_manager));
}

}

#include "core/hle/service/usb_ctors.inc"
