// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input_common/drivers/raw_mouse_win.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "common/galaxy_mouse.h"
#include "common/joycon2_mouse.h"
#ifndef SW2_RAW_MOUSE_NO_LOGGING
#include "common/logging.h"
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace InputCommon {
namespace {

constexpr s32 kBindMotionThresholdCounts = 16;

u64 SteadyNowUs() noexcept {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

bool ParseHex4(const std::string& s, std::size_t pos, u16& out) noexcept {
    if (pos + 4 > s.size()) {
        return false;
    }
    u16 val = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const unsigned char c = static_cast<unsigned char>(s[pos + i]);
        u16 nib = 0;
        if (c >= '0' && c <= '9') {
            nib = static_cast<u16>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            nib = static_cast<u16>(10 + (c - 'a'));
        } else if (c >= 'A' && c <= 'F') {
            nib = static_cast<u16>(10 + (c - 'A'));
        } else {
            return false;
        }
        val = static_cast<u16>((val << 4) | nib);
    }
    out = val;
    return true;
}

#ifdef _WIN32
std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

std::string LookupFriendlyNameRegistry(const std::string& device_path) {
    if (device_path.size() < 8) {
        return {};
    }
    std::string trimmed = device_path;
    if (trimmed.rfind("\\\\?\\", 0) == 0 || trimmed.rfind("\\??\\", 0) == 0) {
        trimmed = trimmed.substr(4);
    }
    const std::size_t p1 = trimmed.find('#');
    if (p1 == std::string::npos) {
        return {};
    }
    const std::size_t p2 = trimmed.find('#', p1 + 1);
    if (p2 == std::string::npos) {
        return {};
    }
    const std::size_t p3 = trimmed.find('#', p2 + 1);
    const std::string bus = trimmed.substr(0, p1);
    const std::string dev = trimmed.substr(p1 + 1, p2 - p1 - 1);
    const std::string inst =
        (p3 == std::string::npos) ? trimmed.substr(p2 + 1) : trimmed.substr(p2 + 1, p3 - p2 - 1);
    const std::string reg_path = "SYSTEM\\CurrentControlSet\\Enum\\" + bus + "\\" + dev + "\\" + inst;

    HKEY key = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, reg_path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return {};
    }
    std::array<char, 256> buf{};
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(buf.size() - 1);
    std::string result;
    if (RegQueryValueExA(key, "FriendlyName", nullptr, &type,
                         reinterpret_cast<LPBYTE>(buf.data()), &size) == ERROR_SUCCESS &&
        type == REG_SZ && size > 1) {
        result = std::string(buf.data());
    } else {
        size = static_cast<DWORD>(buf.size() - 1);
        if (RegQueryValueExA(key, "DeviceDesc", nullptr, &type,
                             reinterpret_cast<LPBYTE>(buf.data()), &size) == ERROR_SUCCESS &&
            type == REG_SZ && size > 1) {
            result = std::string(buf.data());
            const std::size_t semi = result.rfind(';');
            if (semi != std::string::npos && semi + 1 < result.size()) {
                result = result.substr(semi + 1);
            }
        }
    }
    RegCloseKey(key);
    return result;
}
#endif

}

RawMouseManager& RawMouseManager::Instance() noexcept {
    static RawMouseManager instance;
    return instance;
}

RawMouseManager::RawMouseManager() = default;

RawMouseManager::~RawMouseManager() {
    Stop();
}

bool RawMouseManager::ParseVidPidFromDevicePath(const std::string& path, u16& out_vid,
                                                u16& out_pid) noexcept {
    out_vid = 0;
    out_pid = 0;
    std::string upper = path;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const std::size_t vpos = upper.find("VID_");
    const std::size_t ppos = upper.find("PID_");
    if (vpos == std::string::npos || ppos == std::string::npos) {
        return false;
    }
    u16 vid = 0;
    u16 pid = 0;
    if (!ParseHex4(upper, vpos + 4, vid) || !ParseHex4(upper, ppos + 4, pid)) {
        return false;
    }
    out_vid = vid;
    out_pid = pid;
    return true;
}

std::string RawMouseManager::ComputeShortDeviceHash(const std::string& device_id) {
    u32 hash = 2166136261u;
    for (unsigned char c : device_id) {
        hash ^= static_cast<u32>(std::toupper(c));
        hash *= 16777619u;
    }
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(hash & 0xffffu));
    return std::string(buf);
}

