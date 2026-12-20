// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <string>
#include <thread>

#include "core/vr/vr_net.h"

namespace Core::VR {

/// Line-oriented TCP control loop on loopback, so the camera hunt does not need the Qt UI.
/// One command per line, one text response per command. Keeps the connection open until the
/// client closes it or sends `quit`.
class ControlServer {
public:
    static ControlServer& Instance();

    bool Start(u16 port);
    void Stop();
    bool Running() const {
        return running.load(std::memory_order_relaxed);
    }
    u16 Port() const {
        return listen_port;
    }

private:
    ControlServer() = default;
    ~ControlServer() = default;

    void Run();
    void Serve(Net::Socket client);
    std::string Handle(const std::string& line);

    std::atomic_bool running{};
    std::thread worker;
    Net::Socket listen_sock{Net::InvalidSocket};
    /// The connection being served, so that Stop() can end a blocked read.
    std::atomic<Net::Socket> client_sock{Net::InvalidSocket};
    u16 listen_port{};
};

} // namespace Core::VR
