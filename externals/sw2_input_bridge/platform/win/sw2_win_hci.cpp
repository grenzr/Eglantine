// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef _WIN32

#include "platform/win/sw2_win_hci.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <usbiodef.h>
#include <winusb.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Win {
namespace {

constexpr uint8_t kUsbClassWireless = 0xE0;
constexpr uint8_t kUsbSubClassRf = 0x01;
constexpr uint8_t kUsbProtoBt = 0x01;

constexpr uint16_t kHciOpReset = 0x0C03;
constexpr uint16_t kHciOpSetEventMask = 0x0C01;
constexpr uint16_t kHciOpWriteLeHostSupport = 0x0C6D;
constexpr uint16_t kHciOpLeSetEventMask = 0x2001;
constexpr uint16_t kHciOpLeSetScanParams = 0x200B;
constexpr uint16_t kHciOpLeSetScanEnable = 0x200C;
constexpr uint16_t kHciOpDisconnect = 0x0406;

constexpr uint8_t kHciEvtDisconnComplete = 0x05;
constexpr uint8_t kHciEvtLeMeta = 0x3E;
constexpr uint8_t kHciLeSubevtConnComplete = 0x01;
constexpr uint8_t kHciLeSubevtAdvReport = 0x02;
constexpr uint8_t kHciLeSubevtEnhancedConnComplete = 0x0A;

constexpr uint16_t kL2capCidAtt = 0x0004;
constexpr uint8_t kAttOpHandleValueNtf = 0x1B;
constexpr uint8_t kAttOpWriteCmd = 0x52;

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

struct OpenedDongle {
    HANDLE dev_handle{INVALID_HANDLE_VALUE};
    WINUSB_INTERFACE_HANDLE winusb{nullptr};
    UCHAR evt_pipe{0};
    UCHAR acl_in_pipe{0};
    UCHAR acl_out_pipe{0};
    uint16_t vid{0};
    uint16_t pid{0};
    std::string description;
};

void CloseDongle(OpenedDongle& d) noexcept {
    if (d.winusb != nullptr) {
        WinUsb_Free(d.winusb);
        d.winusb = nullptr;
    }
    if (d.dev_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(d.dev_handle);
        d.dev_handle = INVALID_HANDLE_VALUE;
    }
    d.evt_pipe = 0;
    d.acl_in_pipe = 0;
    d.acl_out_pipe = 0;
}

bool TryProbeCompatibleWinUsbDongle(OpenedDongle& out, std::string& status_out) {
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_USB_DEVICE, nullptr, nullptr,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) {
        status_out = "WinUSB HCI unavailable (USB enumeration failed) — using Standard WinRT BLE.";
        return false;
    }

    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    std::string last_incompat;

    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(devs, nullptr, &GUID_DEVINTERFACE_USB_DEVICE,
                                                    idx, &iface);
         ++idx) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &iface, nullptr, 0, &needed, nullptr);
        if (needed == 0) {
            continue;
        }
        std::vector<uint8_t> buf(needed, 0);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(devs, &iface, detail, needed, nullptr, nullptr)) {
            continue;
        }

        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            continue;
        }

        WINUSB_INTERFACE_HANDLE wu = nullptr;
        if (!WinUsb_Initialize(h, &wu) || wu == nullptr) {
            CloseHandle(h);
            continue;
        }

        USB_DEVICE_DESCRIPTOR dev_desc{};
        ULONG got = 0;
        if (!WinUsb_GetDescriptor(wu, USB_DEVICE_DESCRIPTOR_TYPE, 0, 0,
                                  reinterpret_cast<PUCHAR>(&dev_desc), sizeof(dev_desc), &got) ||
            got < sizeof(dev_desc)) {
            WinUsb_Free(wu);
            CloseHandle(h);
            continue;
        }

        USB_INTERFACE_DESCRIPTOR if_desc{};
        const bool ok_if = WinUsb_QueryInterfaceSettings(wu, 0, &if_desc) != FALSE;
        const bool is_bt =
            (dev_desc.bDeviceClass == kUsbClassWireless &&
             dev_desc.bDeviceSubClass == kUsbSubClassRf &&
             dev_desc.bDeviceProtocol == kUsbProtoBt) ||
            (ok_if && if_desc.bInterfaceClass == kUsbClassWireless &&
             if_desc.bInterfaceSubClass == kUsbSubClassRf &&
             if_desc.bInterfaceProtocol == kUsbProtoBt);

        if (!is_bt) {
            WinUsb_Free(wu);
            CloseHandle(h);
            continue;
        }

        char reason[192]{};
        if (!sw2_bridge_classify_winusb_dongle(dev_desc.idVendor, dev_desc.idProduct, reason,
                                               sizeof(reason))) {
            last_incompat = reason;
            WinUsb_Free(wu);
            CloseHandle(h);
            continue;
        }

        UCHAR evt_ep = 0;
        UCHAR in_ep = 0;
        UCHAR out_ep = 0;
        if (ok_if) {
            for (UCHAR p = 0; p < if_desc.bNumEndpoints; ++p) {
                WINUSB_PIPE_INFORMATION pipe{};
                if (!WinUsb_QueryPipe(wu, 0, p, &pipe)) {
                    continue;
                }
                const bool is_in = USB_ENDPOINT_DIRECTION_IN(pipe.PipeId) != 0;
                if (pipe.PipeType == UsbdPipeTypeInterrupt && is_in && evt_ep == 0) {
                    evt_ep = pipe.PipeId;
                } else if (pipe.PipeType == UsbdPipeTypeBulk && is_in && in_ep == 0) {
                    in_ep = pipe.PipeId;
                } else if (pipe.PipeType == UsbdPipeTypeBulk && !is_in && out_ep == 0) {
                    out_ep = pipe.PipeId;
                }
            }
        }

        if (evt_ep == 0 || in_ep == 0 || out_ep == 0) {
            WinUsb_Free(wu);
            CloseHandle(h);
            continue;
        }

        ULONG timeout_ms = 50;
        WinUsb_SetPipePolicy(wu, evt_ep, PIPE_TRANSFER_TIMEOUT, sizeof(timeout_ms), &timeout_ms);
        WinUsb_SetPipePolicy(wu, in_ep, PIPE_TRANSFER_TIMEOUT, sizeof(timeout_ms), &timeout_ms);
        WinUsb_SetPipePolicy(wu, out_ep, PIPE_TRANSFER_TIMEOUT, sizeof(timeout_ms), &timeout_ms);

        out.dev_handle = h;
        out.winusb = wu;
        out.evt_pipe = evt_ep;
        out.acl_in_pipe = in_ep;
        out.acl_out_pipe = out_ep;
        out.vid = dev_desc.idVendor;
        out.pid = dev_desc.idProduct;
        out.description = "CSR8510 WinUSB Direct HCI (133 Hz / 7.5 ms)";
        status_out = "WinUSB Direct HCI active on CSR8510 (0A12:0001) — 7.5 ms / 133 Hz.";
        SetupDiDestroyDeviceInfoList(devs);
        return true;
    }

    SetupDiDestroyDeviceInfoList(devs);
    if (!last_incompat.empty()) {
        status_out = last_incompat;
    } else {
        status_out =
            "No Zadig-bound CSR8510 USB dongle (0A12:0001) detected — using Standard WinRT BLE.";
    }
    return false;
}

