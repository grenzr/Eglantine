// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "core/core_timing.h"
#include "core/vr/memory_scanner.h"
#include "core/vr/pose_source.h"
#include "core/vr/vr_types.h"

namespace Core {
class System;
}

namespace Core::VR {

/// Injects a tracked pose into the guest camera each tick.
///
/// Stage 1 of VR support: no renderer involvement at all. Once the title's camera struct is
/// found with MemoryScanner, this overwrites its position and orientation 100 times a second
/// from the tracker, which makes the game's own first-person camera head-locked.
class CameraHook {
public:
    static CameraHook& Instance();

    void Install(Core::System& system);
    /// Re-arms the tick. Frontend boot paths can reinitialise timing, so this is called again
    /// from System::Run.
    void ArmTick();
    void Shutdown();
    bool Installed() const {
        return system != nullptr;
    }

    PoseSource& Poses() {
        return poses;
    }
    MemoryScanner* Scanner() {
        return scanner.get();
    }

    /// Runs a job on the emulation (CoreTiming) thread and waits for it. Guest memory must only
    /// be touched from there: the frontend can rebuild the system, and a cached pointer from
    /// another thread then dangles.
    using Job = std::function<void()>;
    bool ExecuteSync(Job job, std::chrono::milliseconds timeout = std::chrono::seconds(20));

    void SetBinding(const CameraBinding& next);
    CameraBinding Binding() const;

    /// Drives yaw from a sine, so injection can be verified with no tracker attached.
    void SetSweep(f32 amplitude_deg, f32 hz);

    u64 Arms() const {
        return arms.load(std::memory_order_relaxed);
    }
    u64 Ticks() const {
        return ticks.load(std::memory_order_relaxed);
    }
    u64 Writes() const {
        return writes.load(std::memory_order_relaxed);
    }
    f32 LastFov() const {
        return last_fov.load(std::memory_order_relaxed);
    }

    std::string Serialize() const;
    bool Deserialize(std::string_view text);
    bool Save(const std::string& path) const;
    bool Load(const std::string& path);

    /// Hex plus float dump of a guest range, for reading the struct around a found address.
    bool DumpMemory(u64 address, u32 length, std::string* out);

    /// Default config location, resolved from the process working directory.
    static std::string DefaultConfigPath();

private:
    CameraHook() = default;
    ~CameraHook() = default;

    void Tick();

    Core::System* system{};
    std::unique_ptr<MemoryScanner> scanner;
    PoseSource poses;

    mutable std::mutex binding_lock;
    CameraBinding binding;

    std::mutex job_lock;
    Job pending_job;
    std::atomic_bool job_pending{};
    std::mutex job_done_lock;
    std::condition_variable job_done_cv;
    bool job_done{true};

    std::shared_ptr<Timing::EventType> event;
    std::atomic<u64> arms{};
    std::atomic<u64> ticks{};
    std::atomic<u64> writes{};
    std::atomic<f32> last_fov{};
    std::atomic<f32> sweep_amp{};
    std::atomic<f32> sweep_hz{};
    u16 udp_port{4242};
};

} // namespace Core::VR
