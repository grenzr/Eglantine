// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sw2_bridge_runtime.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "platform/win/sw2_win_ble.h"
#include "platform/win/sw2_win_hci.h"
#include "platform/win/sw2_win_usb.h"
#elif defined(__APPLE__)
#include "platform/macos/sw2_mac_ble.h"
#include "platform/posix/sw2_posix_usb.h"
#elif defined(__linux__)
#include "platform/linux/sw2_linux_ble.h"
#include "platform/posix/sw2_posix_usb.h"
#endif

namespace {
std::atomic<Sw2BridgeLogCallback> g_log_callback{nullptr};
}

extern "C" void sw2_bridge_set_log_callback(Sw2BridgeLogCallback callback) {
    g_log_callback.store(callback, std::memory_order_release);
}

extern "C" void sw2_bridge_log(int level, const char* format, ...) {
    char buffer[1024]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (const auto callback = g_log_callback.load(std::memory_order_acquire)) {
        callback(level, buffer);
        return;
    }
    std::fprintf(stderr, "%s\n", buffer);
}

namespace Sw2Bridge {

struct Runtime::Impl {
    bool started{false};
    std::atomic<bool> sleep_on_suspend{true};
    std::atomic<bool> host_bond_enabled{false};
    std::atomic<int> requested_backend{static_cast<int>(BleBackendKind::StandardWinRt)};
    mutable std::mutex diag_mutex;
    std::string backend_note;

#ifdef _WIN32
    Win::WinBleTransport ble;
    Win::WinUsbHciTransport hci;
    Win::WinUsbTransport usb;
    std::atomic<bool> using_hci{false};
    std::atomic<HWND> power_hwnd{nullptr};
    std::jthread power_thread;

    static LRESULT CALLBACK PowerWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self != nullptr && msg == WM_POWERBROADCAST) {
            if (wp == PBT_APMSUSPEND) {
                if (self->sleep_on_suspend.load(std::memory_order_acquire)) {
                    if (self->using_hci.load(std::memory_order_acquire)) {
                        self->hci.SleepAllControllers();
                    } else {
                        self->ble.SleepAllControllers();
                    }
                }
            } else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
                if (self->using_hci.load(std::memory_order_acquire)) {
                    self->hci.TriggerActiveScan(8000);
                } else {
                    self->ble.HandleSystemResume();
                }
            }
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void StartPowerMonitor() {
        power_thread = std::jthread([this](std::stop_token) {
            constexpr wchar_t kClassName[] = L"EglantineSw2PowerMon";
            WNDCLASSW wc{};
            wc.lpfnWndProc = &Impl::PowerWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = kClassName;
            RegisterClassW(&wc);
            HWND hwnd = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                        wc.hInstance, this);
            power_hwnd.store(hwnd, std::memory_order_release);
            if (!hwnd) {
                return;
            }
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            power_hwnd.store(nullptr, std::memory_order_release);
            DestroyWindow(hwnd);
        });
    }

    void StopPowerMonitor() {
        HWND hwnd = power_hwnd.load(std::memory_order_acquire);
        if (hwnd) {
            PostMessageW(hwnd, WM_QUIT, 0, 0);
        }
        if (power_thread.joinable()) {
            power_thread.join();
        }
    }

    void ApplyBleBackend() {
        const auto want = static_cast<BleBackendKind>(
            requested_backend.load(std::memory_order_acquire));
        if (want == BleBackendKind::WinUsbDirectHci) {
            if (!using_hci.load(std::memory_order_acquire)) {
                if (hci.Start()) {
                    ble.Stop();
                    using_hci.store(true, std::memory_order_release);
                    std::scoped_lock lk{diag_mutex};
                    backend_note = hci.GetStatusText();
                    return;
                }
                {
                    std::scoped_lock lk{diag_mutex};
                    backend_note = hci.GetStatusText();
                }
                ble.Start();
            }
            return;
        }
        if (using_hci.exchange(false, std::memory_order_acq_rel)) {
            hci.Stop();
        }
        {
            std::scoped_lock lk{diag_mutex};
            backend_note.clear();
        }
        ble.Start();
    }
#elif defined(__APPLE__)
    Mac::MacBleTransport ble;
    Posix::PosixUsbTransport usb;
#elif defined(__linux__)
    Linux::LinuxBleTransport ble;
    Posix::PosixUsbTransport usb;
#endif
};

Runtime::Runtime() : impl_(std::make_unique<Impl>()) {}
Runtime::~Runtime() {
    Stop();
}

