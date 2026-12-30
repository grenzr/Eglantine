// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include <memory>

#include "core/hle/service/bpc.h"
#include "core/hle/service/server_manager.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/bpc.h"
#include "core/hle/service/xspe/eglantine.h"

namespace Service::BPC {

class BPC final : public ServiceFramework<BPC> {
public:
    explicit BPC(Core::System& system_);
};

class BPC_R final : public ServiceFramework<BPC_R> {
public:
    explicit BPC_R(Core::System& system_);
};

class BPC_C final : public ServiceFramework<BPC_C> {
public:
    explicit BPC_C(Core::System& system_);
};

class BPC_B final : public ServiceFramework<BPC_B> {
public:
    explicit BPC_B(Core::System& system_);
};

class BPC_W final : public ServiceFramework<BPC_W> {
public:
    explicit BPC_W(Core::System& system_);
};

class BPC_AMS final : public ServiceFramework<BPC_AMS> {
public:
    explicit BPC_AMS(Core::System& system_);
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);

    server_manager->RegisterNamedService("bpc", std::make_shared<BPC>(system), 13);
    server_manager->RegisterNamedService("bpc:r", std::make_shared<BPC_R>(system), 13);
    server_manager->RegisterNamedService("bpc:c", std::make_shared<BPC_C>(system), 13);
    server_manager->RegisterNamedService("bpc:b", std::make_shared<BPC_B>(system), 13);
    server_manager->RegisterNamedService("bpc:w", std::make_shared<BPC_W>(system), 13);
    server_manager->RegisterNamedService("bpc:ams", std::make_shared<BPC_AMS>(system), 4);
    ServerManager::RunServer(std::move(server_manager));
}

}

#include "core/hle/service/bpc_ctors.inc"
