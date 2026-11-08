// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <vector>

#include <fmt/format.h>

#include "common/logging.h"
#include "core/core.h"
#include "core/memory.h"
#include "core/vr/camera_hook.h"
#include "core/vr/control_server.h"

namespace Core::VR {

namespace {

constexpr auto TickPeriod = std::chrono::milliseconds{10};

std::string Trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string ToHex(const u64 value) {
    std::ostringstream stream;
    stream << "0x" << std::hex << value;
    return stream.str();
}

void EulerToQuat(const f32 yaw, const f32 pitch, const f32 roll, f32 out[4]) {
    const f32 hy = yaw * 0.5f;
    const f32 hp = pitch * 0.5f;
    const f32 hr = roll * 0.5f;
    const f32 cy = std::cos(hy);
    const f32 sy = std::sin(hy);
    const f32 cx = std::cos(hp);
    const f32 sx = std::sin(hp);
    const f32 cz = std::cos(hr);
    const f32 sz = std::sin(hr);

    const f32 w0 = cy * cx;
    const f32 x0 = cy * sx;
    const f32 y0 = sy * cx;
    const f32 z0 = -sy * sx;

    out[0] = x0 * cz + y0 * sz;
    out[1] = -x0 * sz + y0 * cz;
    out[2] = w0 * sz + z0 * cz;
    out[3] = w0 * cz - z0 * sz;
}

} // namespace

const char* RotLayoutName(const RotLayout layout) {
    switch (layout) {
    case RotLayout::Disabled:
        return "disabled";
    case RotLayout::YawRad:
        return "yaw_rad";
    case RotLayout::YawDeg:
        return "yaw_deg";
    case RotLayout::YawPitchRad:
        return "yawpitch_rad";
    case RotLayout::QuatXYZW:
        return "quat_xyzw";
    case RotLayout::EulerXYZRad:
        return "euler_xyz_rad";
    }
    return "disabled";
}

bool ParseRotLayout(const char* text, RotLayout* out) {
    if (text == nullptr || out == nullptr) {
        return false;
    }
    for (u32 i = 0; i <= static_cast<u32>(RotLayout::EulerXYZRad); ++i) {
        if (std::strcmp(text, RotLayoutName(static_cast<RotLayout>(i))) == 0) {
            *out = static_cast<RotLayout>(i);
            return true;
        }
    }
    return false;
}

CameraHook& CameraHook::Instance() {
    static CameraHook instance;
    return instance;
}

std::string CameraHook::DefaultConfigPath() {
    return "vr_camera.cfg";
}

void CameraHook::Install(Core::System& system_) {
    if (system == &system_) {
        // Boot paths reinitialise timing and clear pending events, so re-arm instead of
        // returning early. Without this the tick dies on the first emulation shutdown.
        ArmTick();
        return;
    }
    if (system != nullptr) {
        ControlServer::Instance().Stop();
        poses.StopUdp();
        scanner.reset();
        event.reset();
        system = nullptr;
    }
    system = &system_;
    scanner = std::make_unique<MemoryScanner>(system_);

    if (!Load(DefaultConfigPath())) {
        LOG_INFO(Core, "VR: no {} found, using defaults", DefaultConfigPath());
    }
    if (udp_port != 0) {
        poses.StartUdp(udp_port);
    }

    ArmTick();

    ControlServer::Instance().Start(9930);
    LOG_INFO(Core, "VR: camera hook installed");
}

void CameraHook::ArmTick() {
    if (system == nullptr) {
        return;
    }
    arms.fetch_add(1, std::memory_order_relaxed);
    if (event) {
        system->CoreTiming().UnscheduleEvent(event, Timing::UnscheduleEventType::NoWait);
        event.reset();
    }
    auto callback = [this](s64, std::chrono::nanoseconds) {
        Tick();
        return std::nullopt;
    };
    event = std::make_shared<Timing::EventType>(std::move(callback), "VR::CameraHook");
    system->CoreTiming().ScheduleLoopingEvent(TickPeriod, TickPeriod, event);
}

void CameraHook::Shutdown() {
    if (system == nullptr) {
        return;
    }
    ControlServer::Instance().Stop();
    if (event) {
        system->CoreTiming().UnscheduleEvent(event, Timing::UnscheduleEventType::NoWait);
        event.reset();
    }
    poses.StopUdp();
    scanner.reset();
    system = nullptr;
    LOG_INFO(Core, "VR: camera hook stopped");
}

void CameraHook::SetBinding(const CameraBinding& next) {
    std::scoped_lock lk{binding_lock};
    binding = next;
}

void CameraHook::SetSweep(const f32 amplitude_deg, const f32 hz) {
    sweep_amp.store(amplitude_deg, std::memory_order_relaxed);
    sweep_hz.store(hz, std::memory_order_relaxed);
}

CameraBinding CameraHook::Binding() const {
    std::scoped_lock lk{binding_lock};
    return binding;
}

bool CameraHook::ExecuteSync(Job job, const std::chrono::milliseconds timeout) {
    if (system == nullptr || !job) {
        return false;
    }
    {
        std::scoped_lock lk{job_lock};
        if (job_pending.load()) {
            return false;
        }
        pending_job = std::move(job);
        {
            std::scoped_lock done_lk{job_done_lock};
            job_done = false;
        }
        job_pending.store(true);
    }

    std::unique_lock lk{job_done_lock};
    return job_done_cv.wait_for(lk, timeout, [this] { return job_done; });
}

void CameraHook::Tick() {
    if (system == nullptr) {
        return;
    }
    ticks.fetch_add(1, std::memory_order_relaxed);

    if (job_pending.load()) {
        Job job;
        {
            std::scoped_lock lk{job_lock};
            job = std::move(pending_job);
            job_pending.store(false);
        }
        if (job) {
            job();
        }
        {
            std::scoped_lock lk{job_done_lock};
            job_done = true;
        }
        job_done_cv.notify_all();
    }

    CameraBinding current;
    {
        std::scoped_lock lk{binding_lock};
        current = binding;
    }
    if (!current.enabled || current.address == 0) {
        return;
    }

    const Pose sample = poses.Latest();
    const f32 amplitude = sweep_amp.load(std::memory_order_relaxed);
    if (!sample.valid && amplitude == 0.0f) {
        return;
    }
    Pose pose = sample;
    if (amplitude != 0.0f) {
        static const auto origin = std::chrono::steady_clock::now();
        const f32 elapsed =
            std::chrono::duration<f32>(std::chrono::steady_clock::now() - origin).count();
        pose = Pose{};
        pose.yaw = amplitude * std::sin(6.2831853f * sweep_hz.load(std::memory_order_relaxed) *
                                       elapsed);
        pose.valid = true;
    }

    auto& memory = system->ApplicationMemory();
    const auto base = Common::ProcessAddress(current.address);

    bool wrote = false;
    if (current.apply_pos) {
        const f32 xyz[3] = {
            pose.x * current.pos_scale,
            pose.y * current.pos_scale,
            pose.z * current.pos_scale,
        };
        wrote |= memory.WriteBlock(base + current.pos_off, xyz, sizeof(xyz));
    }

    if (current.apply_rot) {
        const f32 yaw = pose.yaw * current.yaw_scale * 0.01745329252f;
        const f32 pitch = pose.pitch * current.pitch_scale * 0.01745329252f;
        const f32 roll = pose.roll * current.roll_scale * 0.01745329252f;

        switch (current.rot_layout) {
        case RotLayout::Disabled:
            break;
        case RotLayout::YawRad: {
            const f32 value[1] = {yaw};
            wrote |= memory.WriteBlock(base + current.rot_off, value, sizeof(value));
            break;
        }
        case RotLayout::YawDeg: {
            const f32 value[1] = {pose.yaw * current.yaw_scale};
            wrote |= memory.WriteBlock(base + current.rot_off, value, sizeof(value));
            break;
        }
        case RotLayout::YawPitchRad: {
            const f32 value[2] = {yaw, pitch};
            wrote |= memory.WriteBlock(base + current.rot_off, value, sizeof(value));
            break;
        }
        case RotLayout::QuatXYZW: {
            f32 value[4]{};
            EulerToQuat(yaw, pitch, roll, value);
            wrote |= memory.WriteBlock(base + current.rot_off, value, sizeof(value));
            break;
        }
        case RotLayout::EulerXYZRad: {
            const f32 value[3] = {yaw, pitch, roll};
            wrote |= memory.WriteBlock(base + current.rot_off, value, sizeof(value));
            break;
        }
        }
    }

    if (current.has_fov) {
        const f32 fov = current.fov_value;
        wrote |= memory.WriteBlock(base + current.fov_off, &fov, sizeof(fov));
        last_fov.store(fov, std::memory_order_relaxed);
    }

    if (wrote) {
        writes.fetch_add(1, std::memory_order_relaxed);
    }
}

std::string CameraHook::Serialize() const {
    const CameraBinding current = Binding();
    std::ostringstream stream;
    stream << "enabled=" << (current.enabled ? 1 : 0) << '\n';
    stream << "address=" << ToHex(current.address) << '\n';
    stream << "pos_off=" << current.pos_off << '\n';
    stream << "rot_off=" << current.rot_off << '\n';
    stream << "rot_layout=" << RotLayoutName(current.rot_layout) << '\n';
    stream << "has_fov=" << (current.has_fov ? 1 : 0) << '\n';
    stream << "fov_off=" << current.fov_off << '\n';
    stream << "fov_value=" << current.fov_value << '\n';
    stream << "pos_scale=" << current.pos_scale << '\n';
    stream << "yaw_scale=" << current.yaw_scale << '\n';
    stream << "pitch_scale=" << current.pitch_scale << '\n';
    stream << "roll_scale=" << current.roll_scale << '\n';
    stream << "apply_pos=" << (current.apply_pos ? 1 : 0) << '\n';
    stream << "apply_rot=" << (current.apply_rot ? 1 : 0) << '\n';
    stream << "udp_port=" << udp_port << '\n';
    return stream.str();
}

bool CameraHook::Deserialize(std::string_view text) {
    CameraBinding next = Binding();
    std::istringstream stream{std::string{text}};
    std::string line;
    while (std::getline(stream, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = Trim(line.substr(0, eq));
        const std::string value = Trim(line.substr(eq + 1));

        if (key == "enabled") {
            next.enabled = std::atoi(value.c_str()) != 0;
        } else if (key == "address") {
            next.address = std::strtoull(value.c_str(), nullptr, 0);
        } else if (key == "pos_off") {
            next.pos_off = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "rot_off") {
            next.rot_off = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "rot_layout") {
            RotLayout layout{};
            if (ParseRotLayout(value.c_str(), &layout)) {
                next.rot_layout = layout;
            }
        } else if (key == "has_fov") {
            next.has_fov = std::atoi(value.c_str()) != 0;
        } else if (key == "fov_off") {
            next.fov_off = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "fov_value") {
            next.fov_value = std::strtof(value.c_str(), nullptr);
        } else if (key == "pos_scale") {
            next.pos_scale = std::strtof(value.c_str(), nullptr);
        } else if (key == "yaw_scale") {
            next.yaw_scale = std::strtof(value.c_str(), nullptr);
        } else if (key == "pitch_scale") {
            next.pitch_scale = std::strtof(value.c_str(), nullptr);
        } else if (key == "roll_scale") {
            next.roll_scale = std::strtof(value.c_str(), nullptr);
        } else if (key == "apply_pos") {
            next.apply_pos = std::atoi(value.c_str()) != 0;
        } else if (key == "apply_rot") {
            next.apply_rot = std::atoi(value.c_str()) != 0;
        } else if (key == "udp_port") {
            udp_port = static_cast<u16>(std::strtoul(value.c_str(), nullptr, 0));
        }
    }

    SetBinding(next);
    if (system != nullptr && udp_port != 0) {
        poses.StartUdp(udp_port);
    }
    return true;
}

bool CameraHook::Save(const std::string& path) const {
    std::ofstream file{path, std::ios::trunc};
    if (!file) {
        return false;
    }
    file << Serialize();
    return file.good();
}

bool CameraHook::Load(const std::string& path) {
    std::ifstream file{path};
    if (!file) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return Deserialize(buffer.str());
}

bool CameraHook::DumpMemory(const u64 address, const u32 length, std::string* out) {
    if (system == nullptr || out == nullptr) {
        return false;
    }
    constexpr u32 MaxDump = 4096;
    const u32 size = std::min(length & ~3u, MaxDump);
    if (size == 0) {
        return false;
    }

    std::vector<u8> bytes(size);
    if (!system->ApplicationMemory().ReadBlock(Common::ProcessAddress(address), bytes.data(), size)) {
        return false;
    }

    std::ostringstream stream;
    for (u32 row = 0; row < size; row += 16) {
        stream << "0x" << std::hex << (address + row) << std::dec << "  ";
        for (u32 i = 0; i < 16; ++i) {
            if (row + i < size) {
                stream << fmt::format("{:02x} ", bytes[row + i]);
            } else {
                stream << "   ";
            }
        }
        stream << " | ";
        for (u32 i = 0; i + 4 <= 16 && row + i + 4 <= size; i += 4) {
            f32 value{};
            std::memcpy(&value, bytes.data() + row + i, sizeof(f32));
            stream << std::setw(12) << value << ' ';
        }
        stream << '\n';
    }

    *out = stream.str();
    return true;
}

} // namespace Core::VR
