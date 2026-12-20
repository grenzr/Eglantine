// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <mutex>
#include <thread>

#include "core/vr/vr_net.h"
#include "core/vr/vr_types.h"

namespace Core::VR {

/// Receives OpenTrack-format UDP samples ("yaw pitch roll x y z", degrees and centimetres,
/// space or comma separated) and holds the newest one. Also accepts a manual pose so the
/// injector can be exercised without any tracker attached.
class PoseSource {
public:
    PoseSource();
    ~PoseSource();

    PoseSource(const PoseSource&) = delete;
    PoseSource& operator=(const PoseSource&) = delete;

    bool StartUdp(u16 port);
    void StopUdp();
    bool UdpActive() const {
        return running.load(std::memory_order_relaxed);
    }
    u16 UdpPort() const {
        return udp_port;
    }

    void SetManual(const Pose& pose);
    Pose Latest() const;
    u64 Samples() const {
        return samples.load(std::memory_order_relaxed);
    }

private:
    void Run();

    mutable std::mutex lock;
    Pose latest{};
    std::atomic_bool running{};
    std::atomic<u64> samples{};
    std::thread worker;
    u16 udp_port{};
    Net::Socket sock{Net::InvalidSocket};
};

} // namespace Core::VR
