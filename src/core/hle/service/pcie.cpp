// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <memory>

#include "core/hle/service/pcie.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/pcie.h"
#include "frontend_common/firmware_manager.h"

namespace Service::PCIe {

class ISession final : public ServiceFramework<ISession> {
public:
    explicit ISession(Core::System& system_);
};

class PCIE final : public ServiceFramework<PCIE> {
public:
    explicit PCIE(Core::System& system_);
};

class PCIE_LOG final : public ServiceFramework<PCIE_LOG> {
public:
    explicit PCIE_LOG(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("pcie", std::make_shared<PCIE>(system));
    if (FirmwareManager::GetFirmwareVersion(system).first.major >= 6) {
        server_manager->RegisterNamedService("pcie:log", std::make_shared<PCIE_LOG>(system));
    }
    ServerManager::RunServer(std::move(server_manager));
}

}

#include "core/hle/service/pcie_ctors.inc"
