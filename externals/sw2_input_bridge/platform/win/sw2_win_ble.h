// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace Sw2Bridge::Win {

class WinBleTransport {
public:
    WinBleTransport();
    ~WinBleTransport();

    WinBleTransport(const WinBleTransport&) = delete;
    WinBleTransport& operator=(const WinBleTransport&) = delete;

    void Start();
    void Stop();
    void TriggerActiveScan(uint32_t duration_ms = 30000);
    void StopScan();
    void SetScanMode(uint32_t mode);
    void WakeRumbleSlot(uint32_t slot_index);
    void WakeAllRumble();
    void SleepAllControllers();
    void SleepSlot(uint32_t slot_index);
    void HandleSystemResume();
    std::string GetDiagnosticsText() const;
    bool IsAdapterAvailable() const;
    bool HasStaleOsPairing() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