std::string RawMouseManager::FormatDisplayLabel(const std::string& friendly_name, u16 vid, u16 pid,
                                                const std::string& short_hash) {
    const std::string base = friendly_name.empty() ? std::string("PC Mouse") : friendly_name;
    char suffix[48]{};
    if (vid != 0 || pid != 0) {
        std::snprintf(suffix, sizeof(suffix), " [%04X:%04X #%s]", static_cast<unsigned>(vid),
                      static_cast<unsigned>(pid), short_hash.c_str());
    } else {
        std::snprintf(suffix, sizeof(suffix), " [#%s]", short_hash.c_str());
    }
    return base + suffix;
}

u32 RawMouseManager::ApplyButtonTransition(u32 current_mask, u32 down_mask,
                                           u32 up_mask) noexcept {
    return (current_mask | down_mask) & ~up_mask;
}

void RawMouseManager::Start() {
    if (running.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
#ifdef _WIN32
    if (worker_thread.joinable()) {
        worker_thread.join();
    }
    RefreshDeviceTableWin32();
    {
        std::scoped_lock lk{lifecycle_mutex};
        thread_ready = false;
    }
    worker_thread = std::thread([this] { MessageLoopThread(); });
    std::unique_lock lk{lifecycle_mutex};
    lifecycle_cv.wait(lk, [this] { return thread_ready; });
#endif
}

void RawMouseManager::Stop() {
    const bool was_running = running.exchange(false, std::memory_order_acq_rel);
#ifdef _WIN32
    if (was_running) {
        void* const hwnd = message_hwnd.load(std::memory_order_acquire);
        if (hwnd != nullptr) {
            PostMessageW(static_cast<HWND>(hwnd), WM_CLOSE, 0, 0);
        }
    }
    if (worker_thread.joinable()) {
        worker_thread.join();
    }
#else
    (void)was_running;
#endif
    CancelBindCapture();
}

bool RawMouseManager::IsRunning() const noexcept {
    return running.load(std::memory_order_acquire);
}

std::vector<RawMouseDeviceInfo> RawMouseManager::EnumerateDevices() {
#ifdef _WIN32
    RefreshDeviceTableWin32();
#endif
    std::scoped_lock lk{mutex};
    std::vector<RawMouseDeviceInfo> out;
    out.reserve(devices_by_id.size());
    for (const auto& [id, st] : devices_by_id) {
        if (st.info.connected) {
            out.push_back(st.info);
        }
    }
    std::sort(out.begin(), out.end(),
              [](const RawMouseDeviceInfo& a, const RawMouseDeviceInfo& b) {
                  return a.display_name < b.display_name;
              });
    return out;
}

void RawMouseManager::StartBindCapture(u32 timeout_ms,
                                       std::function<void(const RawMouseBindResult&)> callback) {
    if (!IsRunning()) {
        Start();
    }
    std::scoped_lock lk{mutex};
    for (auto& [id, st] : devices_by_id) {
        st.bind_accum_motion = 0;
    }
    bind_active = true;
    bind_deadline_us = SteadyNowUs() + static_cast<u64>(std::clamp(timeout_ms, 500u, 30000u)) * 1000u;
    bind_callback = std::move(callback);
}

void RawMouseManager::CancelBindCapture() {
    std::function<void(const RawMouseBindResult&)> cb;
    {
        std::scoped_lock lk{mutex};
        if (!bind_active) {
            return;
        }
        bind_active = false;
        bind_deadline_us = 0;
        cb = std::move(bind_callback);
    }
    if (cb) {
        cb(RawMouseBindResult{.bound = false, .device = {}});
    }
}

bool RawMouseManager::IsBindCaptureActive() const noexcept {
    std::scoped_lock lk{mutex};
    return bind_active;
}

u32 RawMouseManager::GetBindCaptureRemainingMs() const noexcept {
    std::scoped_lock lk{mutex};
    if (!bind_active) {
        return 0;
    }
    const u64 now = SteadyNowUs();
    if (now >= bind_deadline_us) {
        return 0;
    }
    return static_cast<u32>((bind_deadline_us - now + 999u) / 1000u);
}

void RawMouseManager::CheckBindTimeoutLocked(u64 now_us,
                                             std::function<void(const RawMouseBindResult&)>& out_cb,
                                             RawMouseBindResult& out_res) {
    if (bind_active && now_us >= bind_deadline_us) {
        bind_active = false;
        bind_deadline_us = 0;
        out_res = RawMouseBindResult{.bound = false, .device = {}};
        out_cb = std::move(bind_callback);
    }
}

void RawMouseManager::ProcessSyntheticPacket(const RawMousePacket& packet) {
    HandleDecodedPacket(packet, "Synthetic PC Mouse");
}

void RawMouseManager::HandleDecodedPacket(const RawMousePacket& packet,
                                          const std::string& fallback_friendly_name) {
    if (packet.device_id.empty()) {
        return;
    }
    const u64 now_us = packet.timestamp_us != 0 ? packet.timestamp_us : SteadyNowUs();
    u32 new_button_mask = 0;
    std::function<void(const RawMouseBindResult&)> completed_cb;
    RawMouseBindResult completed_res{};
    {
        std::scoped_lock lk{mutex};
        auto& track = devices_by_id[packet.device_id];
        if (track.info.device_id.empty()) {
            track.info.device_id = packet.device_id;
            ParseVidPidFromDevicePath(packet.device_id, track.info.vendor_id,
                                      track.info.product_id);
            track.info.short_hash = ComputeShortDeviceHash(packet.device_id);
            track.info.display_name =
                FormatDisplayLabel(fallback_friendly_name, track.info.vendor_id,
                                   track.info.product_id, track.info.short_hash);
        }
        track.info.connected = true;
        track.button_mask = ApplyButtonTransition(track.button_mask, packet.button_down_mask,
                                                  packet.button_up_mask);
        new_button_mask = track.button_mask;

        if (bind_active) {
            if (now_us >= bind_deadline_us) {
                CheckBindTimeoutLocked(now_us, completed_cb, completed_res);
            } else {
                track.bind_accum_motion += std::abs(packet.dx) + std::abs(packet.dy);
                if (track.bind_accum_motion >= kBindMotionThresholdCounts) {
                    bind_active = false;
                    bind_deadline_us = 0;
                    completed_res = RawMouseBindResult{.bound = true, .device = track.info};
                    completed_cb = std::move(bind_callback);
                }
            }
        }
    }

    Common::Input::JoyCon2MouseHub::Instance().ReportRawMouseInput(
        packet.device_id, packet.dx, packet.dy, packet.wheel_x, packet.wheel_y, new_button_mask,
        now_us);
    Common::Input::GalaxyMouseModule::Instance().FeedRawPcDelta(
        packet.device_id, static_cast<f64>(packet.dx), static_cast<f64>(packet.dy), packet.wheel_y,
        new_button_mask, now_us);

    if (completed_cb) {
        completed_cb(completed_res);
    }
}

#ifdef _WIN32

void RawMouseManager::RefreshDeviceTableWin32() {
    UINT num_devices = 0;
    if (GetRawInputDeviceList(nullptr, &num_devices, sizeof(RAWINPUTDEVICELIST)) != 0 ||
        num_devices == 0) {
        return;
    }
    std::vector<RAWINPUTDEVICELIST> list(num_devices);
    if (GetRawInputDeviceList(list.data(), &num_devices, sizeof(RAWINPUTDEVICELIST)) ==
        static_cast<UINT>(-1)) {
        return;
    }

    std::unordered_map<std::uintptr_t, RawMouseDeviceInfo> fresh;
    for (UINT i = 0; i < num_devices; ++i) {
        if (list[i].dwType != RIM_TYPEMOUSE) {
            continue;
        }
        RawMouseDeviceInfo info = ResolveHandleWin32(list[i].hDevice);
        if (!info.device_id.empty()) {
            fresh.emplace(reinterpret_cast<std::uintptr_t>(list[i].hDevice), std::move(info));
        }
    }

    std::scoped_lock lk{mutex};
    for (auto& [id, st] : devices_by_id) {
        st.info.connected = false;
    }
    handle_to_id.clear();
    for (const auto& [hkey, info] : fresh) {
        handle_to_id[hkey] = info.device_id;
        auto& st = devices_by_id[info.device_id];
        st.info = info;
        st.info.connected = true;
    }
}

RawMouseDeviceInfo RawMouseManager::ResolveHandleWin32(void* hdevice) {
    RawMouseDeviceInfo info{};
    if (hdevice == nullptr) {
        return info;
    }
    UINT name_len = 0;
    if (GetRawInputDeviceInfoW(static_cast<HANDLE>(hdevice), RIDI_DEVICENAME, nullptr, &name_len) !=
            0 ||
        name_len == 0) {
        return info;
    }
    std::wstring wname(name_len, L'\0');
    if (GetRawInputDeviceInfoW(static_cast<HANDLE>(hdevice), RIDI_DEVICENAME, wname.data(),
                               &name_len) == static_cast<UINT>(-1)) {
        return info;
    }
    while (!wname.empty() && wname.back() == L'\0') {
        wname.pop_back();
    }
    info.device_id = WideToUtf8(wname);
    if (info.device_id.empty()) {
        return info;
    }
    ParseVidPidFromDevicePath(info.device_id, info.vendor_id, info.product_id);
    info.short_hash = ComputeShortDeviceHash(info.device_id);
    const std::string friendly = LookupFriendlyNameRegistry(info.device_id);
    info.display_name =
        FormatDisplayLabel(friendly, info.vendor_id, info.product_id, info.short_hash);
    info.connected = true;
    return info;
}

void RawMouseManager::RegisterRawInputOnWindow(void* hwnd) {
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = RIDEV_INPUTSINK | RIDEV_DEVNOTIFY;
    rid.hwndTarget = static_cast<HWND>(hwnd);
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
#ifndef SW2_RAW_MOUSE_NO_LOGGING
        LOG_ERROR(Input, "RawMouseManager: RegisterRawInputDevices failed, error={}",
                  GetLastError());
#endif
    } else {
#ifndef SW2_RAW_MOUSE_NO_LOGGING
        LOG_INFO(Input, "RawMouseManager: registered Win32 Raw Input multi-mouse sink");
#endif
    }
}

