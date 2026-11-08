// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/vr/vr_net.h"

namespace Core::VR::Net {

#ifdef _WIN32
namespace {
int wsa_refcount = 0;
} // namespace

void Acquire() {
    if (wsa_refcount++ == 0) {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
    }
}

void Release() {
    if (--wsa_refcount == 0) {
        WSACleanup();
    }
}
#else
void Acquire() {}
void Release() {}
#endif

} // namespace Core::VR::Net