bool SendHciCommand(WINUSB_INTERFACE_HANDLE wu, uint16_t opcode, const uint8_t* params,
                    uint8_t param_len) {
    if (!wu) {
        return false;
    }
    std::array<uint8_t, 260> pkt{};
    pkt[0] = static_cast<uint8_t>(opcode & 0xFFu);
    pkt[1] = static_cast<uint8_t>((opcode >> 8) & 0xFFu);
    pkt[2] = param_len;
    if (param_len > 0 && params != nullptr) {
        std::memcpy(pkt.data() + 3, params, param_len);
    }
    WINUSB_SETUP_PACKET setup{};
    setup.RequestType = 0x20;
    setup.Request = 0x00;
    setup.Value = 0x0000;
    setup.Index = 0x0000;
    setup.Length = static_cast<USHORT>(3u + param_len);
    ULONG sent = 0;
    return WinUsb_ControlTransfer(wu, setup, pkt.data(), setup.Length, &sent, nullptr) != FALSE;
}

bool SendHciRaw(WINUSB_INTERFACE_HANDLE wu, const uint8_t* raw, size_t len) {
    if (!wu || !raw || len < 3) {
        return false;
    }
    WINUSB_SETUP_PACKET setup{};
    setup.RequestType = 0x20;
    setup.Request = 0x00;
    setup.Value = 0x0000;
    setup.Index = 0x0000;
    setup.Length = static_cast<USHORT>(len);
    ULONG sent = 0;
    std::vector<uint8_t> copy(raw, raw + len);
    return WinUsb_ControlTransfer(wu, setup, copy.data(), setup.Length, &sent, nullptr) != FALSE;
}