void RawMouseManager::HandleWmInput(void* lparam) {
    const auto process_raw = [this](const RAWINPUT& raw, u64 now_us) {
        if (raw.header.dwType != RIM_TYPEMOUSE) {
            return;
        }
        const RAWMOUSE& m = raw.data.mouse;

        std::string device_id;
        std::string fallback_name = "PC Mouse";
        if (raw.header.hDevice == nullptr) {
            device_id = SystemTouchpadDeviceId;
            fallback_name = "Laptop Trackpad / System Pointer";
        } else {
            const std::uintptr_t hkey = reinterpret_cast<std::uintptr_t>(raw.header.hDevice);
            {
                std::scoped_lock lk{mutex};
                const auto it = handle_to_id.find(hkey);
                if (it != handle_to_id.end()) {
                    device_id = it->second;
                }
            }
            if (device_id.empty()) {
                const RawMouseDeviceInfo resolved = ResolveHandleWin32(raw.header.hDevice);
                if (resolved.device_id.empty()) {
                    device_id = SystemTouchpadDeviceId;
                    fallback_name = "Laptop Trackpad / System Pointer";
                } else {
                    device_id = resolved.device_id;
                    std::scoped_lock lk{mutex};
                    handle_to_id[hkey] = device_id;
                    auto& st = devices_by_id[device_id];
                    st.info = resolved;
                    st.info.connected = true;
                }
            }
        }

        s32 dx = static_cast<s32>(m.lLastX);
        s32 dy = static_cast<s32>(m.lLastY);
        if ((m.usFlags & MOUSE_MOVE_ABSOLUTE) != 0) {
            const bool virtual_desktop = (m.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
            const int screen_w =
                std::max(1, GetSystemMetrics(virtual_desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN));
            const int screen_h =
                std::max(1, GetSystemMetrics(virtual_desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN));
            const s32 px = static_cast<s32>(
                std::lround(static_cast<double>(m.lLastX) * static_cast<double>(screen_w) / 65535.0));
            const s32 py = static_cast<s32>(
                std::lround(static_cast<double>(m.lLastY) * static_cast<double>(screen_h) / 65535.0));
            std::scoped_lock lk{mutex};
            auto& st = devices_by_id[device_id];
            if (!st.has_last_abs) {
                st.has_last_abs = true;
                st.last_abs_x = px;
                st.last_abs_y = py;
                dx = 0;
                dy = 0;
            } else {
                dx = std::clamp(px - st.last_abs_x, -256, 256);
                dy = std::clamp(py - st.last_abs_y, -256, 256);
                st.last_abs_x = px;
                st.last_abs_y = py;
            }
        }

        RawMousePacket pkt{};
        pkt.device_id = device_id;
        pkt.dx = dx;
        pkt.dy = dy;
        pkt.timestamp_us = now_us;

        const USHORT bf = m.usButtonFlags;
        if ((bf & RI_MOUSE_LEFT_BUTTON_DOWN) != 0) {
            pkt.button_down_mask |= BtnLeft;
        }
        if ((bf & RI_MOUSE_LEFT_BUTTON_UP) != 0) {
            pkt.button_up_mask |= BtnLeft;
        }
        if ((bf & RI_MOUSE_RIGHT_BUTTON_DOWN) != 0) {
            pkt.button_down_mask |= BtnRight;
        }
        if ((bf & RI_MOUSE_RIGHT_BUTTON_UP) != 0) {
            pkt.button_up_mask |= BtnRight;
        }
        if ((bf & RI_MOUSE_MIDDLE_BUTTON_DOWN) != 0) {
            pkt.button_down_mask |= BtnMiddle;
        }
        if ((bf & RI_MOUSE_MIDDLE_BUTTON_UP) != 0) {
            pkt.button_up_mask |= BtnMiddle;
        }
        if ((bf & RI_MOUSE_BUTTON_4_DOWN) != 0) {
            pkt.button_down_mask |= BtnX1;
        }
        if ((bf & RI_MOUSE_BUTTON_4_UP) != 0) {
            pkt.button_up_mask |= BtnX1;
        }
        if ((bf & RI_MOUSE_BUTTON_5_DOWN) != 0) {
            pkt.button_down_mask |= BtnX2;
        }
        if ((bf & RI_MOUSE_BUTTON_5_UP) != 0) {
            pkt.button_up_mask |= BtnX2;
        }
        if ((bf & RI_MOUSE_WHEEL) != 0) {
            const s32 raw_wheel = static_cast<s32>(static_cast<SHORT>(m.usButtonData));
            std::scoped_lock lk{mutex};
            auto& st = devices_by_id[device_id];
            st.wheel_y_accum += raw_wheel;
            const s32 steps = st.wheel_y_accum / WHEEL_DELTA;
            st.wheel_y_accum -= steps * WHEEL_DELTA;
            pkt.wheel_y = steps;
        }
        if ((bf & RI_MOUSE_HWHEEL) != 0) {
            const s32 raw_hwheel = static_cast<s32>(static_cast<SHORT>(m.usButtonData));
            std::scoped_lock lk{mutex};
            auto& st = devices_by_id[device_id];
            st.wheel_x_accum += raw_hwheel;
            const s32 steps = st.wheel_x_accum / WHEEL_DELTA;
            st.wheel_x_accum -= steps * WHEEL_DELTA;
            pkt.wheel_x = steps;
        }

        HandleDecodedPacket(pkt, fallback_name);
    };

    const u64 now_us = SteadyNowUs();
    std::array<u8, 128> stack_buf{};
    UINT size = static_cast<UINT>(stack_buf.size());
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, stack_buf.data(), &size,
                        sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
        size >= sizeof(RAWINPUTHEADER)) {
        RAWINPUT raw{};
        std::memcpy(&raw, stack_buf.data(), std::min<std::size_t>(size, sizeof(RAWINPUT)));
        process_raw(raw, now_us);
    }

    std::array<u8, 4096> drain_buf{};
    for (int pass = 0; pass < 4; ++pass) {
        UINT buf_size = static_cast<UINT>(drain_buf.size());
        const UINT count = GetRawInputBuffer(reinterpret_cast<PRAWINPUT>(drain_buf.data()),
                                             &buf_size, sizeof(RAWINPUTHEADER));
        if (count == 0 || count == static_cast<UINT>(-1)) {
            break;
        }
        PRAWINPUT cur = reinterpret_cast<PRAWINPUT>(drain_buf.data());
        const std::uintptr_t end_addr =
            reinterpret_cast<std::uintptr_t>(drain_buf.data()) + drain_buf.size();
        for (UINT i = 0; i < count; ++i) {
            if (cur->header.dwSize < sizeof(RAWINPUTHEADER)) {
                break;
            }
            process_raw(*cur, now_us);
            const std::uintptr_t next_addr =
                (reinterpret_cast<std::uintptr_t>(cur) + cur->header.dwSize + sizeof(void*) - 1u) &
                ~(sizeof(void*) - 1u);
            if (next_addr + sizeof(RAWINPUTHEADER) > end_addr) {
                break;
            }
            cur = reinterpret_cast<PRAWINPUT>(next_addr);
        }
    }
}

