// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

#include "core/core.h"
#include "core/hle/service/gpio.h"
#include "core/hle/service/ipc_helpers.h"
#include "core/hle/service/service.h"
#include "core/hle/service/xspe/gpio.h"

namespace Service::GPIO {

class GPIO final : public ServiceFramework<GPIO> {
public:
    explicit GPIO(Core::System& system_);
    ~GPIO() override = default;
};

void LoopProcess(Core::System& system) {
    auto server_manager = std::make_unique<ServerManager>(system);
    server_manager->RegisterNamedService("gpio", std::make_shared<GPIO>(system));
    ServerManager::RunServer(std::move(server_manager));
}

}

#include "core/hle/service/gpio_ctors.inc"
