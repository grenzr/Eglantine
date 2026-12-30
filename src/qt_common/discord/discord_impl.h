// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2018 Citra Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "discord.h"

#include "qt_common/discord/ipc/discord_ipc.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace Core {
class System;
}

namespace DiscordRPC {

class DiscordImpl final : public DiscordInterface {
public:
    explicit DiscordImpl(Core::System& system_);
    ~DiscordImpl() override;

    void Pause() override;
    void Update() override;

private:
    struct Lookup {
        std::uint64_t generation{};
        std::int64_t start_time{};
        std::string title;
        std::string version;
        std::string title_id;
    };

    static std::string GetGameString(const std::string& title);
    static Ipc::Activity BuildInGameActivity(std::string_view title, std::string_view version,
                                             std::int64_t start_time, std::string_view game_url,
                                             bool has_boxart);
    void Run();
    bool LookupCurrent(std::uint64_t lookup_generation);
    bool ResolveLookup(const Lookup& lookup, Ipc::Activity& activity);

    Core::System& system;
    Ipc::Client ipc;
    std::mutex mutex;
    std::condition_variable cv;
    bool quit{false};
    std::uint64_t generation{0};
    std::optional<Lookup> pending;
    std::thread worker;
};

}