void Runtime::Start(const std::string& storage_dir_utf8) {
    if (impl_->started) {
        return;
    }
    if (!storage_dir_utf8.empty()) {
        sw2_bridge_set_storage_dir(storage_dir_utf8.c_str());
    }
    impl_->started = true;
#ifdef _WIN32
    impl_->ApplyBleBackend();
    impl_->usb.Start();
    impl_->StartPowerMonitor();
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.Start();
    impl_->usb.Start();
#endif
}

void Runtime::Stop() {
    if (!impl_->started) {
        return;
    }
    impl_->started = false;
#ifdef _WIN32
    impl_->StopPowerMonitor();
    impl_->usb.Stop();
    impl_->hci.Stop();
    impl_->using_hci.store(false, std::memory_order_release);
    impl_->ble.Stop();
#elif defined(__APPLE__) || defined(__linux__)
    impl_->usb.Stop();
    impl_->ble.Stop();
#endif
}

void Runtime::TriggerActiveScan(uint32_t duration_ms) {
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.TriggerActiveScan(duration_ms);
    } else {
        impl_->ble.TriggerActiveScan(duration_ms);
    }
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.TriggerActiveScan(duration_ms);
#else
    (void)duration_ms;
#endif
}

void Runtime::StopScan() {
    sw2_stop_scan();
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.StopScan();
    } else {
        impl_->ble.StopScan();
    }
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.StopScan();
#endif
}

void Runtime::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.SetScanMode(mode);
    } else {
        impl_->ble.SetScanMode(mode);
    }
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.SetScanMode(mode);
#endif
}

bool Runtime::IsScanning() const {
    return sw2_is_scanning();
}

uint32_t Runtime::GetScanReason() const {
    return sw2_get_scan_reason();
}

uint32_t Runtime::GetScanRemainingMs(uint64_t now_us) const {
    return sw2_bridge_get_scan_remaining_ms(now_us);
}

bool Runtime::IsAdapterAvailable() const {
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        return true;
    }
    return impl_->ble.IsAdapterAvailable();
#else
    return true;
#endif
}

bool Runtime::HasStaleOsPairing() const {
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        return false;
    }
    return impl_->ble.HasStaleOsPairing();
#else
    return false;
#endif
}

void Runtime::WakeRumbleSlot(uint32_t slot_index) {
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.WakeRumbleSlot(slot_index);
    } else {
        impl_->ble.WakeRumbleSlot(slot_index);
    }
    impl_->usb.WakeRumbleSlot(slot_index);
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.WakeRumbleSlot(slot_index);
    impl_->usb.WakeRumbleSlot(slot_index);
#else
    (void)slot_index;
#endif
}

void Runtime::WakeAllRumble() {
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.WakeAllRumble();
    } else {
        impl_->ble.WakeAllRumble();
    }
    impl_->usb.WakeAllRumble();
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.WakeAllRumble();
    impl_->usb.WakeAllRumble();
#endif
}

void Runtime::SleepAllControllers() {
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.SleepAllControllers();
    } else {
        impl_->ble.SleepAllControllers();
    }
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.SleepAllControllers();
#endif
}

void Runtime::SleepSlot(uint32_t slot_index) {
    if (!impl_->started) {
        return;
    }
#ifdef _WIN32
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        impl_->hci.SleepSlot(slot_index);
    } else {
        impl_->ble.SleepSlot(slot_index);
    }
#elif defined(__APPLE__) || defined(__linux__)
    impl_->ble.SleepSlot(slot_index);
#else
    (void)slot_index;
#endif
}

void Runtime::SetBleBackend(BleBackendKind backend) {
    impl_->requested_backend.store(static_cast<int>(backend), std::memory_order_release);
#ifdef _WIN32
    if (impl_->started) {
        impl_->ApplyBleBackend();
    }
#endif
}

void Runtime::SetSleepOnSuspend(bool enabled) {
    impl_->sleep_on_suspend.store(enabled, std::memory_order_release);
}

void Runtime::SetHostBondEnabled(bool enabled) {
    impl_->host_bond_enabled.store(enabled, std::memory_order_release);
#if defined(__linux__)
    impl_->ble.SetHostBondEnabled(enabled);
#endif
}

std::string Runtime::GetDiagnosticsText() const {
#ifdef _WIN32
    std::string note;
    {
        std::scoped_lock lk{impl_->diag_mutex};
        note = impl_->backend_note;
    }
    if (impl_->using_hci.load(std::memory_order_acquire)) {
        return impl_->hci.GetStatusText();
    }
    if (!note.empty()) {
        return note + " | " + impl_->ble.GetDiagnosticsText();
    }
    return impl_->ble.GetDiagnosticsText();
#elif defined(__APPLE__) || defined(__linux__)
    return impl_->ble.GetDiagnosticsText();
#else
    return "Switch 2 native bridge standby.";
#endif
}

}
