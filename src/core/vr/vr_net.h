// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Minimal socket shim. The VR harness runs its own UDP pose receive and TCP control loop,
// so it does not depend on the Qt frontend or on any service already in the tree.

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace Core::VR::Net {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket InvalidSocket = INVALID_SOCKET;
inline void Close(Socket s) {
    closesocket(s);
}
#else
using Socket = int;
constexpr Socket InvalidSocket = -1;
inline void Close(Socket s) {
    ::close(s);
}
#endif

/// Process-wide socket init. Safe to call repeatedly; refcounted on Windows.
void Acquire();
void Release();

} // namespace Core::VR::Net
