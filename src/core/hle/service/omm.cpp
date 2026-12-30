// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2024 yuzu Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include "core/hle/service/omm.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/xspe/idle.h"
#include "core/hle/service/xspe/omm.h"
#include "core/hle/service/xspe/spsm.h"

namespace Service::OMM {

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("idle:sys",
                                         std::make_shared<IPolicyManagerSystem>(system));
    server_manager->RegisterNamedService("omm", std::make_shared<IOperationModeManager>(system));
    server_manager->RegisterNamedService("spsm", std::make_shared<IPowerStateInterface>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

namespace Service::OMM {

IOperationModeManager::~IOperationModeManager() = default;

}

namespace Service::OMM {

IPolicyManagerSystem::~IPolicyManagerSystem() = default;

}

namespace Service::OMM {

IPowerStateInterface::~IPowerStateInterface() = default;

}

#include "core/hle/service/omm_ctors.inc"
