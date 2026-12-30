// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "common/common_types.h"

namespace InputCommon {

struct RawMouseDeviceInfo {
    std::string device_id;
    std::string display_name;
    u16 vendor_id{0};
    u16 product_id{0};
    std::string short_hash;
    bool connected{true};
};

struct RawMousePacket {
    std::string device_id;
    s32 dx{0};
    s32 dy{0};
    s32 wheel_x{0};
    s32 wheel_y{0};
    u32 button_down_mask{0};
    u32 button_up_mask{0};
    u64 timestamp_us{0};
};

struct RawMouseBindResult {
    bool bound{false};
    RawMouseDeviceInfo device;
};

class RawMouseManager {
public:
    static constexpr u32 BtnLeft = 1u << 0;
    static constexpr u32 BtnRight = 1u << 1;
    static constexpr u32 BtnMiddle = 1u << 2;
    static constexpr u32 BtnX1 = 1u << 3;
    static constexpr u32 BtnX2 = 1u << 4;
    static constexpr const char* SystemTouchpadDeviceId = "WIN32_SYSTEM_TOUCHPAD";

    static RawMouseManager& Instance() noexcept;

    void Start();
    void Stop();
    [[nodiscard]] bool IsRunning() const noexcept;

    [[nodiscard]] std::vector<RawMouseDeviceInfo> EnumerateDevices();

    void StartBindCapture(u32 timeout_ms,
                          std::function<void(const RawMouseBindResult&)> callback);
    void CancelBindCapture();
    [[nodiscard]] bool IsBindCaptureActive() const noexcept;
    [[nodiscard]] u32 GetBindCaptureRemainingMs() const noexcept;

    void ProcessSyntheticPacket(const RawMousePacket& packet);

    static bool ParseVidPidFromDevicePath(const std::string& path, u16& out_vid,
                                          u16& out_pid) noexcept;
    static std::string ComputeShortDeviceHash(const std::string& device_id);
    static std::string FormatDisplayLabel(const std::string& friendly_name, u16 vid, u16 pid,
                                          const std::string& short_hash);

    static u32 ApplyButtonTransition(u32 current_mask, u32 down_mask, u32 up_mask) noexcept;

private:
    RawMouseManager();
    ~RawMouseManager();

    RawMouseManager(const RawMouseManager&) = delete;
    RawMouseManager& operator=(const RawMouseManager&) = delete;

    struct DeviceTrackState {
        RawMouseDeviceInfo info;
        u32 button_mask{0};
        s32 bind_accum_motion{0};
        s32 wheel_x_accum{0};
        s32 wheel_y_accum{0};
        bool has_last_abs{false};
        s32 last_abs_x{0};
        s32 last_abs_y{0};
    };

    void HandleDecodedPacket(const RawMousePacket& packet,
                             const std::string& fallback_friendly_name);
    void CheckBindTimeoutLocked(u64 now_us,
                                std::function<void(const RawMouseBindResult&)>& out_cb,
                                RawMouseBindResult& out_res);

#ifdef _WIN32
    void MessageLoopThread();
    static long long __stdcall WindowProc(void* hwnd, unsigned int msg, unsigned long long wparam,
                                          long long lparam);
    void HandleWmInput(void* lparam);
    void HandleWmInputDeviceChange(unsigned long long wparam, void* lparam);
    void RegisterRawInputOnWindow(void* hwnd);
    void RefreshDeviceTableWin32();
    RawMouseDeviceInfo ResolveHandleWin32(void* hdevice);
#endif

    mutable std::mutex mutex;
    std::unordered_map<std::string, DeviceTrackState> devices_by_id;
    std::unordered_map<std::uintptr_t, std::string> handle_to_id;

    bool bind_active{false};
    u64 bind_deadline_us{0};
    std::function<void(const RawMouseBindResult&)> bind_callback;

    std::atomic<bool> running{false};
    std::atomic<void*> message_hwnd{nullptr};
    std::mutex lifecycle_mutex;
    std::condition_variable lifecycle_cv;
    bool thread_ready{false};
    std::thread worker_thread;
};

}