void RawMouseManager::HandleWmInputDeviceChange(unsigned long long wparam, void* lparam) {
    if (wparam == GIDC_ARRIVAL) {
        const RawMouseDeviceInfo info = ResolveHandleWin32(lparam);
        if (!info.device_id.empty()) {
            {
                std::scoped_lock lk{mutex};
                handle_to_id[reinterpret_cast<std::uintptr_t>(lparam)] = info.device_id;
                auto& st = devices_by_id[info.device_id];
                st.info = info;
                st.info.connected = true;
            }
            Common::Input::GalaxyMouseModule::Instance().NotifyDeviceReconnected(info.device_id);
        }
    } else if (wparam == GIDC_REMOVAL) {
        std::string removed_id;
        {
            std::scoped_lock lk{mutex};
            const auto it = handle_to_id.find(reinterpret_cast<std::uintptr_t>(lparam));
            if (it != handle_to_id.end()) {
                removed_id = it->second;
                const auto dev_it = devices_by_id.find(removed_id);
                if (dev_it != devices_by_id.end()) {
                    dev_it->second.info.connected = false;
                    dev_it->second.button_mask = 0;
                    dev_it->second.wheel_x_accum = 0;
                    dev_it->second.wheel_y_accum = 0;
                }
                handle_to_id.erase(it);
            }
        }
        if (!removed_id.empty()) {
            Common::Input::JoyCon2MouseHub::Instance().NotifyRawDeviceDisconnected(removed_id);
            Common::Input::GalaxyMouseModule::Instance().NotifyDeviceDisconnected(removed_id);
        }
    }
}

