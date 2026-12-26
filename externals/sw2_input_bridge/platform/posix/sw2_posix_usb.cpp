// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#if defined(__APPLE__) || defined(__linux__)

#include "platform/posix/sw2_posix_usb.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef SW2_ENABLE_LIBUSB
#include <libusb.h>
#endif

#include "sw2_input_bridge.h"

namespace Sw2Bridge::Posix {
namespace {

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

#ifdef SW2_ENABLE_LIBUSB
bool IsSupportedUsbPid(uint16_t pid) noexcept {
    return pid == SW2_PID_PRO_CONTROLLER2 || pid == SW2_PID_NSO_GAMECUBE ||
           pid == SW2_PID_JOYCON2_LEFT || pid == SW2_PID_JOYCON2_RIGHT;
}

uint32_t KindForPid(uint16_t pid) noexcept {
    switch (pid) {
    case SW2_PID_JOYCON2_LEFT:
        return SW2_KIND_JOYCON2_LEFT;
    case SW2_PID_JOYCON2_RIGHT:
        return SW2_KIND_JOYCON2_RIGHT;
    case SW2_PID_NSO_GAMECUBE:
        return SW2_KIND_NSO_GAMECUBE;
    default:
        return SW2_KIND_PRO_CONTROLLER2;
    }
}

const char* NameForPid(uint16_t pid) noexcept {
    switch (pid) {
    case SW2_PID_JOYCON2_LEFT:
        return "Joy-Con 2 (L)";
    case SW2_PID_JOYCON2_RIGHT:
        return "Joy-Con 2 (R)";
    case SW2_PID_NSO_GAMECUBE:
        return "NSO GameCube Controller";
    default:
        return "Switch 2 Pro Controller";
    }
}

void SendInitSequence(libusb_device_handle* handle, uint8_t bulk_out_ep, uint8_t bulk_in_ep) {
    static constexpr std::array<uint8_t, 16> kCmd0{0x03, 0x91, 0x00, 0x0D, 0x00, 0x08, 0x00, 0x00,
                                                   0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static constexpr std::array<uint8_t, 16> kCmd1{0x09, 0x91, 0x00, 0x07, 0x00, 0x08, 0x00, 0x00,
                                                   0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 12> kCmd2{0x0C, 0x91, 0x00, 0x02, 0x00, 0x04,
                                                   0x00, 0x00, 0x27, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 12> kCmd3{0x03, 0x91, 0x00, 0x0C, 0x00, 0x04,
                                                   0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 28> kCmd4{
        0x0A, 0x91, 0x00, 0x08, 0x00, 0x14, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0xFF, 0xFF, 0xFF, 0x35, 0x00, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 12> kCmd5{0x0C, 0x91, 0x00, 0x04, 0x00, 0x04,
                                                   0x00, 0x00, 0x27, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 12> kCmdGrip{0x08, 0x91, 0x00, 0x02, 0x00, 0x04,
                                                      0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
    static constexpr std::array<uint8_t, 12> kCmd6{0x03, 0x91, 0x00, 0x0A, 0x00, 0x04,
                                                   0x00, 0x00, 0x05, 0x00, 0x00, 0x00};

    auto send_one = [&](const uint8_t* data, int len) {
        std::vector<uint8_t> tx(data, data + len);
        int xfer = 0;
        libusb_bulk_transfer(handle, bulk_out_ep, tx.data(), len, &xfer, 250);
        if (bulk_in_ep != 0) {
            std::array<uint8_t, 64> rx{};
            int rx_len = 0;
            libusb_bulk_transfer(handle, bulk_in_ep, rx.data(), static_cast<int>(rx.size()),
                                 &rx_len, 40);
        }
    };

    send_one(kCmd0.data(), static_cast<int>(kCmd0.size()));
    send_one(kCmd1.data(), static_cast<int>(kCmd1.size()));
    send_one(kCmd2.data(), static_cast<int>(kCmd2.size()));
    send_one(kCmd3.data(), static_cast<int>(kCmd3.size()));
    send_one(kCmd4.data(), static_cast<int>(kCmd4.size()));
    send_one(kCmd5.data(), static_cast<int>(kCmd5.size()));
    send_one(kCmdGrip.data(), static_cast<int>(kCmdGrip.size()));
    send_one(kCmd6.data(), static_cast<int>(kCmd6.size()));
}
#endif

}

struct PosixUsbTransport::Impl {
    std::atomic<bool> running{false};
    std::jthread worker;

#ifdef SW2_ENABLE_LIBUSB
    struct UsbSession {
        uint64_t key{0};
        uint16_t pid{0};
        uint32_t kind{SW2_KIND_PRO_CONTROLLER2};
        int32_t slot{-1};
        libusb_device_handle* handle{nullptr};
        uint8_t hid_in_ep{0};
        uint8_t hid_out_ep{0};
        bool claimed_if0{false};
        bool claimed_if1{false};
        std::atomic<bool> alive{true};
        std::jthread io_thread;
        std::jthread rumble_thread;
    };

    libusb_context* ctx{nullptr};
    std::mutex sessions_mutex;
    std::unordered_map<uint64_t, std::shared_ptr<UsbSession>> sessions;

    void CloseSession(const std::shared_ptr<UsbSession>& s) {
        if (!s) {
            return;
        }
        s->alive.store(false, std::memory_order_release);
        if (s->rumble_thread.joinable()) {
            s->rumble_thread.request_stop();
            s->rumble_thread.join();
        }
        if (s->io_thread.joinable()) {
            s->io_thread.request_stop();
            s->io_thread.join();
        }
        if (s->slot >= 0) {
            sw2_bridge_unregister_device(static_cast<uint32_t>(s->slot));
            s->slot = -1;
        }
        if (s->handle != nullptr) {
            if (s->claimed_if1) {
                libusb_release_interface(s->handle, 1);
            }
            if (s->claimed_if0) {
                libusb_release_interface(s->handle, 0);
            }
            libusb_close(s->handle);
            s->handle = nullptr;
        }
    }

    void TryAttachDevice(libusb_device* dev, const libusb_device_descriptor& desc) {
        const uint8_t bus = libusb_get_bus_number(dev);
        const uint8_t addr = libusb_get_device_address(dev);
        const uint64_t key = 0x5553420000000000ULL | (static_cast<uint64_t>(desc.idProduct) << 32) |
                             (static_cast<uint64_t>(bus) << 8) | static_cast<uint64_t>(addr);
        {
            std::scoped_lock lk{sessions_mutex};
            if (sessions.find(key) != sessions.end()) {
                return;
            }
        }

        libusb_device_handle* handle = nullptr;
        if (libusb_open(dev, &handle) != 0 || handle == nullptr) {
            return;
        }
        libusb_set_auto_detach_kernel_driver(handle, 1);

        libusb_config_descriptor* cfg = nullptr;
        if (libusb_get_active_config_descriptor(dev, &cfg) != 0 || cfg == nullptr) {
            libusb_close(handle);
            return;
        }

        uint8_t bulk_out = 0;
        uint8_t bulk_in = 0;
        uint8_t intr_in = 0;
        uint8_t intr_out = 0;
        for (uint8_t i = 0; i < cfg->bNumInterfaces; ++i) {
            const auto& iface = cfg->interface[i];
            if (iface.num_altsetting <= 0) {
                continue;
            }
            const auto& alt = iface.altsetting[0];
            for (uint8_t e = 0; e < alt.bNumEndpoints; ++e) {
                const auto& ep = alt.endpoint[e];
                const uint8_t t = ep.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK;
                const bool is_in = (ep.bEndpointAddress & LIBUSB_ENDPOINT_DIR_MASK) != 0;
                if (alt.bInterfaceNumber == 1 && t == LIBUSB_TRANSFER_TYPE_BULK) {
                    if (is_in && bulk_in == 0) {
                        bulk_in = ep.bEndpointAddress;
                    } else if (!is_in && bulk_out == 0) {
                        bulk_out = ep.bEndpointAddress;
                    }
                } else if (alt.bInterfaceNumber == 0 && t == LIBUSB_TRANSFER_TYPE_INTERRUPT) {
                    if (is_in && intr_in == 0) {
                        intr_in = ep.bEndpointAddress;
                    } else if (!is_in && intr_out == 0) {
                        intr_out = ep.bEndpointAddress;
                    }
                }
            }
        }
        libusb_free_config_descriptor(cfg);

        auto s = std::make_shared<UsbSession>();
        s->key = key;
        s->pid = desc.idProduct;
        s->kind = KindForPid(desc.idProduct);
        s->handle = handle;
        s->hid_in_ep = intr_in;
        s->hid_out_ep = intr_out;

        if (libusb_claim_interface(handle, 1) == 0) {
            s->claimed_if1 = true;
            if (bulk_out != 0) {
                SendInitSequence(handle, bulk_out, bulk_in);
            }
        }
        if (libusb_claim_interface(handle, 0) == 0) {
            s->claimed_if0 = true;
        }
        if (!s->claimed_if0 || s->hid_in_ep == 0) {
            CloseSession(s);
            return;
        }

        Sw2ControllerRegistration reg{};
        reg.device_key = key;
        reg.vendor_id = desc.idVendor;
        reg.product_id = desc.idProduct;
        reg.kind = s->kind;
        reg.transport = SW2_TRANSPORT_USB;
        reg.ci_ms = 2.0f;
        reg.conn_latency = 0;
        reg.has_rumble_handle = (s->hid_out_ep != 0 && s->kind != SW2_KIND_NSO_GAMECUBE) ? 1u : 0u;
        std::snprintf(reg.name, sizeof(reg.name), "%s", NameForPid(desc.idProduct));
        s->slot = sw2_bridge_register_device(&reg);
        if (s->slot < 0) {
            CloseSession(s);
            return;
        }

        {
            std::scoped_lock lk{sessions_mutex};
            sessions[key] = s;
        }

        s->io_thread = std::jthread([s](std::stop_token st) {
            std::array<uint8_t, 64> buf{};
            int consecutive_errors = 0;
            while (!st.stop_requested() && s->alive.load(std::memory_order_acquire)) {
                int transferred = 0;
                const int rc = libusb_interrupt_transfer(
                    s->handle, s->hid_in_ep, buf.data(), static_cast<int>(buf.size()), &transferred,
                    25);
                if (rc == 0 && transferred >= 12) {
                    consecutive_errors = 0;
                    const uint8_t rid = buf[0];
                    if (rid == 0x05u || rid == 0x09u || rid == 0x0Au) {
                        sw2_bridge_ingest_report(static_cast<uint32_t>(s->slot), rid,
                                                 buf.data() + 1,
                                                 static_cast<size_t>(transferred - 1),
                                                 SteadyNowUs());
                    }
                } else if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO) {
                    if (++consecutive_errors >= 3) {
                        s->alive.store(false, std::memory_order_release);
                        break;
                    }
                }
            }
        });

        if (s->hid_out_ep != 0 && s->kind != SW2_KIND_NSO_GAMECUBE) {
            s->rumble_thread = std::jthread([s](std::stop_token st) {
                std::array<uint8_t, 64> pkt{};
                while (!st.stop_requested() && s->alive.load(std::memory_order_acquire)) {
                    bool prio = false;
                    if (sw2_bridge_has_rumble_work(static_cast<uint32_t>(s->slot), &prio)) {
                        bool active = false;
                        bool neutral = false;
                        pkt.fill(0);
                        const size_t len = sw2_bridge_build_rumble_packet(
                            static_cast<uint32_t>(s->slot), SteadyNowUs(), pkt.data(),
                            SW2_USB_PRO2_RUMBLE_SIZE, &active, &neutral);
                        if (len > 0) {
                            const uint64_t t0 = SteadyNowUs();
                            int xfer = 0;
                            const int rc = libusb_interrupt_transfer(
                                s->handle, s->hid_out_ep, pkt.data(), 64, &xfer, 15);
                            sw2_bridge_record_rumble_tx(static_cast<uint32_t>(s->slot), rc == 0,
                                                        SteadyNowUs() - t0, pkt.data(), len,
                                                        neutral);
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
            });
        }
    }

    void ScanLoop(std::stop_token st) {
        if (libusb_init(&ctx) != 0 || ctx == nullptr) {
            return;
        }
        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            std::vector<std::shared_ptr<UsbSession>> dead;
            {
                std::scoped_lock lk{sessions_mutex};
                for (auto it = sessions.begin(); it != sessions.end();) {
                    if (!it->second || !it->second->alive.load(std::memory_order_acquire)) {
                        dead.push_back(std::move(it->second));
                        it = sessions.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            for (auto& d : dead) {
                CloseSession(d);
            }

            libusb_device** list = nullptr;
            const ssize_t count = libusb_get_device_list(ctx, &list);
            if (count > 0 && list != nullptr) {
                for (ssize_t i = 0; i < count; ++i) {
                    libusb_device_descriptor desc{};
                    if (libusb_get_device_descriptor(list[i], &desc) == 0 &&
                        desc.idVendor == SW2_NINTENDO_VID && IsSupportedUsbPid(desc.idProduct)) {
                        TryAttachDevice(list[i], desc);
                    }
                }
                libusb_free_device_list(list, 1);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        }

        std::vector<std::shared_ptr<UsbSession>> all;
        {
            std::scoped_lock lk{sessions_mutex};
            for (auto& [k, s] : sessions) {
                all.push_back(std::move(s));
            }
            sessions.clear();
        }
        for (auto& s : all) {
            CloseSession(s);
        }
        libusb_exit(ctx);
        ctx = nullptr;
    }
#endif
};

PosixUsbTransport::PosixUsbTransport() : impl_(std::make_unique<Impl>()) {}
PosixUsbTransport::~PosixUsbTransport() {
    Stop();
}

void PosixUsbTransport::Start() {
    if (impl_->running.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
#ifdef SW2_ENABLE_LIBUSB
    impl_->worker = std::jthread([this](std::stop_token st) { impl_->ScanLoop(st); });
#endif
}

void PosixUsbTransport::Stop() {
    if (!impl_->running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (impl_->worker.joinable()) {
        impl_->worker.request_stop();
        impl_->worker.join();
    }
}

void PosixUsbTransport::WakeRumbleSlot(uint32_t) {}
void PosixUsbTransport::WakeAllRumble() {}

}

#endif