bool SendAclAttWriteCmd(WINUSB_INTERFACE_HANDLE wu, UCHAR out_pipe, uint16_t conn_handle,
                        uint16_t att_handle, const uint8_t* payload, size_t len) {
    if (!wu || out_pipe == 0 || !payload || len == 0 || len > 240) {
        return false;
    }
    const uint16_t att_len = static_cast<uint16_t>(3u + len);
    const uint16_t acl_len = static_cast<uint16_t>(4u + att_len);
    std::array<uint8_t, 260> frame{};
    frame[0] = static_cast<uint8_t>(conn_handle & 0xFFu);
    frame[1] = static_cast<uint8_t>(((conn_handle >> 8) & 0x0Fu) | 0x20u);
    frame[2] = static_cast<uint8_t>(acl_len & 0xFFu);
    frame[3] = static_cast<uint8_t>((acl_len >> 8) & 0xFFu);
    frame[4] = static_cast<uint8_t>(att_len & 0xFFu);
    frame[5] = static_cast<uint8_t>((att_len >> 8) & 0xFFu);
    frame[6] = static_cast<uint8_t>(kL2capCidAtt & 0xFFu);
    frame[7] = static_cast<uint8_t>((kL2capCidAtt >> 8) & 0xFFu);
    frame[8] = kAttOpWriteCmd;
    frame[9] = static_cast<uint8_t>(att_handle & 0xFFu);
    frame[10] = static_cast<uint8_t>((att_handle >> 8) & 0xFFu);
    std::memcpy(frame.data() + 11, payload, len);
    ULONG written = 0;
    return WinUsb_WritePipe(wu, out_pipe, frame.data(), static_cast<ULONG>(4u + acl_len), &written,
                            nullptr) != FALSE;
}

}

struct WinUsbHciTransport::Impl {
    struct HciSession {
        uint16_t conn_handle{0};
        uint64_t peer_addr{0};
        int32_t slot_index{-1};
        uint16_t pid{0};
        uint32_t kind{SW2_KIND_UNKNOWN};
        uint16_t cmd_att_handle{0x0014};
        uint16_t rumble_att_handle{0x001A};
    };

    std::atomic<bool> running{false};
    mutable std::mutex status_mutex;
    std::string status_text{"Standby (Standard WinRT BLE selected)"};

    OpenedDongle dongle{};
    std::mutex hci_mutex;
    std::map<uint16_t, HciSession> sessions;
    std::atomic<bool> scan_enabled{false};
    std::jthread io_thread;
    std::jthread rumble_thread;

