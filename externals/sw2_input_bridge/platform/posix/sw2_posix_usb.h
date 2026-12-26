// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>

namespace Sw2Bridge::Posix {

class PosixUsbTransport {
public:
    PosixUsbTransport();
    ~PosixUsbTransport();

    PosixUsbTransport(const PosixUsbTransport&) = delete;
    PosixUsbTransport& operator=(const PosixUsbTransport&) = delete;

    void Start();
    void Stop();
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
