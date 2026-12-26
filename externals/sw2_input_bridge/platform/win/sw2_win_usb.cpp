// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef _WIN32

#include "sw2_win_usb.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

#ifdef SW2_ENABLE_LIBUSB
#include <libusb.h>
#endif

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Win {
namespace {

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint64_t HashDevicePathKey(uint16_t pid, const std::string& serial_or_path) noexcept {

    uint64_t h = 0x5553420000000000ULL | (static_cast<uint64_t>(pid) << 32);
    uint32_t fnv = 2166136261u;
    for (unsigned char c : serial_or_path) {
        fnv ^= c;
        fnv *= 16777619u;
    }
    return h | static_cast<uint64_t>(fnv);
}


uint32_t HidHideCtl(uint32_t function_code) noexcept {
    return (32769u << 16) | (0x0001u << 14) | (function_code << 2);
}

std::vector<std::wstring> HidHideGetMultiSz(HANDLE hh, DWORD ioctl_code) {
    DWORD needed = 0;
    DeviceIoControl(hh, ioctl_code, nullptr, 0, nullptr, 0, &needed, nullptr);
    if (needed == 0) {
        return {};
    }
    std::vector<wchar_t> buf(needed / sizeof(wchar_t) + 2, L'\0');
    DWORD returned = 0;
    if (!DeviceIoControl(hh, ioctl_code, nullptr, 0, buf.data(), needed, &returned, nullptr)) {
        return {};
    }
    std::vector<std::wstring> out;
    const wchar_t* p = buf.data();
    while (*p != L'\0') {
        out.emplace_back(p);
        p += wcslen(p) + 1;
    }
    return out;
}

bool HidHideSetMultiSz(HANDLE hh, DWORD ioctl_code, const std::vector<std::wstring>& entries) {
    std::vector<wchar_t> payload;
    for (const auto& entry : entries) {
        payload.insert(payload.end(), entry.begin(), entry.end());
        payload.push_back(L'\0');
    }
    payload.push_back(L'\0');
    DWORD returned = 0;
    return DeviceIoControl(hh, ioctl_code, payload.data(),
                           static_cast<DWORD>(payload.size() * sizeof(wchar_t)), nullptr, 0,
                           &returned, nullptr) != 0;
}

void EnsureHidHideVisibility() {
    wchar_t exe_path[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (len < 3 || exe_path[1] != L':') {
        return;
    }
    const wchar_t drive[3]{exe_path[0], L':', L'\0'};
    wchar_t dos_prefix[1024]{};
    if (QueryDosDeviceW(drive, dos_prefix, 1024) == 0) {
        return;
    }
    const std::wstring self_dos = std::wstring(dos_prefix) + (exe_path + 2);
    HANDLE hh = CreateFileW(L"\\\\.\\HidHide", GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (hh == INVALID_HANDLE_VALUE) {
        return;
    }
    BYTE inverse = 0;
    DWORD returned = 0;
    DeviceIoControl(hh, HidHideCtl(2054), nullptr, 0, &inverse, 1, &returned, nullptr);
    auto current = HidHideGetMultiSz(hh, HidHideCtl(2048));
    if (inverse != 0) {
        std::vector<std::wstring> filtered;
        for (const auto& entry : current) {
            if (_wcsicmp(entry.c_str(), self_dos.c_str()) != 0) {
                filtered.push_back(entry);
            }
        }
        if (filtered.size() != current.size()) {
            HidHideSetMultiSz(hh, HidHideCtl(2049), filtered);
        }
    } else {
        bool found = false;
        for (const auto& entry : current) {
            if (_wcsicmp(entry.c_str(), self_dos.c_str()) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            current.push_back(self_dos);
            HidHideSetMultiSz(hh, HidHideCtl(2049), current);
        }
    }
    CloseHandle(hh);
}




std::vector<std::vector<uint8_t>> BuildUsbStartupCommands() {
    return {
        {0x03, 0x91, 0x00, 0x0D, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
         0xFF},
        {0x09, 0x91, 0x00, 0x07, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
         0x00},
        {0x0C, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00},
        {0x03, 0x91, 0x00, 0x0C, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00},
        {0x0A, 0x91, 0x00, 0x08, 0x00, 0x14, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
         0xFF, 0xFF, 0x35, 0x00, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x0C, 0x91, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00},
        {0x08, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00},
        {0x03, 0x91, 0x00, 0x0A, 0x00, 0x04, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00},
    };
}

void TryLibusbInitSwitch2Usb(uint16_t pid) {
#ifdef SW2_ENABLE_LIBUSB
    libusb_context* ctx = nullptr;
    if (libusb_init(&ctx) != 0 || !ctx) {
        return;
    }
    libusb_device_handle* handle = libusb_open_device_with_vid_pid(ctx, SW2_NINTENDO_VID, pid);
    if (handle) {
        if (libusb_claim_interface(handle, 1) == 0) {
            const auto cmds = BuildUsbStartupCommands();
            std::array<uint8_t, 64> rx{};
            for (const auto& cmd : cmds) {
                int transferred = 0;
                libusb_bulk_transfer(handle, 0x02, const_cast<unsigned char*>(cmd.data()),
                                     static_cast<int>(cmd.size()), &transferred, 150);
                int rx_len = 0;
                libusb_bulk_transfer(handle, 0x82, rx.data(), static_cast<int>(rx.size()), &rx_len,
                                     30);
            }
            libusb_release_interface(handle, 1);
        }
        libusb_close(handle);
    }
    libusb_exit(ctx);
#else
    (void)pid;
#endif
}

struct UsbHidDeviceInfo {
    std::wstring path_w;
    std::string path_utf8;
    std::string serial;
    uint16_t vid{0};
    uint16_t pid{0};
    uint16_t input_report_len{64};
    uint16_t output_report_len{64};
};

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) {
        return {};
    }
    const int needed =
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr,
                            nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

std::vector<UsbHidDeviceInfo> EnumerateSwitch2UsbHid() {
    std::vector<UsbHidDeviceInfo> result;
    GUID hid_guid{};
    HidD_GetHidGuid(&hid_guid);
    HDEVINFO info_set =
        SetupDiGetClassDevsW(&hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info_set == INVALID_HANDLE_VALUE) {
        return result;
    }

    SP_DEVICE_INTERFACE_DATA if_data{};
    if_data.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);
    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(info_set, nullptr, &hid_guid, idx, &if_data);
         ++idx) {
        DWORD req_size = 0;
        SetupDiGetDeviceInterfaceDetailW(info_set, &if_data, nullptr, 0, &req_size, nullptr);
        if (req_size == 0) {
            continue;
        }
        std::vector<uint8_t> detail_buf(req_size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail_buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(info_set, &if_data, detail, req_size, nullptr,
                                              nullptr)) {
            continue;
        }

        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            h = CreateFileW(detail->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        }
        if (h == INVALID_HANDLE_VALUE) {
            continue;
        }

        HIDD_ATTRIBUTES attrs{};
        attrs.Size = sizeof(HIDD_ATTRIBUTES);
        if (HidD_GetAttributes(h, &attrs) && attrs.VendorID == SW2_NINTENDO_VID &&
            (attrs.ProductID == SW2_PID_PRO_CONTROLLER2 ||
             attrs.ProductID == SW2_PID_NSO_GAMECUBE)) {
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            uint16_t in_len = 64;
            uint16_t out_len = 64;
            bool is_gamepad_col = true;
            if (HidD_GetPreparsedData(h, &preparsed) && preparsed) {
                HIDP_CAPS caps{};
                if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
                    in_len = (std::max)(static_cast<uint16_t>(caps.InputReportByteLength),
                                        static_cast<uint16_t>(64));
                    out_len = (std::max)(static_cast<uint16_t>(caps.OutputReportByteLength),
                                         static_cast<uint16_t>(64));
                    is_gamepad_col = (caps.UsagePage == 0x01 && (caps.Usage == 0x05 || caps.Usage == 0x04)) ||
                                     caps.InputReportByteLength >= 64;
                }
                HidD_FreePreparsedData(preparsed);
            }
            if (is_gamepad_col) {
                UsbHidDeviceInfo d{};
                d.path_w = detail->DevicePath;
                d.path_utf8 = WideToUtf8(d.path_w);
                d.vid = attrs.VendorID;
                d.pid = attrs.ProductID;
                d.input_report_len = in_len;
                d.output_report_len = out_len;
                wchar_t ser_w[128]{};
                if (HidD_GetSerialNumberString(h, ser_w, sizeof(ser_w))) {
                    d.serial = WideToUtf8(ser_w);
                }
                result.push_back(std::move(d));
            }
        }
        CloseHandle(h);
    }

    SetupDiDestroyDeviceInfoList(info_set);
    return result;
}

std::array<std::atomic<HANDLE>, SW2_MAX_SLOTS> g_usb_slot_wake_events{};

struct UsbDeviceWorker {
    UsbHidDeviceInfo info;
    int32_t slot_index{-1};
    std::atomic<bool> active{true};
    HANDLE rumble_wake_event{nullptr};
    std::jthread reader_thread;
    std::jthread rumble_thread;
};

}

