// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <sstream>
#include <string>

#include "common/logging.h"
#include "core/vr/camera_hook.h"
#include "core/vr/control_server.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Core::VR {

namespace {

constexpr char HelpText[] =
    "vr-harness commands:\n"
    "  help\n"
    "  status\n"
    "  scan <start> <end> [min] [max]    first pass, hex addresses\n"
    "  filter changed|unchanged|increased|decreased\n"
    "  filter range <min> <max>\n"
    "  list [count]         candidates: address value\n"
    "  map [start] [end]    contiguous mapped ranges, 1 MiB granularity\n"
    "  dump <addr> [len]    hex and floats, to read the struct around an address\n"
    "  bind <addr> <pos_off> <rot_off> <layout> [fov_off]\n"
    "  enable <0|1>\n"
    "  pose <yaw> <pitch> [roll x y z]\n"
    "  sweep <amp_deg> <hz>  drive yaw from a sine, 0 to stop\n"
    "  save [path]          write vr_camera.cfg\n"
    "  load [path]\n"
    "  quit\n"
    "layouts: disabled yaw_rad yaw_deg yawpitch_rad quat_xyzw euler_xyz_rad\n";

std::string Trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

u64 ParseAddress(const std::string& text) {
    return std::strtoull(text.c_str(), nullptr, 0);
}

} // namespace

ControlServer& ControlServer::Instance() {
    static ControlServer instance;
    return instance;
}

bool ControlServer::Start(const u16 port) {
    if (running.load(std::memory_order_relaxed)) {
        return true;
    }

    listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_sock == Net::InvalidSocket) {
        LOG_ERROR(Core, "VR: control socket creation failed");
        return false;
    }

#ifdef _WIN32
    BOOL reuse = TRUE;
    ::setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse),
                 sizeof(reuse));
#else
    int reuse = 1;
    ::setsockopt(listen_sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        LOG_ERROR(Core, "VR: control bind on 127.0.0.1:{} failed", port);
        Net::Close(listen_sock);
        listen_sock = Net::InvalidSocket;
        return false;
    }
    if (::listen(listen_sock, 4) != 0) {
        Net::Close(listen_sock);
        listen_sock = Net::InvalidSocket;
        return false;
    }

    listen_port = port;
    running.store(true, std::memory_order_relaxed);
    worker = std::thread(&ControlServer::Run, this);
    LOG_INFO(Core, "VR: control loop on tcp/127.0.0.1:{}", port);
    return true;
}

void ControlServer::Stop() {
    if (!running.exchange(false, std::memory_order_relaxed)) {
        return;
    }
    if (listen_sock != Net::InvalidSocket) {
        Net::Close(listen_sock);
        listen_sock = Net::InvalidSocket;
    }
    if (worker.joinable()) {
        worker.join();
    }
}

void ControlServer::Run() {
    while (running.load(std::memory_order_relaxed)) {
        sockaddr_in from{};
#ifdef _WIN32
        int from_len = sizeof(from);
#else
        socklen_t from_len = sizeof(from);
#endif
        const Net::Socket client =
            ::accept(listen_sock, reinterpret_cast<sockaddr*>(&from), &from_len);
        if (client == Net::InvalidSocket) {
            continue;
        }
        Serve(client);
        Net::Close(client);
    }
}

void ControlServer::Serve(const Net::Socket client) {
    std::string pending;
    std::array<char, 1024> buffer{};

    while (running.load(std::memory_order_relaxed)) {
        const auto got = ::recv(client, buffer.data(), static_cast<int>(buffer.size()), 0);
        if (got <= 0) {
            return;
        }
        pending.append(buffer.data(), static_cast<std::size_t>(got));

        std::size_t newline = 0;
        while ((newline = pending.find('\n')) != std::string::npos) {
            std::string line = Trim(pending.substr(0, newline));
            pending.erase(0, newline + 1);
            if (line.empty()) {
                continue;
            }
            const bool quit = line == "quit" || line == "exit";
            std::string response = Handle(line);
            response += '\n';
            ::send(client, response.data(), static_cast<int>(response.size()), 0);
            if (quit) {
                return;
            }
        }
    }
}