    void SetHciScanEnabled(bool enable) {
        if (scan_enabled.exchange(enable, std::memory_order_acq_rel) == enable) {
            return;
        }
        const std::array<uint8_t, 2> cmd{enable ? 0x01u : 0x00u, 0x00u};
        SendHciCommand(dongle.winusb, kHciOpLeSetScanEnable, cmd.data(), 2);
        sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] WinUSB HCI scanner %s",
                     enable ? "started" : "stopped (radio free)");
    }

    bool InitController() {
        if (!SendHciCommand(dongle.winusb, kHciOpReset, nullptr, 0)) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const std::array<uint8_t, 8> evt_mask{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x3F};
        SendHciCommand(dongle.winusb, kHciOpSetEventMask, evt_mask.data(), 8);
        const std::array<uint8_t, 2> le_host{0x01, 0x00};
        SendHciCommand(dongle.winusb, kHciOpWriteLeHostSupport, le_host.data(), 2);
        const std::array<uint8_t, 8> le_mask{0xFF, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        SendHciCommand(dongle.winusb, kHciOpLeSetEventMask, le_mask.data(), 8);
        const std::array<uint8_t, 7> scan_params{0x00, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00};
        SendHciCommand(dongle.winusb, kHciOpLeSetScanParams, scan_params.data(), 7);
        sw2_bridge_notify_scan_startup(SteadyNowUs());
        scan_enabled.store(false, std::memory_order_release);
        if (sw2_bridge_poll_scan_wanted(SteadyNowUs())) {
            SetHciScanEnabled(true);
        }
        return true;
    }

    void IoLoop(std::stop_token st) {
        std::array<uint8_t, 512> evt_buf{};
        std::array<uint8_t, 512> acl_buf{};

        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            const bool want_scan = sw2_bridge_poll_scan_wanted(SteadyNowUs());
            if (want_scan != scan_enabled.load(std::memory_order_acquire)) {
                SetHciScanEnabled(want_scan);
            }
            ULONG got = 0;
            if (WinUsb_ReadPipe(dongle.winusb, dongle.evt_pipe, evt_buf.data(),
                                static_cast<ULONG>(evt_buf.size()), &got, nullptr) &&
                got >= 3) {
                const uint8_t evt_code = evt_buf[0];
                if (evt_code == kHciEvtDisconnComplete && got >= 6) {
                    const uint16_t handle =
                        static_cast<uint16_t>(evt_buf[3]) | (static_cast<uint16_t>(evt_buf[4]) << 8);
                    std::scoped_lock lk{hci_mutex};
                    const auto it = sessions.find(handle);
                    if (it != sessions.end()) {
                        if (it->second.slot_index >= 0) {
                            sw2_bridge_unregister_device(
                                static_cast<uint32_t>(it->second.slot_index));
                        }
                        sessions.erase(it);
                    }
                } else if (evt_code == kHciEvtLeMeta && got >= 4) {
                    const uint8_t subevt = evt_buf[2];
                    if (subevt == kHciLeSubevtAdvReport && got >= 14) {
                        const uint8_t addr_type = evt_buf[5];
                        uint64_t addr = 0;
                        for (int b = 0; b < 6; ++b) {
                            addr |= static_cast<uint64_t>(evt_buf[6 + b]) << (b * 8);
                        }
                        const uint8_t ad_len = evt_buf[12];
                        if (13u + ad_len <= got) {
                            size_t pos = 13;
                            while (pos + 2 < 13u + ad_len) {
                                const uint8_t flen = evt_buf[pos];
                                if (flen == 0 || pos + 1u + flen > 13u + ad_len) {
                                    break;
                                }
                                if (evt_buf[pos + 1] == 0xFFu && flen >= 9) {
                                    const uint16_t cid =
                                        static_cast<uint16_t>(evt_buf[pos + 2]) |
                                        (static_cast<uint16_t>(evt_buf[pos + 3]) << 8);
                                    if (cid == SW2_NINTENDO_BLE_COMPANY_ID) {
                                        std::array<uint8_t, 32> cmd{};
                                        const size_t n = sw2_bridge_build_le_create_conn_133hz(
                                            addr, addr_type != 0, cmd.data(), cmd.size());
                                        if (n > 0) {
                                            SendHciRaw(dongle.winusb, cmd.data(), n);
                                        }
                                        break;
                                    }
                                }
                                pos += 1u + flen;
                            }
                        }
                    } else if ((subevt == kHciLeSubevtConnComplete ||
                                subevt == kHciLeSubevtEnhancedConnComplete) &&
                               got >= 15 && evt_buf[3] == 0x00) {
                        const uint16_t handle =
                            (static_cast<uint16_t>(evt_buf[4]) |
                             (static_cast<uint16_t>(evt_buf[5]) << 8)) &
                            0x0FFFu;
                        uint64_t peer = 0;
                        for (int b = 0; b < 6; ++b) {
                            peer |= static_cast<uint64_t>(evt_buf[8 + b]) << (b * 8);
                        }
                        Sw2ControllerRegistration reg{};
                        reg.device_key = peer;
                        reg.vendor_id = SW2_NINTENDO_VID;
                        reg.product_id = SW2_PID_PRO_CONTROLLER2;
                        reg.kind = SW2_KIND_PRO_CONTROLLER2;
                        reg.transport = SW2_TRANSPORT_BLE_WINUSB_HCI;
                        reg.ci_ms = 7.5f;
                        reg.conn_latency = 0;
                        reg.has_rumble_handle = 1;
                        std::snprintf(reg.name, sizeof(reg.name), "Switch 2 (WinUSB 133Hz)");
                        const int32_t slot = sw2_bridge_register_device(&reg);
                        if (slot >= 0) {
                            std::scoped_lock lk{hci_mutex};
                            sessions[handle] = HciSession{
                                .conn_handle = handle,
                                .peer_addr = peer,
                                .slot_index = slot,
                                .pid = reg.product_id,
                                .kind = reg.kind,
                            };
                        }
                    }
                }
            }

            ULONG acl_got = 0;
            if (WinUsb_ReadPipe(dongle.winusb, dongle.acl_in_pipe, acl_buf.data(),
                                static_cast<ULONG>(acl_buf.size()), &acl_got, nullptr) &&
                acl_got >= 12) {
                const uint16_t handle =
                    (static_cast<uint16_t>(acl_buf[0]) | (static_cast<uint16_t>(acl_buf[1]) << 8)) &
                    0x0FFFu;
                const uint16_t cid =
                    static_cast<uint16_t>(acl_buf[6]) | (static_cast<uint16_t>(acl_buf[7]) << 8);
                if (cid == kL2capCidAtt && acl_buf[8] == kAttOpHandleValueNtf) {
                    int32_t slot = -1;
                    {
                        std::scoped_lock lk{hci_mutex};
                        const auto it = sessions.find(handle);
                        if (it != sessions.end()) {
                            slot = it->second.slot_index;
                        }
                    }
                    if (slot >= 0 && acl_got > 11) {
                        sw2_bridge_ingest_report(static_cast<uint32_t>(slot), 0x05u,
                                                 acl_buf.data() + 11, acl_got - 11, SteadyNowUs());
                    }
                }
            }
        }
    }

    void RumbleLoop(std::stop_token st) {
        std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            const uint64_t now_us = SteadyNowUs();
            std::vector<HciSession> snap;
            {
                std::scoped_lock lk{hci_mutex};
                for (const auto& [h, s] : sessions) {
                    if (s.slot_index >= 0) {
                        snap.push_back(s);
                    }
                }
            }
            for (const auto& s : snap) {
                bool prio = false;
                if (!sw2_bridge_has_rumble_work(static_cast<uint32_t>(s.slot_index), &prio)) {
                    continue;
                }
                bool active = false;
                bool neutral = false;
                const size_t len = sw2_bridge_build_rumble_packet(
                    static_cast<uint32_t>(s.slot_index), now_us, pkt.data(), pkt.size(), &active,
                    &neutral);
                if (len > 0) {
                    const uint64_t t0 = SteadyNowUs();
                    const bool ok = SendAclAttWriteCmd(dongle.winusb, dongle.acl_out_pipe,
                                                       s.conn_handle, s.rumble_att_handle,
                                                       pkt.data(), len);
                    sw2_bridge_record_rumble_tx(static_cast<uint32_t>(s.slot_index), ok,
                                                SteadyNowUs() - t0, pkt.data(), len, neutral);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }

    void SendSleepToHandle(const HciSession& s) {
        if (s.slot_index >= 0) {
            sw2_bridge_mark_intentional_sleep(static_cast<uint32_t>(s.slot_index));
        }
        std::array<uint8_t, 16> sleep_cmd{};
        const size_t slen = sw2_bridge_build_sleep_command(sleep_cmd.data(), sleep_cmd.size());
        if (slen > 0) {
            SendAclAttWriteCmd(dongle.winusb, dongle.acl_out_pipe, s.conn_handle, s.cmd_att_handle,
                               sleep_cmd.data(), slen);
        }
        std::array<uint8_t, 20> pwr_off{};
        pwr_off[0] = 0x06u;
        pwr_off[1] = 0x91u;
        pwr_off[2] = 0x01u;
        pwr_off[3] = 0x02u;
        pwr_off[5] = 12u;
        SendAclAttWriteCmd(dongle.winusb, dongle.acl_out_pipe, s.conn_handle, s.cmd_att_handle,
                           pwr_off.data(), pwr_off.size());
        std::array<uint8_t, 3> disc{
            static_cast<uint8_t>(s.conn_handle & 0xFFu),
            static_cast<uint8_t>((s.conn_handle >> 8) & 0xFFu),
            0x13u,
        };
        SendHciCommand(dongle.winusb, kHciOpDisconnect, disc.data(), 3);
    }
};

WinUsbHciTransport::WinUsbHciTransport() : impl_(std::make_unique<Impl>()) {}
WinUsbHciTransport::~WinUsbHciTransport() {
    Stop();
}

bool WinUsbHciTransport::Start() {
    if (impl_->running.load(std::memory_order_acquire)) {
        return true;
    }
    std::string status;
    if (!TryProbeCompatibleWinUsbDongle(impl_->dongle, status)) {
        std::scoped_lock lk{impl_->status_mutex};
        impl_->status_text = status;
        return false;
    }
    if (!impl_->InitController()) {
        CloseDongle(impl_->dongle);
        std::scoped_lock lk{impl_->status_mutex};
        impl_->status_text = "WinUSB HCI controller reset failed — using Standard WinRT BLE.";
        return false;
    }
    {
        std::scoped_lock lk{impl_->status_mutex};
        impl_->status_text = status;
    }
    impl_->running.store(true, std::memory_order_release);
    impl_->io_thread = std::jthread([this](std::stop_token st) { impl_->IoLoop(st); });
    impl_->rumble_thread = std::jthread([this](std::stop_token st) { impl_->RumbleLoop(st); });
    return true;
}

void WinUsbHciTransport::Stop() {
    if (!impl_->running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (impl_->rumble_thread.joinable()) {
        impl_->rumble_thread.request_stop();
        impl_->rumble_thread.join();
    }
    if (impl_->io_thread.joinable()) {
        impl_->io_thread.request_stop();
        impl_->io_thread.join();
    }
    {
        std::scoped_lock lk{impl_->hci_mutex};
        for (const auto& [h, s] : impl_->sessions) {
            if (s.slot_index >= 0) {
                sw2_bridge_unregister_device(static_cast<uint32_t>(s.slot_index));
            }
        }
        impl_->sessions.clear();
    }
    CloseDongle(impl_->dongle);
}

void WinUsbHciTransport::TriggerActiveScan(uint32_t duration_ms) {
    sw2_start_scan(duration_ms > 0 ? duration_ms : 30000u, SteadyNowUs());
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->SetHciScanEnabled(true);
}

void WinUsbHciTransport::StopScan() {
    sw2_stop_scan();
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->SetHciScanEnabled(false);
}

void WinUsbHciTransport::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    impl_->SetHciScanEnabled(sw2_bridge_poll_scan_wanted(SteadyNowUs()));
}

void WinUsbHciTransport::WakeRumbleSlot(uint32_t) {}
void WinUsbHciTransport::WakeAllRumble() {}

void WinUsbHciTransport::SleepAllControllers() {
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    std::scoped_lock lk{impl_->hci_mutex};
    for (const auto& [h, s] : impl_->sessions) {
        impl_->SendSleepToHandle(s);
    }
}

void WinUsbHciTransport::SleepSlot(uint32_t slot_index) {
    if (!impl_->running.load(std::memory_order_acquire)) {
        return;
    }
    std::scoped_lock lk{impl_->hci_mutex};
    for (const auto& [h, s] : impl_->sessions) {
        if (s.slot_index == static_cast<int32_t>(slot_index)) {
            impl_->SendSleepToHandle(s);
            break;
        }
    }
}

bool WinUsbHciTransport::IsRunning() const {
    return impl_->running.load(std::memory_order_acquire);
}

std::string WinUsbHciTransport::GetStatusText() const {
    std::scoped_lock lk{impl_->status_mutex};
    return impl_->status_text;
}

}

#endif