long long __stdcall RawMouseManager::WindowProc(void* hwnd_void, unsigned int msg,
                                                unsigned long long wparam, long long lparam) {
    HWND hwnd = static_cast<HWND>(hwnd_void);
    auto* self = reinterpret_cast<RawMouseManager*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if (self != nullptr) {
        if (msg == WM_INPUT) {
            self->HandleWmInput(reinterpret_cast<void*>(lparam));
            return 0;
        }
        if (msg == WM_INPUT_DEVICE_CHANGE) {
            self->HandleWmInputDeviceChange(wparam, reinterpret_cast<void*>(lparam));
            return 0;
        }
        if (msg == WM_CLOSE) {
            PostQuitMessage(0);
            return 0;
        }
        if (msg == WM_TIMER) {
            if (!self->running.load(std::memory_order_acquire)) {
                PostQuitMessage(0);
                return 0;
            }
            std::function<void(const RawMouseBindResult&)> cb;
            RawMouseBindResult res{};
            {
                std::scoped_lock lk{self->mutex};
                self->CheckBindTimeoutLocked(SteadyNowUs(), cb, res);
            }
            if (cb) {
                cb(res);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void RawMouseManager::MessageLoopThread() {
    static constexpr wchar_t kClassName[] = L"EglantineRawMouseSinkWindow";
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&RawMouseManager::WindowProc);
    wc.hInstance = hinst;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hinst,
                                this);
    if (hwnd == nullptr) {
#ifndef SW2_RAW_MOUSE_NO_LOGGING
        LOG_ERROR(Input, "RawMouseManager: CreateWindowExW(HWND_MESSAGE) failed, error={}",
                  GetLastError());
#endif
        running.store(false, std::memory_order_release);
        {
            std::scoped_lock lk{lifecycle_mutex};
            thread_ready = true;
        }
        lifecycle_cv.notify_all();
        return;
    }

    message_hwnd.store(hwnd, std::memory_order_release);
    RegisterRawInputOnWindow(hwnd);
    SetTimer(hwnd, 1, 100, nullptr);
    {
        std::scoped_lock lk{lifecycle_mutex};
        thread_ready = true;
    }
    lifecycle_cv.notify_all();

    MSG msg{};
    while (running.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(hwnd, 1);
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = RIDEV_REMOVE;
    rid.hwndTarget = nullptr;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));
    DestroyWindow(hwnd);
    message_hwnd.store(nullptr, std::memory_order_release);
}

#endif

}
