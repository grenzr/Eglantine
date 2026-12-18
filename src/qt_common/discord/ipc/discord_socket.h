// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace DiscordRPC::Ipc {

/// Directories searched for a Discord IPC socket, in connection order.
[[nodiscard]] std::vector<std::string> GetSocketPaths();

/// A blocking client socket for Discord's local IPC channel: a Unix domain
/// socket on POSIX and a named pipe on Windows.
class Socket {
public:
    Socket() = default;
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&&) = delete;
    Socket& operator=(Socket&&) = delete;

    bool Open(const std::string& path);
    void Close();
    [[nodiscard]] bool IsOpen() const;

    bool Write(std::string_view data);

    /// Reads whatever is available. Returns the byte count, 0 on end of
    /// stream, -1 on error, or -2 if no data is available right now.
    [[nodiscard]] std::ptrdiff_t Read(void* data, std::size_t size);

    /// Waits until the socket has data, reached end of stream, or errored.
    [[nodiscard]] bool WaitReadable(std::chrono::milliseconds timeout);

private:
#ifdef _WIN32
    void* handle{nullptr};
#else
    int fd{-1};
#endif
};

} // namespace DiscordRPC::Ipc
