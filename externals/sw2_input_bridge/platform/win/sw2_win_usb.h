// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

namespace Sw2Bridge::Win {

class WinUsbTransport {
public:
    WinUsbTransport();
    ~WinUsbTransport();

    WinUsbTransport(const WinUsbTransport&) = delete;
    WinUsbTransport& operator=(const WinUsbTransport&) = delete;

    void Start();
    void Stop();
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
