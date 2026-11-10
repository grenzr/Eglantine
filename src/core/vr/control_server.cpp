// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <sstream>
#include <string>

#include "common/logging.h"
#include "core/vr/camera_hook.h"
#include "core/vr/control_server.h"
#include "video_core/renderer_vulkan/vk_stereo_present.h"
#include "video_core/vr_camera_override.h"
#include "video_core/vr_geometry_probe.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Core::VR {

namespace {

constexpr char HelpText[] =
    "vr-harness commands:\n"
    "  help\n"
    "  status\n"
    "  scan <start> <end> [min] [max] [nonzero] [triplet]\n"
    "                       float scan; nonzero/triplet default 1/1\n"
    "  filter changed|unchanged|increased|decreased\n"
    "  filter range <min> <max>\n"
    "  list [count]         candidates: address value\n"
    "  map [start] [end]    contiguous mapped ranges, 1 MiB granularity\n"
    "  dump <addr> [len]    hex and floats, to read the struct around an address\n"
    "  bind <addr> <pos_off> <rot_off> <layout> [fov_off]\n"
    "  enable <0|1>\n"
    "  render <0|1> [yaw pitch roll right up forward] (degrees/game units)\n"
    "  vr                   VR presenter tuning and counters\n"
    "  vr_recenter | vr_mount <yaw pitch roll right up forward> | vr_scale <units/m>\n"
    "  vr_ipd <scale> | vr_track <rotation 0|1> <position 0|1> | vr_swap <0|1>\n"
    "  vr_fov <left right up down>  degrees\n"
    "  stereo_probe <0|1> [separation [yaw pitch roll right up forward]]\n"
    "                       next frame dump: private geometry eyes, not full VR\n"
    "  stereo_fov <left right up down>  headset-like eye frustum in degrees\n"
    "  stereo_replay <0|1>  1: eyes repeat every replay-safe draw (default), 0: camera draws only\n"
    "  stereo_clears <0|1>  1: mirror deferred attachment clears into eyes (default), 0: load old pass\n"
    "  stereo_seed <0|1>    1: seed eyes from canonical attachments (default), 0: clear them\n"
    "  stereo_skip8 <0|1>   diagnostic: 1 omits draws matching the full bank-8 camera\n"
    "  stereo_live <0|1> [frames]  experimental continuous eye pairs, 1..3600 frames (default 600)\n"
    "  stereo_post <0|1>    experimental dependency-linked graphics postprocessing\n"
    "  apply <pos 0|1> <rot 0|1>\n"
    "  origin               capture current camera position, camera-space offsets\n"
    "  pose <yaw> <pitch> [roll x y z]\n"
    "  sweep <amp_deg> <hz>  drive yaw from a sine, 0 to stop\n"
    "  save [path]          write vr_camera.cfg\n"
    "  load [path]\n"
    "  quit\n"
    "layouts: disabled yaw_rad yaw_deg yawpitch_rad quat_xyzw euler_xyz_rad forward_xyz\n";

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
            << " samples=" << hook.Poses().Samples()
            << " render=" << VideoCommon::VR::camera_override.Enabled()
            << " bank4=" << VideoCommon::VR::camera_override.compact_hits.load()
            << " bank8=" << VideoCommon::VR::camera_override.full_hits.load()
            << " screen=" << VideoCommon::VR::camera_override.screen_hits.load()
            << " stereo_probe=" << VideoCommon::VR::geometry_probe.Snapshot().enabled
             << " stereo_frames=" << VideoCommon::VR::geometry_probe.frames.load()
             << " stereo_live=" << VideoCommon::VR::geometry_probe.Snapshot().continuous
             << " live_frames=" << VideoCommon::VR::geometry_probe.live_frames.load()
             << " live_missing=" << VideoCommon::VR::geometry_probe.live_missing.load()
             << " live_submitted=" << VideoCommon::VR::geometry_probe.live_submitted.load()
             << " live_guest_frame=" << VideoCommon::VR::geometry_probe.live_guest_frame.load()
             << " post_frames=" << VideoCommon::VR::geometry_probe.post_frames.load()
             << " post_draws=" << VideoCommon::VR::geometry_probe.post_draws.load()
            << " stereo_draws=" << VideoCommon::VR::geometry_probe.draws.load()
            << " stereo_skipped=" << VideoCommon::VR::geometry_probe.skipped.load()
            << " stereo_no_camera=" << VideoCommon::VR::geometry_probe.no_camera.load()
            << " detect=" << VideoCommon::VR::camera_override.DetectMode()
            << " applied=" << VideoCommon::VR::camera_override.apply_calls.load()
            << " detected=" << VideoCommon::VR::camera_override.detected.load()
            << " detect_calls=" << VideoCommon::VR::camera_override.detect_calls.load()
            << " g_capturing=" << VideoCommon::VR::geometry_probe.seen_capturing.load()
            << " g_active=" << VideoCommon::VR::geometry_probe.seen_active.load()
            << " g_prepared=" << VideoCommon::VR::geometry_probe.prepare_ok.load();
        return out.str();
    }
    if (command.starts_with("vr")) {
        auto& tuning = VideoCommon::VR::vr_tuning;
        constexpr float radians = 0.01745329252f;
        if (command == "vr_dump") {
            unsigned count = 4;
            stream >> count;
            tuning.dump_frames.store(std::clamp(count, 1u, 16u));
            return "OK dumping eye images to C:/Work/vr-dump";
        }
        if (command == "vr_banks") {
            unsigned mask{};
            if (!(stream >> mask)) {
                return "ERR vr_banks <mask: 1 c3 graphics, 2 c3 compute, 4 c4, 8 c8>";
            }
            VideoCommon::VR::camera_override.bank_mask.store(mask);
            return "OK";
        }
        if (command == "vr_peek") {
            int bank{};
            if (!(stream >> bank)) {
                return "ERR vr_peek <3|4|8>, then vr_peek_save";
            }
            VideoCommon::VR::camera_override.peek_bank.store(bank);
            return "OK";
        }
        if (command == "vr_peek_save") {
            std::string path = "C:/Work/vr-peek.bin";
            stream >> path;
            const auto bytes = VideoCommon::VR::camera_override.TakePeek();
            if (bytes.empty()) {
                return "ERR nothing captured yet";
            }
            std::FILE* file = std::fopen(path.c_str(), "wb");
            if (file == nullptr) {
                return "ERR cannot write " + path;
            }
            std::fwrite(bytes.data(), 1, bytes.size(), file);
            std::fclose(file);
            return "OK " + std::to_string(bytes.size()) + " bytes";
        }
        if (command == "vr_scan_save") {
            return VideoCommon::VR::camera_override.SaveScanSamples("C:/Work/vr-scan");
        }
        if (command == "vr_scan") {
            int on{};
            if (!(stream >> on)) {
                return VideoCommon::VR::camera_override.ScanReport();
            }
            if (on) {
                VideoCommon::VR::camera_override.StartScan();
            } else {
                VideoCommon::VR::camera_override.StopScan();
            }
            return "OK";
        }
        if (command == "vr_count") {
            auto& o = VideoCommon::VR::camera_override;
            std::ostringstream out;
            out << "boundaries=" << o.boundaries.load() << " lits=" << o.lits.load()
                << " c3_graphics=" << o.graphics_screen_hits.load()
                << " c3_compute=" << o.compute_screen_hits.load()
                << " c4=" << o.compact_hits.load() << " c8=" << o.full_hits.load()
                << " fx=" << o.last_fx.load() << " fx_min=" << o.min_fx.load()
                << " fx_max=" << o.max_fx.load();
            return out.str();
        }
        if (command == "vr_taa" || command == "vr_switch" || command == "vr_alt") {
            float value{};
            if (!(stream >> value) || !std::isfinite(value)) {
                return "ERR vr_taa <0|1> | vr_switch <0|1> | vr_alt <right offset, 0 = off>";
            }
            auto& override_ = VideoCommon::VR::camera_override;
            if (command == "vr_taa") {
                override_.taa_from_last_frame.store(value != 0);
            } else if (command == "vr_switch") {
                override_.boundary_switch.store(value != 0);
            } else {
                override_.alt_right.store(value);
            }
            return "OK";
        }
        if (command == "vr_recenter") {
            tuning.recenter.fetch_add(1);
            return "OK recentred";
        }
        std::scoped_lock lock{tuning.mutex};
        if (command == "vr") {
            std::ostringstream out;
            const auto& m = tuning.mount;
            out << "mount=" << m.yaw / radians << "," << m.pitch / radians << ","
                << m.roll / radians << "," << m.right << "," << m.up << "," << m.forward
                << " units_per_meter=" << tuning.units_per_meter
                << " ipd_scale=" << tuning.ipd_scale << " rotation=" << tuning.rotation
                << " position=" << tuning.position << " swap=" << tuning.swap_eyes
                << " game_fov=" << tuning.game_fov << " fov="
                << tuning.fov[0] << "," << tuning.fov[1] << "," << tuning.fov[2] << ","
                << tuning.fov[3] << " pairs=" << tuning.pairs.load()
                << " mono=" << tuning.mono.load() << " duplicates=" << tuning.duplicates.load()
                << " stale=" << tuning.stale.load();
            return out.str();
        }
        if (command == "vr_mount") {
            VideoCommon::VR::CameraOffset m{};
            if (!(stream >> m.yaw >> m.pitch >> m.roll >> m.right >> m.up >> m.forward)) {
                return "ERR vr_mount <yaw pitch roll right up forward> (degrees/game units)";
            }
            m.yaw *= radians;
            m.pitch *= radians;
            m.roll *= radians;
            tuning.mount = m;
            return "OK mount set";
        }
        if (command == "vr_scale") {
            float value{};
            if (!(stream >> value) || !std::isfinite(value) || value <= 0 || value > 1000) {
                return "ERR vr_scale <game units per real metre>";
            }
            tuning.units_per_meter = value;
            return "OK scale set";
        }
        if (command == "vr_ipd") {
            float value{};
            if (!(stream >> value) || !std::isfinite(value) || value < 0 || value > 20) {
                return "ERR vr_ipd <scale of the headset's eye separation, 1 = real>";
            }
            tuning.ipd_scale = value;
            return "OK ipd scale set";
        }
        if (command == "vr_track") {
            int rotation{}, position{};
            if (!(stream >> rotation >> position)) {
                return "ERR vr_track <rotation 0|1> <position 0|1>";
            }
            tuning.rotation = rotation != 0;
            tuning.position = position != 0;
            return "OK tracking set";
        }
        if (command == "vr_swap") {
            int value{};
            if (!(stream >> value)) {
                return "ERR vr_swap <0|1>";
            }
            tuning.swap_eyes = value != 0;
            return "OK swap set";
        }
        if (command == "vr_fov") {
            std::string first;
            if (!(stream >> first)) {
                return "ERR vr_fov auto | <left right up down>";
            }
            if (first == "auto") {
                tuning.game_fov = true;
                return "OK game projection FOV enabled";
            }
            std::array<float, 4> fov{};
            std::istringstream left{first};
            if (!(left >> fov[0]) || !(stream >> fov[1] >> fov[2] >> fov[3])) {
                return "ERR vr_fov <left right up down> (degrees, left/down negative)";
            }
            for (float angle : fov) {
                if (!std::isfinite(angle) || std::abs(angle) >= 89.0f) {
                    return "ERR field of view must be finite and less than 89 degrees";
                }
            }
            if (!(fov[0] < 0 && fov[1] > 0 && fov[2] > 0 && fov[3] < 0)) {
                return "ERR left/down must be negative and right/up positive";
            }
            tuning.fov = fov;
            tuning.game_fov = false;
            return "OK fov set";
        }
        return "ERR unknown vr command";
    }
    if (command == "render") {
        int enabled = 0;
        VideoCommon::VR::CameraOffset offset{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR usage: render <0|1> [yaw pitch roll right up forward]";
        }
        if (enabled && !(stream >> offset.yaw >> offset.pitch >> offset.roll >> offset.right >>
                         offset.up >> offset.forward)) {
            return "ERR supply all six offset values";
        }
        if (!std::isfinite(offset.yaw) || !std::isfinite(offset.pitch) ||
            !std::isfinite(offset.roll) || !std::isfinite(offset.right) ||
            !std::isfinite(offset.up) || !std::isfinite(offset.forward) ||
            std::abs(offset.right) > 2000 || std::abs(offset.up) > 2000 ||
            std::abs(offset.forward) > 2000) {
            return "ERR invalid or excessive offset";
        }
        constexpr float radians = 0.01745329252f;
        offset.yaw *= radians;
        offset.pitch *= radians;
        offset.roll *= radians;
        VideoCommon::VR::camera_override.Set(enabled != 0, offset);
        return enabled ? "OK render enabled" : "OK render disabled";
    }
    if (command == "stereo_post") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_post <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.replay_postprocess = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK dependency-linked graphics postprocessing enabled"
                       : "OK geometry-only stereo restored";
    }
    if (command == "stereo_live") {
        int enabled{};
        unsigned frames{600};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_live <0|1> [frames 1..3600]";
        }
        stream >> std::ws;
        if (!stream.eof() && (!(stream >> frames) || frames < 1 || frames > 3600)) {
            return "ERR live frame limit must be 1..3600";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.enabled = enabled != 0;
        settings.continuous = enabled != 0;
        settings.live_frame_limit = frames;
        settings.skip_bank8 = false;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK bounded live stereo enabled; awaiting headset frustums"
                       : "OK live stereo disabled";
    }
    if (command == "stereo_skip8") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_skip8 <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.skip_bank8 = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK eye draws matching bank 8 are omitted"
                       : "OK eye draws matching bank 8 are replayed";
    }
    if (command == "stereo_seed") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_seed <1 canonical attachment seed | 0 black color and cleared depth>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.canonical_seed = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK eyes seed from canonical attachments"
                       : "OK eyes start from black color and cleared depth";
    }
    if (command == "stereo_clears") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_clears <1 mirror deferred clears | 0 load previous eye pass>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.replay_clears = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK eyes mirror deferred attachment clears"
                       : "OK eyes load the previous eye pass";
    }
    if (command == "stereo_replay") {
        int all{};
        if (!(stream >> all) || (all != 0 && all != 1)) {
            return "ERR stereo_replay <1 every replay-safe draw | 0 camera draws only>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.replay_all = all != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return all ? "OK eyes replay every replay-safe draw" : "OK eyes replay camera draws only";
    }
    if (command == "stereo_probe") {
        int enabled{};
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_probe <0|1> [separation [yaw pitch roll right up forward]]";
        }
        settings.enabled = enabled != 0;
        settings.continuous = false;
        if (enabled) {
            if (!(stream >> settings.separation) || !std::isfinite(settings.separation) ||
                settings.separation < 0 || settings.separation > 1) {
                return "ERR separation must be 0..1 diagnostic game units";
            }
            stream >> std::ws;
            if (!stream.eof()) {
                auto& offset = settings.mount;
                if (!(stream >> offset.yaw >> offset.pitch >> offset.roll >> offset.right >>
                      offset.up >> offset.forward)) {
                    return "ERR supply all six mount values";
                }
                for (float value : {offset.yaw, offset.pitch, offset.roll, offset.right,
                                    offset.up, offset.forward}) {
                    if (!std::isfinite(value) || std::abs(value) > 360) {
                        return "ERR invalid mount offset";
                    }
                }
                constexpr float radians = 0.01745329252f;
                offset.yaw *= radians;
                offset.pitch *= radians;
                offset.roll *= radians;
            }
            VideoCommon::VR::camera_override.Set(false);
        }
        VideoCommon::VR::geometry_probe.Set(settings);
        if (!enabled) {
            // Release the headset from the last held pair; the probe still owns its images.
            Vulkan::stereo_present.ready = false;
        }
        return enabled ? "OK geometry probe enabled for frame dumps" : "OK geometry probe disabled";
    }
    if (command == "stereo_fov") {
        // Diagnostic eye frustum, degrees: left right up down. 0 0 0 0 clears it.
        std::array<float, 4> angles{};
        if (!(stream >> angles[0] >> angles[1] >> angles[2] >> angles[3])) {
            return "ERR stereo_fov <left right up down> degrees (0 0 0 0 clears)";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        const bool clear = std::ranges::all_of(angles, [](float v) { return v == 0; });
        settings.fov = {};
        if (!clear) {
            constexpr float radians = 0.01745329252f;
            for (size_t i = 0; i < 4; ++i) {
                if (!std::isfinite(angles[i]) || std::abs(angles[i]) >= 88) {
                    return "ERR frustum angles must be below 88 degrees";
                }
                settings.fov.tangent[i] = std::tan(angles[i] * radians);
            }
            settings.fov.valid = true;
        }
        VideoCommon::VR::geometry_probe.Set(settings);
        return clear ? "OK eye frustum cleared" : "OK eye frustum set";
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
        int flag = 0;
        if (stream >> flag) {
            config.nonzero = flag != 0;
        }
        if (stream >> flag) {
            config.triplet = flag != 0;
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
    if (command == "origin") {
        return on_core([&] {
            CameraBinding binding = hook.Binding();
            if (binding.address == 0) {
                return std::string{"ERR bind first"};
            }
            f32 position[3]{};
            if (!hook.ReadGuest(binding.address + binding.pos_off, position, sizeof(position))) {
                return std::string{"ERR position read failed"};
            }
            for (u32 i = 0; i < 3; ++i) {
                binding.pos_origin[i] = position[i];
            }
            binding.pos_relative = true;
            binding.pos_camera_space = true;
            hook.SetBinding(binding);
            return "OK origin " + std::to_string(position[0]) + " " +
                   std::to_string(position[1]) + " " + std::to_string(position[2]);
        });
    }
    if (command == "apply") {
        int pos = 1;
        int rot = 1;
        stream >> pos >> rot;
        CameraBinding binding = hook.Binding();
        binding.apply_pos = pos != 0;
        binding.apply_rot = rot != 0;
        hook.SetBinding(binding);
        return "OK apply";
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
