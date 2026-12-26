// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace Sw2Bridge::Win {

class WinUsbHciTransport {
public:
    WinUsbHciTransport();
    ~WinUsbHciTransport();

    WinUsbHciTransport(const WinUsbHciTransport&) = delete;
    WinUsbHciTransport& operator=(const WinUsbHciTransport&) = delete;

    bool Start();
    void Stop();
    void TriggerActiveScan(uint32_t duration_ms = 30000);
    void StopScan();
    void SetScanMode(uint32_t mode);
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();
    void SleepAllControllers();
    void SleepSlot(uint32_t slot_index);

    bool IsRunning() const;
    std::string GetStatusText() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
