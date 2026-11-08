// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstring>
#include <sstream>
#include <string>

#include "common/logging.h"
#include "core/vr/pose_source.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Core::VR {

namespace {

struct WinSockGuard {
    WinSockGuard() {
        Net::Acquire();
    }
    ~WinSockGuard() {
        Net::Release();
    }
};

} // namespace

PoseSource::PoseSource() = default;

PoseSource::~PoseSource() {
    StopUdp();
}

bool PoseSource::StartUdp(const u16 port) {
    if (running.load(std::memory_order_relaxed)) {
        if (udp_port == port) {
            return true;
        }
        StopUdp();
    }

    static WinSockGuard guard;

    sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == Net::InvalidSocket) {
        LOG_ERROR(Core, "VR: UDP socket creation failed");
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (::bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        LOG_ERROR(Core, "VR: UDP bind on port {} failed", port);
        Net::Close(sock);
        sock = Net::InvalidSocket;
        return false;
    }

#ifdef _WIN32
    DWORD timeout_ms = 100;
    ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms),
                 sizeof(timeout_ms));
#else
    timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 100000;
    ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    udp_port = port;
    running.store(true, std::memory_order_relaxed);
    worker = std::thread(&PoseSource::Run, this);
    LOG_INFO(Core, "VR: listening for OpenTrack poses on UDP {}", port);
    return true;
}

void PoseSource::StopUdp() {
    if (!running.exchange(false, std::memory_order_relaxed)) {
        return;
    }
    if (worker.joinable()) {
        worker.join();
    }
    if (sock != Net::InvalidSocket) {
        Net::Close(sock);
        sock = Net::InvalidSocket;
    }
}

void PoseSource::SetManual(const Pose& pose) {
    Pose sample = pose;
    sample.valid = true;
    sample.stamp = std::chrono::steady_clock::now();
    std::scoped_lock lk{lock};
    latest = sample;
    samples.fetch_add(1, std::memory_order_relaxed);
}

Pose PoseSource::Latest() const {
    std::scoped_lock lk{lock};
    return latest;
}

void PoseSource::Run() {
    std::array<char, 512> buffer{};
    while (running.load(std::memory_order_relaxed)) {
        sockaddr_in from{};
#ifdef _WIN32
        int from_len = sizeof(from);
#else
        socklen_t from_len = sizeof(from);
#endif
        const auto got = ::recvfrom(sock, buffer.data(), static_cast<int>(buffer.size() - 1), 0,
                                    reinterpret_cast<sockaddr*>(&from), &from_len);
        if (got <= 0) {
            continue;
        }
        buffer[static_cast<std::size_t>(got)] = '\0';

        std::string text{buffer.data()};
        for (char& c : text) {
            if (c == ',' || c == ';' || c == '\t' || c == '\r' || c == '\n') {
                c = ' ';
            }
        }

        std::istringstream stream{text};
        std::array<f32, 6> v{};
        std::size_t count = 0;
        while (count < v.size() && (stream >> v[count])) {
            ++count;
        }
        if (count < 3) {
            continue;
        }
        if (count < 6) {
            v[3] = 0.0f;
            v[4] = 0.0f;
            v[5] = 0.0f;
        }

        Pose sample{};
        sample.yaw = v[0];
        sample.pitch = v[1];
        sample.roll = v[2];
        sample.x = v[3];
        sample.y = v[4];
        sample.z = v[5];
        sample.valid = true;
        sample.stamp = std::chrono::steady_clock::now();

        {
            std::scoped_lock lk{lock};
            latest = sample;
        }
        samples.fetch_add(1, std::memory_order_relaxed);
    }
}

} // namespace Core::VR