struct WinUsbTransport::Impl {
    std::atomic<bool> running{false};
    std::mutex workers_mutex;
    std::unordered_map<std::string, std::shared_ptr<UsbDeviceWorker>> workers;
    std::jthread scan_thread;

    void StartDeviceWorker(UsbHidDeviceInfo info) {
        auto worker = std::make_shared<UsbDeviceWorker>();
        worker->info = std::move(info);
        const std::string key = worker->info.path_utf8;

        worker->reader_thread = std::jthread([this, worker](std::stop_token st) {
            TryLibusbInitSwitch2Usb(worker->info.pid);

            HANDLE h = CreateFileW(worker->info.path_w.c_str(), GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OVERLAPPED, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                h = CreateFileW(worker->info.path_w.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OVERLAPPED, nullptr);
            }
            if (h == INVALID_HANDLE_VALUE) {
                worker->active.store(false, std::memory_order_release);
                return;
            }
            HidD_SetNumInputBuffers(h, 64);

            Sw2ControllerRegistration reg{};
            reg.device_key = HashDevicePathKey(
                worker->info.pid,
                worker->info.serial.empty() ? worker->info.path_utf8 : worker->info.serial);
            reg.vendor_id = worker->info.vid;
            reg.product_id = worker->info.pid;
            reg.kind = (worker->info.pid == SW2_PID_NSO_GAMECUBE) ? SW2_KIND_NSO_GAMECUBE
                                                                  : SW2_KIND_PRO_CONTROLLER2;
            reg.transport = SW2_TRANSPORT_USB;
            reg.ci_ms = 2.0f;
            reg.conn_latency = 0;
            reg.has_rumble_handle = 1;
            std::snprintf(reg.serial, sizeof(reg.serial), "%s", worker->info.serial.c_str());
            std::snprintf(reg.name, sizeof(reg.name), "%s",
                          worker->info.pid == SW2_PID_NSO_GAMECUBE ? "NSO GameCube Controller (USB)"
                                                                   : "Switch 2 Pro Controller (USB)");

            worker->slot_index = sw2_bridge_register_device(&reg);
            if (worker->slot_index < 0) {
                CloseHandle(h);
                worker->active.store(false, std::memory_order_release);
                return;
            }
            const uint32_t sidx = static_cast<uint32_t>(worker->slot_index);
            sw2_bridge_set_rumble_uuid(sidx, "USB-HID-0x02");


            if (worker->info.pid == SW2_PID_PRO_CONTROLLER2) {
                worker->rumble_wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                if (sidx < SW2_MAX_SLOTS && worker->rumble_wake_event) {
                    g_usb_slot_wake_events[sidx].store(worker->rumble_wake_event,
                                                       std::memory_order_release);
                }
                worker->rumble_thread = std::jthread([this, worker, h, sidx](std::stop_token rst) {
                    HANDLE write_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    HANDLE hr_timer = CreateWaitableTimerExW(
                        nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
                    if (!hr_timer) {
                        hr_timer = CreateWaitableTimerW(nullptr, TRUE, nullptr);
                    }
                    std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
                    const size_t write_len = (std::max)(
                        static_cast<size_t>(worker->info.output_report_len), pkt.size());
                    std::vector<uint8_t> padded(write_len, 0);
                    while (!rst.stop_requested() && running.load(std::memory_order_acquire) &&
                           worker->active.load(std::memory_order_acquire)) {
                        const uint64_t now_us = SteadyNowUs();
                        bool is_active = false;
                        bool is_neutral = false;
                        const size_t pkt_len = sw2_bridge_build_rumble_packet(
                            sidx, now_us, pkt.data(), pkt.size(), &is_active, &is_neutral);
                        if (pkt_len == 0) {
                            if (worker->rumble_wake_event) {
                                WaitForSingleObject(worker->rumble_wake_event, 50);
                            } else if (hr_timer) {
                                LARGE_INTEGER due{};
                                due.QuadPart = -50'000LL;
                                SetWaitableTimer(hr_timer, &due, 0, nullptr, nullptr, FALSE);
                                WaitForSingleObject(hr_timer, INFINITE);
                            }
                            continue;
                        }
                        std::fill(padded.begin(), padded.end(), static_cast<uint8_t>(0));
                        std::copy_n(pkt.data(), pkt_len, padded.begin());
                        OVERLAPPED wov{};
                        wov.hEvent = write_ev;
                        ResetEvent(write_ev);
                        DWORD written = 0;
                        const uint64_t t0 = SteadyNowUs();
                        BOOL wok = WriteFile(h, padded.data(), static_cast<DWORD>(padded.size()),
                                             &written, &wov);
                        if (!wok) {
                            if (GetLastError() == ERROR_IO_PENDING) {
                                const DWORD wr = WaitForSingleObject(write_ev, 15);
                                if (wr == WAIT_OBJECT_0) {
                                    wok = GetOverlappedResult(h, &wov, &written, FALSE);
                                } else {
                                    CancelIoEx(h, &wov);
                                    wok = FALSE;
                                }
                            }
                        }
                        const uint64_t write_us = SteadyNowUs() - t0;
                        sw2_bridge_record_rumble_tx(sidx, wok != FALSE, write_us, pkt.data(),
                                                    pkt_len, is_neutral);

                        if (hr_timer) {
                            LARGE_INTEGER due{};
                            due.QuadPart = -50'000LL;
                            SetWaitableTimer(hr_timer, &due, 0, nullptr, nullptr, FALSE);
                            WaitForSingleObject(hr_timer, INFINITE);
                        }
                    }
                    if (hr_timer) {
                        CloseHandle(hr_timer);
                    }
                    if (write_ev) {
                        CloseHandle(write_ev);
                    }
                });
            }

            HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            std::vector<uint8_t> buf((std::max)(static_cast<size_t>(worker->info.input_report_len),
                                                static_cast<size_t>(64)),
                                     0);

            while (!st.stop_requested() && running.load(std::memory_order_acquire) &&
                   worker->active.load(std::memory_order_acquire)) {
                OVERLAPPED ov{};
                ov.hEvent = ev;
                ResetEvent(ev);
                DWORD bytes_read = 0;
                BOOL ok = ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &bytes_read, &ov);
                if (!ok) {
                    const DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) {
                        const DWORD w = WaitForSingleObject(ev, 50);
                        if (w == WAIT_TIMEOUT) {
                            CancelIo(h);
                            continue;
                        }
                        if (w != WAIT_OBJECT_0 || !GetOverlappedResult(h, &ov, &bytes_read, FALSE)) {
                            const DWORD gerr = GetLastError();
                            if (gerr == ERROR_DEVICE_NOT_CONNECTED || gerr == ERROR_GEN_FAILURE) {
                                break;
                            }
                            continue;
                        }
                    } else {
                        break;
                    }
                }
                if (bytes_read >= 12) {
                    const uint8_t report_id = buf[0];
                    if (report_id == 0x05u || report_id == 0x09u || report_id == 0x0Au) {
                        sw2_bridge_ingest_report(static_cast<uint32_t>(worker->slot_index),
                                                 report_id, buf.data() + 1,
                                                 static_cast<size_t>(bytes_read - 1), SteadyNowUs());
                    }
                }
            }

            worker->active.store(false, std::memory_order_release);
            if (worker->slot_index >= 0 &&
                static_cast<uint32_t>(worker->slot_index) < SW2_MAX_SLOTS) {
                g_usb_slot_wake_events[static_cast<uint32_t>(worker->slot_index)].store(
                    nullptr, std::memory_order_release);
            }
            if (worker->rumble_wake_event) {
                SetEvent(worker->rumble_wake_event);
            }
            if (worker->rumble_thread.joinable()) {
                worker->rumble_thread.request_stop();
                worker->rumble_thread.join();
            }
            if (worker->rumble_wake_event) {
                CloseHandle(worker->rumble_wake_event);
                worker->rumble_wake_event = nullptr;
            }
            CloseHandle(ev);
            CloseHandle(h);
            if (worker->slot_index >= 0) {
                sw2_bridge_unregister_device(static_cast<uint32_t>(worker->slot_index));
                worker->slot_index = -1;
            }
        });

