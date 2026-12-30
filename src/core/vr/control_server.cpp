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
#include "video_core/vr_look_around.h"

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef EGLANTINE_PROFILE_DUMP
extern "C" int __llvm_profile_write_file(void);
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
    "  vr_look_around [0|1] [on off]   hold the game's look-behind while the head is turned\n"
    "                       past `on` degrees until it is back within `off` (1 97 83)\n"
    "  vr_behind <right up forward pitch>   the seat in the look-behind camera (0 .192 4.49 3.53)\n"
    "  vr_panel <metres>    how far ahead the flat picture of menus and scenes hangs (2.6)\n"
    "  vr_ipd <scale> | vr_track <rotation 0|1> <position 0|1> | vr_swap <0|1>\n"
    "  vr_mirror <0|1>      desktop mirror (default 1); 0 presents only to the headset\n"
    "  vr_fov <left right up down>  degrees\n"
    "  stereo_probe <0|1> [separation [yaw pitch roll right up forward]]\n"
    "                       next frame dump: private geometry eyes, not full VR\n"
    "  stereo_fov <left right up down>  headset-like eye frustum in degrees\n"
    "  stereo_replay <0|1>  1: eyes repeat every replay-safe draw (default), 0: camera draws only\n"
    "  stereo_clears <0|1>  1: mirror deferred attachment clears into eyes (default), 0: load old pass\n"
    "  stereo_seed <0|1|2>  1: canonical seed; 0: clear all; 2: clear color, preserve depth seed\n"
    "  stereo_skip8 <0|1>   diagnostic: 1 omits draws matching the full bank-8 camera\n"
    "  stereo_live <0|1> [frames]  continuous eye pairs, 0=until disabled, 1..3600 bounded (default 600)\n"
    "  stereo_bench <0|1>   timing only: live pairs from stereo_fov (mirrored right eye) without a headset\n"
    "  stereo_sky <0|1>     retarget sky/effect/shadow-mask copies of the main camera per eye\n"
    "  stereo_post <0|1>    experimental dependency-linked graphics postprocessing\n"
    "  stereo_lens <0|1>    retarget validated scalar focal lengths and screen lens centres\n"
    "  stereo_mask <0|1>    replay the validated two-layer screen mask\n"
    "  stereo_masklens <0|1> retarget the validated shadow-mask ray lens\n"
    "  stereo_raceonly <0|1> stereo only while driving; menus and scenes flat (default 1)\n"
    "  stereo_refs          projections of the cameras the last stereo frame was drawn with\n"
    "  stereo_cascades <0|1> retarget the lighting pass's view-to-shadow matrices (default 1)\n"
    "  stereo_volume <0|1>  build the fog volume for each eye's camera (default 1)\n"
    "  stereo_blobs <0|1>   retarget the blob shadows' table of matrices (default 1)\n"
    "  stereo_reuse <0|1>   reuse completed private eye image allocations\n"
    "  stereo_ui <0|1>      map validated UI camera to a binocular headset panel\n"
    "  stereo_depthray <0|1> retarget validated compact compute depth camera (default 1)\n"
    "  stereo_canonical <0|1> experimental: guest render is the left eye, only the right replays\n"
    "  stereo_history <0|1> experimental: previous-frame cameras follow the sampled history\n"
    "  stereo_camcompute <0|1> experimental: per-eye image compute that reads the camera\n"
    "  stereo_bloom <0|1>   experimental: replay small screen-proportional passes (bloom)\n"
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
    // Never destroyed: the system that stops the server is torn down after function-local
    // statics, and destroying a thread that is still joinable ends the process with terminate.
    static ControlServer* const instance = new ControlServer;
    return *instance;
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
    if (const Net::Socket client = client_sock.load(); client != Net::InvalidSocket) {
#ifdef _WIN32
        ::shutdown(client, SD_BOTH);
#else
        ::shutdown(client, SHUT_RDWR);
#endif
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
        client_sock.store(client);
        Serve(client);
        client_sock.store(Net::InvalidSocket);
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
            << " stereo_waits=" << VideoCommon::VR::geometry_probe.wait_calls.load()
            << " stereo_wait_us=" << VideoCommon::VR::geometry_probe.wait_us.load()
            << " stereo_image_reuses=" << VideoCommon::VR::geometry_probe.image_reuses.load()
            << " stereo_image_allocations=" << VideoCommon::VR::geometry_probe.image_allocations.load()
            << " stereo_image_pool_bytes=" << VideoCommon::VR::geometry_probe.image_pool_bytes.load()
            << " stereo_depthray=" << VideoCommon::VR::compact_depth_camera.load()
            << " stereo_depthray_matches=" << VideoCommon::VR::compact_depth_camera_matches.load()
             << " stereo_live=" << VideoCommon::VR::geometry_probe.Snapshot().continuous
             << " live_limit=" << VideoCommon::VR::geometry_probe.Snapshot().live_frame_limit
             << " live_frames=" << VideoCommon::VR::geometry_probe.live_frames.load()
             << " live_missing=" << VideoCommon::VR::geometry_probe.live_missing.load()
             << " live_submitted=" << VideoCommon::VR::geometry_probe.live_submitted.load()
             << " live_guest_frame=" << VideoCommon::VR::geometry_probe.live_guest_frame.load()
             << " post_frames=" << VideoCommon::VR::geometry_probe.post_frames.load()
             << " post_draws=" << VideoCommon::VR::geometry_probe.post_draws.load()
             << " stereo_canonical=" << VideoCommon::VR::geometry_probe.Snapshot().canonical_left
             << " stereo_history=" << VideoCommon::VR::geometry_probe.Snapshot().history_camera
             << " stereo_camcompute=" << VideoCommon::VR::geometry_probe.Snapshot().camera_compute
             << " stereo_bloom=" << VideoCommon::VR::geometry_probe.Snapshot().screen_chain
             << " canonical_frames=" << VideoCommon::VR::geometry_probe.canonical_frames.load()
             << " canonical_missing=" << VideoCommon::VR::geometry_probe.canonical_missing.load()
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
    if (command == "vr_vram_cap") {
        std::uint64_t mib{};
        if (!(stream >> mib) || (mib != 0 && mib < 2048)) {
            return "ERR vr_vram_cap <MiB, at least 2048; 0 = none>";
        }
        VideoCommon::VR::nvn_stereo.vram_cap_mib.store(mib);
        return "OK";
    }
    if (command == "vr_vram_squeeze") {
        std::uint64_t mib{};
        if (!(stream >> mib) || mib > 16384) {
            return "ERR vr_vram_squeeze <MiB taken off the device memory budget, 0 = none>";
        }
        VideoCommon::VR::nvn_stereo.vram_squeeze_mib.store(mib);
        return "OK";
    }
    if (command == "vr_xr") {
        // Reading clears the maxima, so each reading covers the time since the last one.
        auto& t = VideoCommon::VR::xr_timing;
        std::ostringstream out;
        out << "frames=" << t.frames.load() << " wait_frame_us=" << t.wait_frame_us.load()
            << " begin_lock_us=" << t.begin_lock_us.load() << " begin_us=" << t.begin_us.load()
            << " end_lock_us=" << t.end_lock_us.load() << " end_us=" << t.end_us.load()
            << " end_max_us=" << t.end_max_us.exchange(0) << " acquires=" << t.acquires.load()
            << " acquire_lock_us=" << t.acquire_lock_us.load()
            << " acquire_us=" << t.acquire_us.load()
            << " wait_image_us=" << t.wait_image_us.load()
            << " wait_image_max_us=" << t.wait_image_max_us.exchange(0)
            << " releases=" << t.releases.load()
            << " release_lock_us=" << t.release_lock_us.load()
            << " release_us=" << t.release_us.load()
            << " release_max_us=" << t.release_max_us.exchange(0)
            << " submits=" << t.submits.load() << " submit_lock_us=" << t.submit_lock_us.load()
            << " submit_us=" << t.submit_us.load()
            << " submit_lock_max_us=" << t.submit_lock_max_us.exchange(0)
            << " submit_max_us=" << t.submit_max_us.exchange(0)
            << " sparse_async=" << t.sparse_async.load()
            << " sparse_same_flight=" << t.sparse_same_flight.load()
            << " sparse_full=" << t.sparse_full.load()
            << " sparse_wait_us=" << t.sparse_wait_us.load()
            << " sparse_wait_max_us=" << t.sparse_wait_max_us.exchange(0)
            << " sparse_starved=" << t.sparse_starved.load()
            << " sparse_image_waits=" << t.sparse_image_waits.load()
            << " sparse_image_wait_us=" << t.sparse_image_wait_us.load()
            << " segment_waits=" << t.segment_waits.load()
            << " segment_wait_us=" << t.segment_wait_us.load()
            << " segment_wait_max_us=" << t.segment_wait_max_us.exchange(0)
            << " handovers=" << t.handovers.load() << " handover_us=" << t.handover_us.load()
            << " handover_max_us=" << t.handover_max_us.exchange(0)
            << " handover_copy_us=" << t.handover_copy_us.load()
            << " handover_copy_max_us=" << t.handover_copy_max_us.exchange(0)
            << " handover_age_us=" << t.handover_age_us.load()
            << " handover_age_max_us=" << t.handover_age_max_us.exchange(0)
            << " handover_superseded=" << t.handover_superseded.load()
            << " handover_no_slot=" << t.handover_no_slot.load()
            << " immediate_waits=" << t.immediate_waits.load()
            << " immediate_wait_us=" << t.immediate_wait_us.load()
            << " immediate_wait_max_us=" << t.immediate_wait_max_us.exchange(0)
            << " deferred_submits=" << t.deferred_submits.load();
        return out.str();
    }
    if (command == "vr_sparse") {
        auto& control = VideoCommon::VR::nvn_stereo;
        int same_flight{};
        unsigned cap{control.sparse_pending_cap.load()};
        if (stream >> same_flight) {
            if ((same_flight != 0 && same_flight != 1) ||
                (!(stream >> std::ws).eof() && (!(stream >> cap) || cap < 1 || cap > 512))) {
                return "ERR vr_sparse [<same-flight binds handed to the GPU 0|1> [pending 1..512]]";
            }
            control.sparse_same_flight_async.store(same_flight != 0);
            control.sparse_pending_cap.store(cap);
        }
        return "OK same_flight_async=" + std::to_string(control.sparse_same_flight_async.load()) +
               " pending_cap=" + std::to_string(control.sparse_pending_cap.load());
    }
    if (command == "vr_upload") {
        auto& control = VideoCommon::VR::nvn_stereo;
        int async{};
        unsigned cap{control.pool_upload_pending_mib.load()};
        if (stream >> async) {
            if ((async != 0 && async != 1) ||
                (!(stream >> std::ws).eof() && (!(stream >> cap) || cap < 16 || cap > 1024))) {
                return "ERR vr_upload [<pool contents handed to the GPU 0|1> [pending MiB 16..1024]]";
            }
            control.pool_upload_async.store(async != 0);
            control.pool_upload_pending_mib.store(cap);
        }
        return "OK pool_upload_async=" + std::to_string(control.pool_upload_async.load()) +
               " pending_mib=" + std::to_string(control.pool_upload_pending_mib.load());
    }
    if (command == "vr_drs") {
        std::string action, extra;
        if ((stream >> action) && (action != "reset" || (stream >> extra))) {
            return "ERR vr_drs [reset]";
        }
        auto& stereo = VideoCommon::VR::nvn_stereo;
        using Size = VideoCommon::VR::NvnStereoControl::PictureSize;
        Size crop, scene;
        {
            std::scoped_lock lock{stereo.picture_mutex};
            if (action == "reset") {
                stereo.crop_size = {};
                stereo.scene_size = {};
            }
            crop = stereo.crop_size;
            scene = stereo.scene_size;
        }
        std::ostringstream out;
        out << "OK crop=" << crop.width << "x" << crop.height << " height_min=" << crop.low
            << " height_max=" << crop.high << " changes=" << crop.changes
            << " height_sum=" << crop.height_sum << " pictures=" << crop.samples
            << " scene=" << scene.width << "x" << scene.height << " scene_min=" << scene.low
            << " scene_max=" << scene.high << " scene_changes=" << scene.changes
            << " scene_sum=" << scene.height_sum << " scene_samples=" << scene.samples
            << " scene_missing=" << scene.missing;
        return out.str();
    }
    if (command == "vr_pressure") {
        unsigned reserve{}, idle{};
        if (!(stream >> reserve >> idle) || reserve < 1 || reserve > 40 || idle < 16 ||
            idle > 3600) {
            return "ERR vr_pressure <reserve % of device budget 1..40> <idle presents 16..3600>";
        }
        VideoCommon::VR::nvn_stereo.pressure_reserve_pct.store(reserve);
        VideoCommon::VR::nvn_stereo.pressure_idle_presents.store(idle);
        return "OK";
    }
    if (command == "vr_handover_dump") {
        VideoCommon::VR::handover_dump_request.store(1);
        return "OK the next handed-over picture goes to " + VideoCommon::VR::DumpDir() +
               " (detached hand-over only)";
    }
    if (command == "vr_refresh") {
        auto& refresh = VideoCommon::VR::xr_refresh;
        float hz{};
        if (stream >> hz) {
            if (hz < 30.0f || hz > 240.0f) {
                return "ERR vr_refresh [Hz, one of the rates the headset offers]";
            }
            refresh.request.store(hz);
            return "OK requested; vr_refresh shows the result";
        }
        std::ostringstream out;
        out << "OK supported=" << (refresh.supported.load() ? 1 : 0)
            << " current=" << refresh.current.load() << " offered=";
        const int count = refresh.offered_count.load();
        for (int i = 0; i < count; ++i) {
            out << (i == 0 ? "" : ",") << refresh.offered[static_cast<size_t>(i)].load();
        }
        out << " last_request=" << refresh.requested.load() << " result=" << refresh.result.load();
        return out.str();
    }
    if (command == "vr_timeline") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR vr_timeline <0|1>";
        }
        VideoCommon::VR::nvn_stereo.timeline.store(enabled != 0);
        return "OK";
    }
    if (command == "vr_vma_dump") {
        VideoCommon::VR::nvn_stereo.vma_dump_request.store(1);
        return "OK written at the next heartbeat (within 10 s)";
    }
    if (command == "vr_turbo") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR vr_turbo <0|1>";
        }
        VideoCommon::VR::nvn_stereo.turbo_paused.store(enabled ? 0 : 1);
        return "OK";
    }
    if (command.starts_with("vr")) {
        auto& tuning = VideoCommon::VR::vr_tuning;
        constexpr float radians = 0.01745329252f;
        if (command == "vr_dump") {
            unsigned count = 4;
            stream >> count;
            tuning.dump_frames.store(std::clamp(count, 1u, 16u));
            return "OK dumping eye images to " + VideoCommon::VR::DumpDir();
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
            std::string path = VideoCommon::VR::DumpDir() + "/vr-peek.bin";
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
            return VideoCommon::VR::camera_override.SaveScanSamples(VideoCommon::VR::DumpDir() +
                                                                    "/vr-scan");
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
        if (command == "vr_panel") {
            float metres{};
            if (!(stream >> metres) || !(metres >= .5f && metres <= 20.0f)) {
                return "ERR vr_panel <metres ahead of the head, 0.5..20>";
            }
            tuning.panel_distance.store(metres);
            return "OK panel distance set";
        }
        if (command == "vr_look_around" || command == "vr_behind") {
            auto& look = VideoCommon::VR::look_around;
            if (command == "vr_behind") {
                float right{}, up{}, forward{}, pitch{};
                if (!(stream >> right >> up >> forward >> pitch)) {
                    return "ERR vr_behind <right up forward pitch> (game units, degrees)";
                }
                look.right.store(right);
                look.up.store(up);
                look.forward.store(forward);
                look.pitch_degrees.store(pitch);
            } else if (int on{}; stream >> on) {
                look.enabled.store(on != 0);
                float start{}, stop{};
                if (stream >> start >> stop) {
                    if (!(stop > 0.0f && stop <= start && start < 180.0f)) {
                        return "ERR vr_look_around [0|1] [on off] (degrees, on >= off)";
                    }
                    look.on_degrees.store(start);
                    look.off_degrees.store(stop);
                }
            }
            std::ostringstream out;
            out << "look_around=" << look.enabled.load() << " on=" << look.on_degrees.load()
                << " off=" << look.off_degrees.load() << " hold=" << look.hold.load()
                << " behind=" << VideoCommon::VR::look_behind_camera.load() << " switches=" << look.switches.load()
                << " seat=" << look.right.load() << "," << look.up.load() << ","
                << look.forward.load() << "," << look.pitch_degrees.load();
            return out.str();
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
                << " mono=" << tuning.mono.load() << " panels=" << tuning.panels.load()
                << " mirror=" << tuning.mirror.load()
                << " panel=" << tuning.panel_distance.load()
                << " mirror_frames=" << tuning.mirror_frames.load()
                << " vr_direct_frames=" << tuning.direct_frames.load()
                << " vr_offscreen_frames=" << tuning.offscreen_frames.load()
                << " duplicates=" << tuning.duplicates.load()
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
        if (command == "vr_mirror") {
            int value{};
            if (!(stream >> value) || (value != 0 && value != 1)) {
                return "ERR vr_mirror <0|1>";
            }
            tuning.mirror.store(value != 0);
            return value ? "OK desktop mirror enabled" : "OK headset-only presentation enabled";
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
    if (command == "stereo_mask") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_mask <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.replay_mask = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK compatible two-colour mask replay enabled" :
                         "OK compatible two-colour mask replay disabled";
    }
    if (command == "stereo_lens") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_lens <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.retarget_lens = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK private scalar lens retargeting enabled" :
                         "OK private scalar lens retargeting disabled";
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
            return "ERR stereo_live <0|1> [frames 0..3600; 0=until disabled]";
        }
        stream >> std::ws;
        if (!stream.eof() && (!(stream >> frames) || frames > 3600)) {
            return "ERR live frame limit must be 0..3600 (0=until disabled)";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.enabled = enabled != 0;
        settings.continuous = enabled != 0;
        settings.live_frame_limit = frames;
        settings.skip_bank8 = false;
        VideoCommon::VR::geometry_probe.Set(settings);
        return !enabled ? "OK live stereo disabled"
               : frames == 0 ? "OK session live stereo enabled; awaiting headset frustums"
                             : "OK bounded live stereo enabled; awaiting headset frustums";
    }
    if (command == "stereo_canonical" || command == "stereo_history" ||
        command == "stereo_camcompute" || command == "stereo_bloom") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR " + command + " <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        (command == "stereo_canonical" ? settings.canonical_left
         : command == "stereo_history" ? settings.history_camera
         : command == "stereo_bloom"   ? settings.screen_chain
                                       : settings.camera_compute) = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        if (command == "stereo_canonical") {
            return enabled ? "OK guest render is the left eye; right eye replayed"
                           : "OK both eyes replayed beside the guest render";
        }
        if (command == "stereo_bloom") {
            return enabled ? "OK small screen-proportional passes replayed per eye"
                           : "OK small dependent passes left canonical";
        }
        if (command == "stereo_camcompute") {
            return enabled ? "OK camera-reading image compute replayed per eye"
                           : "OK only eye-image-dependent compute replayed";
        }
        return enabled ? "OK eye history cameras follow the sampled history"
                       : "OK eye history cameras use the eye's own camera";
    }
    if (command == "stereo_depthray") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_depthray <0|1>";
        }
        VideoCommon::VR::compact_depth_camera.store(enabled != 0);
        return enabled ? "OK compact compute depth camera retargeted"
                       : "OK compact compute depth camera left canonical";
    }
    if (command == "stereo_sky") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_sky <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.retarget_sky = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK inverse sky cameras retargeted per eye"
                       : "OK inverse sky cameras left canonical";
    }
    if (command == "stereo_masklens") {
        int mode{};
        if (!(stream >> mode) || mode < 0 || mode > 1) {
            return "ERR stereo_masklens <0|1>";
        }
        VideoCommon::VR::shadow_mask_lens.store(mode != 0, std::memory_order_relaxed);
        return mode ? "OK shadow-mask lens retargeted per eye" : "OK shadow-mask lens canonical";
    }
    if (command == "stereo_cascades" || command == "stereo_volume" || command == "stereo_blobs") {
        int mode{};
        if (!(stream >> mode) || mode < 0 || mode > 1) {
            return "ERR " + command + " <0|1>";
        }
        (command == "stereo_cascades" ? VideoCommon::VR::shadow_cascades
         : command == "stereo_volume" ? VideoCommon::VR::volume_camera
                                      : VideoCommon::VR::instance_tables)
            .store(mode != 0, std::memory_order_relaxed);
        std::ostringstream out;
        out << "OK " << command << (mode ? " per eye" : " as the game's camera")
            << "; matches cascades=" << VideoCommon::VR::shadow_cascade_matches.load()
            << " volume=" << VideoCommon::VR::volume_camera_matches.load()
            << " blobs=" << VideoCommon::VR::instance_table_matches.load();
        return out.str();
    }
    if (command == "stereo_head") {
        // Offline (no headset, EDEN_VR_NULL_RUNTIME): turns both eyes' poses, as a head would.
        float yaw{}, pitch{};
        if (!(stream >> yaw >> pitch) || !std::isfinite(yaw) || !std::isfinite(pitch)) {
            return "ERR stereo_head <yaw degrees, positive looks right> <pitch degrees, up>";
        }
        constexpr float half_radians = 0.00872664626f;
        const float cy = std::cos(-yaw * half_radians), sy = std::sin(-yaw * half_radians);
        const float cp = std::cos(pitch * half_radians), sp = std::sin(pitch * half_radians);
        const std::array<float, 4> q{cy * sp, sy * cp, -sy * sp, cy * cp};
        std::array<VideoCommon::VR::GeometryEyePose, 2> poses{};
        for (auto& pose : poses) {
            pose.orientation = q;
        }
        VideoCommon::VR::geometry_probe.SetHeadsetPoses(poses);
        const float x = q[0], y = q[1], z = q[2], w = q[3];
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.mount.has_head = yaw != 0 || pitch != 0;
        settings.mount.head = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 0,
                               2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), 0,
                               2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y), 0,
                               0, 0, 0, 1};
        VideoCommon::VR::geometry_probe.Set(settings);
        return "OK head turned";
    }
    if (command == "stereo_eye") {
        // VTX-HLE: which eye the window (and screenshots) shows.
        int eye{};
        if (!(stream >> eye) || (eye != 0 && eye != 1)) {
            return "ERR stereo_eye <0|1>";
        }
        VideoCommon::VR::nvn_stereo.present_eye.store(eye);
        return eye ? "OK window shows the right eye" : "OK window shows the left eye";
    }
    if (command == "stereo_dbg") {
        unsigned long long value{};
        if (!(stream >> value)) {
            return "ERR stereo_dbg <bits>";
        }
        VideoCommon::VR::nvn_stereo.debug.store(static_cast<u32>(value));
        return "OK";
    }
    if (command == "stereo_show") {
        int value{};
        if (!(stream >> value)) {
            return "ERR stereo_show <both-eyes pass of the frame, 0 = off>";
        }
        VideoCommon::VR::nvn_stereo.show.store(value);
        return "OK";
    }
    if (command == "stereo_stop") {
        int value{};
        if (!(stream >> value)) {
            return "ERR stereo_stop <last both-eyes pass of the frame the right eye draws, 0 = off>";
        }
        VideoCommon::VR::nvn_stereo.stop.store(value);
        return "OK";
    }
    if (command == "stereo_submit") {
        int interval{}, pass{};
        if (!(stream >> interval) || interval < 0 || (interval != 0 && !(stream >> pass)) ||
            pass < 0) {
            return "ERR stereo_submit <interval us, 0 = the flat policy> <open-pass us>";
        }
        VideoCommon::VR::nvn_stereo.submit_us.store(interval);
        VideoCommon::VR::nvn_stereo.submit_pass_us.store(pass);
        return "OK";
    }
    if (command == "stereo_fence") {
        int window{};
        int lag{};
        if (!(stream >> window) || window < 0 || window > 64 ||
            (!(stream >> std::ws).eof() && (!(stream >> lag) || (lag != 0 && lag != 1)))) {
            return "ERR stereo_fence <0 = wait for the GPU | submissions the GPU may still owe> "
                   "[1 = release one frame earlier (experiment)]";
        }
        VideoCommon::VR::nvn_stereo.early_fence.store(window);
        VideoCommon::VR::nvn_stereo.early_fence_lag.store(lag);
        return "OK";
    }
    if (command == "profile_dump") {
        // An instrumented (clang -fprofile-generate) build writes its counters now: test runs are
        // stopped from outside, which skips the write at exit.
#ifdef EGLANTINE_PROFILE_DUMP
        return __llvm_profile_write_file() == 0 ? "OK profile written" : "ERR profile write failed";
#else
        return "ERR not an instrumented build";
#endif
    }
    if (command == "stereo_trace") {
        VideoCommon::VR::nvn_stereo.trace.store(1);
        return "OK the next stereo frame is logged pass by pass";
    }
    if (command == "stereo_flatwatch") {
        int count{};
        if (!(stream >> count) || count < 0 || count > 64) {
            return "ERR stereo_flatwatch <flat pictures in a race to explain in the log 0..64>";
        }
        VideoCommon::VR::nvn_stereo.flat_trace.store(count);
        VideoCommon::VR::nvn_stereo.blank_trace.store(count);
        return "OK";
    }
    if (command == "stereo_raceonly") {
        int mode{};
        if (!(stream >> mode) || mode < 0 || mode > 1) {
            return "ERR stereo_raceonly <0|1>";
        }
        VideoCommon::VR::nvn_stereo.race_only.store(mode != 0, std::memory_order_relaxed);
        return mode ? "OK stereo only behind the kart; menus and scenes flat"
                    : "OK stereo for every frame";
    }
    if (command == "stereo_refs") {
        auto& s = VideoCommon::VR::nvn_stereo;
        std::ostringstream out;
        std::scoped_lock lock{s.refs_mutex};
        for (const auto& r : s.refs) {
            if (r[0] != 0) {
                out << "[p0=" << r[0] << " p5=" << r[1] << " p2=" << r[2] << " p6=" << r[3]
                    << " near=" << r[5] / (r[4] - 1.0f) << " far=" << r[5] / (r[4] + 1.0f) << "] ";
            }
        }
        for (const auto& reject : s.rejects) {
            if (reject.count != 0) {
                const auto& r = reject.p;
                out << "\nrejected x" << reject.count << " (reason " << reject.reason << ", bank "
                    << "size " << reject.size << ", last frame " << reject.frame << "): p0="
                    << r[0] << " p5=" << r[1] << " p2=" << r[2] << " p6=" << r[3]
                    << " near=" << r[5] / (r[4] - 1.0f) << " far=" << r[5] / (r[4] + 1.0f);
            }
        }
        return out.str().empty() ? "none" : out.str();
    }
    if (command == "stereo_nvn") {
        const auto& s = VideoCommon::VR::nvn_stereo;
        std::ostringstream out;
        out << "frames=" << VideoCommon::VR::geometry_probe.live_frames.load()
            << " pairs=" << s.pairs.load() << " eye_passes=" << s.eye_passes.load()
            << " mono_passes=" << s.mono_passes.load() << " flagged=" << s.flagged.load()
            << " seeds=" << s.seeds.load() << " invalidations=" << s.invalidations.load()
            << " camera_copies=" << s.camera_copies.load()
            << " eye_dispatches=" << s.eye_dispatches.load()
            << " eye_copies=" << s.eye_copies.load() << " ui_cameras=" << s.ui_cameras.load()
            << " twins_released=" << s.twins_released.load()
            << " stale_targets_released=" << s.stale_targets_released.load()
            << " race=" << s.race.load()
            << " chase_presents=" << s.chase_presents.load()
            << " other_presents=" << s.other_presents.load()
            << " blank_presents=" << s.blank_presents.load()
            << " race_blank_presents=" << s.race_blank_presents.load()
            << " race_flat_presents=" << s.race_flat_presents.load()
            << " present_eye=" << s.present_eye.load()
            << " dbg_draws=" << s.dbg_draws.load() << " dbg_same_pipe=" << s.dbg_same_pipe.load()
            << " dbg_same_tex=" << s.dbg_same_tex.load() << " dbg_same_uni=" << s.dbg_same_uni.load()
            << " dbg_same_all=" << s.dbg_same_all.load()
            << " dbg_pipe_fast=" << s.dbg_pipe_fast.load()
            << " dbg_pipe_memo=" << s.dbg_pipe_memo.load()
            << " dbg_pipe_new=" << s.dbg_pipe_new.load()
            << " dbg_img_hit=" << s.dbg_img_hit.load()
            << " dbg_img_build=" << s.dbg_img_build.load()
            << " es_calls=" << s.es_calls.load() << " es_cond=" << s.es_cond.load()
            << " es_inline=" << s.es_inline.load() << " es_clears=" << s.es_clears.load()
            << " es_time=" << s.es_time.load() << " es_pass=" << s.es_pass.load()
            << " es_flat=" << s.es_flat.load() << " es_pieces=" << s.es_pieces.load()
            << " es_piece_us=" << s.es_piece_us.load()
            << " es_suspends=" << s.es_suspends.load()
            << " early_fence=" << s.early_fence.load()
            << " early_fence_hits=" << s.early_fence_hits.load();
        return out.str();
    }
    if (command == "stereo_bench") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_bench <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.bench = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK live pairs may use stereo_fov without a headset (timing only)"
                       : "OK live pairs require headset frustums";
    }
    if (command == "stereo_reuse") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_reuse <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.reuse_images = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK completed private eye images reused" : "OK private eye images not reused";
    }
    if (command == "stereo_ui") {
        int enabled{};
        if (!(stream >> enabled) || (enabled != 0 && enabled != 1)) {
            return "ERR stereo_ui <0|1>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.retarget_ui = enabled != 0;
        VideoCommon::VR::geometry_probe.Set(settings);
        return enabled ? "OK validated UI cameras mapped per eye" : "OK UI cameras canonical";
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
        if (!(stream >> enabled) || enabled < 0 || enabled > 2) {
            return "ERR stereo_seed <1 canonical seed | 0 clear all | 2 clear color only>";
        }
        auto settings = VideoCommon::VR::geometry_probe.Snapshot();
        settings.canonical_seed = enabled != 0;
        settings.clear_seed_color = enabled == 2;
        VideoCommon::VR::geometry_probe.Set(settings);
        if (enabled == 2) {
            return "OK eyes clear color only; actual depth/stencil seed retained";
        }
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