std::string ControlServer::Handle(const std::string& line) {
    auto& hook = CameraHook::Instance();

    // Everything that touches guest memory runs on the emulation thread. The system object can
    // be rebuilt by the frontend, so a pointer held by this thread would dangle.
    const auto on_core = [&hook](const std::function<std::string()>& body) -> std::string {
        std::string result;
        if (!hook.ExecuteSync([&] { result = body(); })) {
            return "ERR emulation thread busy or not advancing";
        }
        return result;
    };

    std::istringstream stream{line};
    std::string command;
    stream >> command;

    if (command == "help") {
        return HelpText;
    }
    if (command == "quit" || command == "exit") {
        return "OK bye";
    }
    if (command == "status") {
        const CameraBinding binding = hook.Binding();
        std::ostringstream out;
        out << "installed=" << (hook.Installed() ? 1 : 0)
            << " enabled=" << (binding.enabled ? 1 : 0)
            << " address=0x" << std::hex << binding.address << std::dec
            << " pos_off=" << binding.pos_off << " rot_off=" << binding.rot_off
            << " layout=" << RotLayoutName(binding.rot_layout) << " arms=" << hook.Arms() << " ticks=" << hook.Ticks() << " writes=" << hook.Writes()
            << " udp=" << (hook.Poses().UdpActive() ? hook.Poses().UdpPort() : 0)
            << " samples=" << hook.Poses().Samples();
        return out.str();
    }
    if (command == "scan") {
        std::string start_text;
        std::string end_text;
        if (!(stream >> start_text >> end_text)) {
            return "ERR usage: scan <start> <end> [min] [max]";
        }
        ScanConfig config{};
        if (!(stream >> config.min)) {
            config.min = -10000.0f;
        }
        if (!(stream >> config.max)) {
            config.max = 10000.0f;
        }
        const u64 start = ParseAddress(start_text);
        const u64 end = ParseAddress(end_text);
        return on_core([&] {
            auto* scanner = hook.Scanner();
            if (scanner == nullptr) {
                return std::string{"ERR not installed"};
            }
            std::string error;
            if (!scanner->Begin(start, end, config, &error)) {
                return "ERR " + error;
            }
            return "OK candidates=" + std::to_string(scanner->Count());
        });
    }
    if (command == "filter") {
        std::string kind;
        if (!(stream >> kind)) {
            return "ERR usage: filter changed|unchanged|increased|decreased|range <min> <max>";
        }
        ScanFilter filter{};
        f32 min_arg = 0.0f;
        f32 max_arg = 0.0f;
        if (kind == "changed") {
            filter = ScanFilter::Changed;
        } else if (kind == "unchanged") {
            filter = ScanFilter::Unchanged;
        } else if (kind == "increased") {
            filter = ScanFilter::Increased;
        } else if (kind == "decreased") {
            filter = ScanFilter::Decreased;
        } else if (kind == "range") {
            filter = ScanFilter::Range;
            stream >> min_arg >> max_arg;
        } else {
            return "ERR unknown filter";
        }
        return on_core([&] {
            auto* scanner = hook.Scanner();
            if (scanner == nullptr) {
                return std::string{"ERR not installed"};
            }
            return "OK candidates=" + std::to_string(scanner->Filter(filter, min_arg, max_arg));
        });
    }
    if (command == "list") {
        std::size_t count = 32;
        stream >> count;
        return on_core([&] {
            auto* scanner = hook.Scanner();
            if (scanner == nullptr) {
                return std::string{"ERR not installed"};
            }
            std::ostringstream out;
            const auto& candidates = scanner->Candidates();
            const std::size_t limit = std::min(count, candidates.size());
            for (std::size_t i = 0; i < limit; ++i) {
                out << "0x" << std::hex << candidates[i].address << std::dec << ' '
                    << candidates[i].value << '\n';
            }
            if (limit == 0) {
                out << "(empty)";
            }
            return out.str();
        });
    }
    if (command == "map") {
        std::string start_text;
        std::string end_text;
        u64 start = 0;
        u64 end = 0x1000000000ULL;
        if (stream >> start_text) {
            start = ParseAddress(start_text);
        }
        if (stream >> end_text) {
            end = ParseAddress(end_text);
        }
        return on_core([&] {
            auto* scanner = hook.Scanner();
            if (scanner == nullptr) {
                return std::string{"ERR not installed"};
            }
            std::ostringstream out;
            const auto regions = scanner->MapRegions(start, end, 0x100000);
            for (const auto& region : regions) {
                out << "0x" << std::hex << region.start << "-0x" << region.end << std::dec
                    << "  " << ((region.end - region.start) >> 20) << " MiB\n";
            }
            if (regions.empty()) {
                out << "(nothing mapped)";
            }
            return out.str();
        });
    }
    if (command == "dump") {
        std::string address_text;
        u32 length = 128;
        if (!(stream >> address_text)) {
            return "ERR usage: dump <addr> [len]";
        }
        stream >> length;
        const u64 address = ParseAddress(address_text);
        return on_core([&] {
            std::string text;
            if (!hook.DumpMemory(address, length, &text)) {
                return std::string{"ERR unreadable range"};
            }
            return text;
        });
    }
    if (command == "bind") {
        std::string address_text;
        CameraBinding binding = hook.Binding();
        std::string layout;
        if (!(stream >> address_text >> binding.pos_off >> binding.rot_off >> layout)) {
            return "ERR usage: bind <addr> <pos_off> <rot_off> <layout> [fov_off]";
        }
        if (!ParseRotLayout(layout.c_str(), &binding.rot_layout)) {
            return "ERR unknown layout";
        }
        binding.address = ParseAddress(address_text);
        if (stream >> binding.fov_off) {
            binding.has_fov = true;
        }
        hook.SetBinding(binding);
        return "OK bound";
    }
    if (command == "enable") {
        int value = 0;
        stream >> value;
        CameraBinding binding = hook.Binding();
        binding.enabled = value != 0;
        hook.SetBinding(binding);
        return binding.enabled ? "OK enabled" : "OK disabled";
    }
    if (command == "pose") {
        Pose pose{};
        if (!(stream >> pose.yaw >> pose.pitch)) {
            return "ERR usage: pose <yaw> <pitch> [roll x y z]";
        }
        stream >> pose.roll >> pose.x >> pose.y >> pose.z;
        hook.Poses().SetManual(pose);
        return "OK pose";
    }
    if (command == "sweep") {
        f32 amplitude = 0.0f;
        f32 hz = 0.25f;
        stream >> amplitude;
        stream >> hz;
        hook.SetSweep(amplitude, hz);
        return "OK sweep";
    }
    if (command == "save") {
        std::string path;
        if (!(stream >> path)) {
            path = CameraHook::DefaultConfigPath();
        }
        return hook.Save(path) ? "OK saved " + path : "ERR save failed";
    }
    if (command == "load") {
        std::string path;
        if (!(stream >> path)) {
            path = CameraHook::DefaultConfigPath();
        }
        return hook.Load(path) ? "OK loaded " + path : "ERR load failed";
    }

    return "ERR unknown command, try help";
}

} // namespace Core::VR