        std::scoped_lock lk{workers_mutex};
        workers.insert_or_assign(key, std::move(worker));
    }

    void ScanLoop(std::stop_token st) {
        EnsureHidHideVisibility();
        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            const auto found = EnumerateSwitch2UsbHid();
            {
                std::scoped_lock lk{workers_mutex};
                for (auto it = workers.begin(); it != workers.end();) {
                    if (!it->second->active.load(std::memory_order_acquire)) {
                        it = workers.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            for (const auto& d : found) {
                bool exists = false;
                {
                    std::scoped_lock lk{workers_mutex};
                    exists = workers.contains(d.path_utf8);
                }
                if (!exists) {
                    StartDeviceWorker(d);
                }
            }
            for (int i = 0; i < 15 && !st.stop_requested() && running.load(std::memory_order_acquire);
                 ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }

        std::unordered_map<std::string, std::shared_ptr<UsbDeviceWorker>> to_stop;
        {
            std::scoped_lock lk{workers_mutex};
            to_stop.swap(workers);
        }
        for (auto& [_, w] : to_stop) {
            w->active.store(false, std::memory_order_release);
            if (w->reader_thread.joinable()) {
                w->reader_thread.request_stop();
                w->reader_thread.join();
            }
        }
    }
};

WinUsbTransport::WinUsbTransport() : impl_(std::make_unique<Impl>()) {}
WinUsbTransport::~WinUsbTransport() {
    Stop();
}

void WinUsbTransport::Start() {
    if (impl_->running.exchange(true)) {
        return;
    }
    impl_->scan_thread = std::jthread([this](std::stop_token st) { impl_->ScanLoop(st); });
}

void WinUsbTransport::Stop() {
    if (!impl_->running.exchange(false)) {
        return;
    }
    if (impl_->scan_thread.joinable()) {
        impl_->scan_thread.request_stop();
        impl_->scan_thread.join();
    }
}

void WinUsbTransport::WakeRumbleSlot(uint32_t slot_index) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    HANDLE ev = g_usb_slot_wake_events[slot_index].load(std::memory_order_acquire);
    if (ev) {
        SetEvent(ev);
    }
}

void WinUsbTransport::WakeAllRumble() {
    for (uint32_t i = 0; i < SW2_MAX_SLOTS; ++i) {
        HANDLE ev = g_usb_slot_wake_events[i].load(std::memory_order_acquire);
        if (ev) {
            SetEvent(ev);
        }
    }
}

}

#endif
