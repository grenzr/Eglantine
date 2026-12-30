// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef __APPLE__

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>

#include "platform/macos/sw2_mac_ble.h"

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

#include "sw2_input_bridge.h"

namespace {

uint64_t SteadyNowUs() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

uint64_t HashUuidKey(NSString* uuid_str) noexcept {
    const char* s = [uuid_str UTF8String];
    uint64_t h = 1469598103934665603ULL;
    if (s != nullptr) {
        while (*s != '\0') {
            h ^= static_cast<uint8_t>(*s++);
            h *= 1099511628211ULL;
        }
    }
    return h & 0x0000FFFFFFFFFFFFULL;
}

uint32_t KindFromPid(uint16_t pid) noexcept {
    switch (pid) {
    case SW2_PID_JOYCON2_LEFT:
        return SW2_KIND_JOYCON2_LEFT;
    case SW2_PID_JOYCON2_RIGHT:
        return SW2_KIND_JOYCON2_RIGHT;
    case SW2_PID_PRO_CONTROLLER2:
        return SW2_KIND_PRO_CONTROLLER2;
    case SW2_PID_NSO_GAMECUBE:
        return SW2_KIND_NSO_GAMECUBE;
    default:
        return SW2_KIND_THIRD_PARTY_SW2;
    }
}

const char* NameFromKind(uint32_t kind) noexcept {
    switch (kind) {
    case SW2_KIND_JOYCON2_LEFT:
        return "Joy-Con 2 (L)";
    case SW2_KIND_JOYCON2_RIGHT:
        return "Joy-Con 2 (R)";
    case SW2_KIND_PRO_CONTROLLER2:
        return "Switch 2 Pro Controller";
    case SW2_KIND_NSO_GAMECUBE:
        return "NSO GameCube Controller";
    default:
        return "Switch 2 Controller";
    }
}

struct MacPeripheralSession {
    CBPeripheral* peripheral{nil};
    CBCharacteristic* input_char{nil};
    CBCharacteristic* cmd_write_char{nil};
    CBCharacteristic* cmd_resp_char{nil};
    CBCharacteristic* rumble_char{nil};
    uint64_t device_key{0};
    uint16_t vid{SW2_NINTENDO_VID};
    uint16_t pid{0};
    uint32_t kind{SW2_KIND_UNKNOWN};
    int32_t slot_index{-1};
    bool initialized{false};
};

}

@interface Sw2CoreBluetoothDelegate : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
@property(nonatomic, assign) std::mutex* mutexPtr;
@property(nonatomic, assign) std::unordered_map<std::string, MacPeripheralSession>* sessionsPtr;
@property(nonatomic, assign) std::atomic<bool>* runningPtr;
@property(nonatomic, assign) std::atomic<int>* btStatePtr;
@property(nonatomic, assign) std::atomic<bool>* scanningActivePtr;
@property(nonatomic, strong) CBCentralManager* central;
@property(nonatomic, strong) dispatch_queue_t queue;
- (void)startScan;
- (void)stopScan;
- (void)syncScanState;
- (void)sleepAll;
- (void)sleepSlot:(uint32_t)slot;
@end

@implementation Sw2CoreBluetoothDelegate

- (void)startScan {
    if (!self.central || self.central.state != CBManagerStatePoweredOn) {
        return;
    }
    if (!self.scanningActivePtr->exchange(true, std::memory_order_acq_rel)) {
        [self.central scanForPeripheralsWithServices:nil
                                             options:@{CBCentralManagerScanOptionAllowDuplicatesKey : @NO}];
        sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] CoreBluetooth scanner started");
    }
}

- (void)stopScan {
    if (!self.central) {
        return;
    }
    if (self.scanningActivePtr->exchange(false, std::memory_order_acq_rel)) {
        [self.central stopScan];
        sw2_bridge_log(SW2_LOG_LEVEL_INFO, "[SW2 BLE] CoreBluetooth scanner stopped (radio free)");
    }
}

- (void)syncScanState {
    if (!self.central || self.central.state != CBManagerStatePoweredOn) {
        return;
    }
    const bool want = sw2_bridge_poll_scan_wanted(SteadyNowUs());
    if (want) {
        [self startScan];
    } else {
        [self stopScan];
    }
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
    self.btStatePtr->store(static_cast<int>(central.state), std::memory_order_release);
    if (central.state == CBManagerStatePoweredOn &&
        self.runningPtr->load(std::memory_order_acquire)) {
        sw2_bridge_notify_scan_startup(SteadyNowUs());
        [self syncScanState];
    }
}

- (void)centralManager:(CBCentralManager*)central
 didDiscoverPeripheral:(CBPeripheral*)peripheral
     advertisementData:(NSDictionary<NSString*, id>*)advertisementData
                  RSSI:(NSNumber*)RSSI {
    (void)RSSI;
    if (!self.runningPtr->load(std::memory_order_acquire)) {
        return;
    }

    bool matched = false;
    uint16_t vid = SW2_NINTENDO_VID;
    uint16_t pid = 0;

    NSData* mfg = advertisementData[CBAdvertisementDataManufacturerDataKey];
    if (mfg != nil && mfg.length >= 9) {
        const auto* b = static_cast<const uint8_t*>(mfg.bytes);
        const uint16_t company = static_cast<uint16_t>(b[0]) | (static_cast<uint16_t>(b[1]) << 8);
        if (company == SW2_NINTENDO_BLE_COMPANY_ID) {
            vid = static_cast<uint16_t>(b[5]) | (static_cast<uint16_t>(b[6]) << 8);
            pid = static_cast<uint16_t>(b[7]) | (static_cast<uint16_t>(b[8]) << 8);
            if (vid == SW2_NINTENDO_VID) {
                matched = true;
            }
        }
    }

    if (!matched) {
        NSArray<CBUUID*>* uuids = advertisementData[CBAdvertisementDataServiceUUIDsKey];
        CBUUID* sw2_svc = [CBUUID UUIDWithString:@"AB7DE9BE-89FE-49AD-828F-118F09DF7FD0"];
        for (CBUUID* u in uuids) {
            if ([u isEqual:sw2_svc]) {
                matched = true;
                break;
            }
        }
    }

    if (!matched) {
        return;
    }

    const std::string key_str([[peripheral.identifier UUIDString] UTF8String]);
    {
        std::scoped_lock lk{*self.mutexPtr};
        if (self.sessionsPtr->find(key_str) != self.sessionsPtr->end()) {
            return;
        }
        MacPeripheralSession sess{};
        sess.peripheral = peripheral;
        sess.device_key = HashUuidKey([peripheral.identifier UUIDString]);
        sess.vid = vid;
        sess.pid = pid;
        sess.kind = KindFromPid(pid);
        (*self.sessionsPtr)[key_str] = sess;
    }
    peripheral.delegate = self;
    [central connectPeripheral:peripheral options:nil];
}

- (void)centralManager:(CBCentralManager*)central didConnectPeripheral:(CBPeripheral*)peripheral {
    (void)central;
    [peripheral discoverServices:nil];
}

- (void)centralManager:(CBCentralManager*)central
didDisconnectPeripheral:(CBPeripheral*)peripheral
                  error:(NSError*)error {
    (void)central;
    (void)error;
    const std::string key_str([[peripheral.identifier UUIDString] UTF8String]);
    int32_t slot = -1;
    {
        std::scoped_lock lk{*self.mutexPtr};
        auto it = self.sessionsPtr->find(key_str);
        if (it != self.sessionsPtr->end()) {
            slot = it->second.slot_index;
            self.sessionsPtr->erase(it);
        }
    }
    if (slot >= 0) {
        sw2_bridge_unregister_device(static_cast<uint32_t>(slot));
    }
    [self syncScanState];
}

- (void)peripheral:(CBPeripheral*)peripheral didDiscoverServices:(NSError*)error {
    if (error != nil) {
        return;
    }
    for (CBService* svc in peripheral.services) {
        [peripheral discoverCharacteristics:nil forService:svc];
    }
}

- (void)peripheral:(CBPeripheral*)peripheral
didDiscoverCharacteristicsForService:(CBService*)service
                               error:(NSError*)error {
    if (error != nil) {
        return;
    }
    const std::string key_str([[peripheral.identifier UUIDString] UTF8String]);
    std::scoped_lock lk{*self.mutexPtr};
    auto it = self.sessionsPtr->find(key_str);
    if (it == self.sessionsPtr->end()) {
        return;
    }
    auto& sess = it->second;

    CBCharacteristic* fallback_f9 = nil;
    CBCharacteristic* fallback_f8 = nil;
    CBCharacteristic* fallback_any = nil;

    for (CBCharacteristic* ch in service.characteristics) {
        NSString* u = [[ch.UUID UUIDString] lowercaseString];
        if ([u isEqualToString:@"ab7de9be-89fe-49ad-828f-118f09df7fd2"]) {
            sess.input_char = ch;
        } else if ([u isEqualToString:@"7492866c-ec3e-4619-8258-32755ffcc0f9"]) {
            fallback_f9 = ch;
        } else if ([u isEqualToString:@"7492866c-ec3e-4619-8258-32755ffcc0f8"]) {
            fallback_f8 = ch;
        } else if ([u isEqualToString:@"649d4ac9-8eb7-4e6c-af44-1ea54fe5f005"]) {
            sess.cmd_write_char = ch;
        } else if ([u isEqualToString:@"c765a961-d9d8-4d36-a20a-5315b111836a"]) {
            sess.cmd_resp_char = ch;
        } else if ([u isEqualToString:@"289326cb-a471-485d-a8f4-240c14f18241"]) {
            sess.rumble_char = ch;
            if (sess.kind == SW2_KIND_UNKNOWN || sess.kind == SW2_KIND_THIRD_PARTY_SW2) {
                sess.kind = SW2_KIND_JOYCON2_LEFT;
            }
        } else if ([u isEqualToString:@"fa19b0fb-cd1f-46a7-84a1-bbb09e00c149"]) {
            sess.rumble_char = ch;
            if (sess.kind == SW2_KIND_UNKNOWN || sess.kind == SW2_KIND_THIRD_PARTY_SW2) {
                sess.kind = SW2_KIND_JOYCON2_RIGHT;
            }
        } else if ([u isEqualToString:@"cc483f51-9258-427d-a939-630c31f72b05"]) {
            if (sess.kind != SW2_KIND_NSO_GAMECUBE) {
                sess.rumble_char = ch;
            }
        } else if ((ch.properties & CBCharacteristicPropertyNotify) != 0 &&
                   ![u hasSuffix:@"-0000-1000-8000-00805f9b34fb"]) {
            if (fallback_any == nil) {
                fallback_any = ch;
            }
        }
    }

    if (sess.input_char == nil) {
        if (fallback_f9 != nil) {
            sess.input_char = fallback_f9;
        } else if (fallback_f8 != nil) {
            sess.input_char = fallback_f8;
        } else if (fallback_any != nil) {
            sess.input_char = fallback_any;
        }
    }

    if (!sess.initialized && sess.input_char != nil) {
        sess.initialized = true;
        if (sess.cmd_resp_char != nil) {
            [peripheral setNotifyValue:YES forCharacteristic:sess.cmd_resp_char];
        }
        [peripheral setNotifyValue:YES forCharacteristic:sess.input_char];

        if (sess.cmd_write_char != nil) {
            const uint8_t feat = (sess.kind == SW2_KIND_JOYCON2_LEFT ||
                                  sess.kind == SW2_KIND_JOYCON2_RIGHT)
                                     ? 0xB7u
                                     : 0xA7u;
            const uint8_t led_cmd[12] = {0x09, 0x91, 0x01, 0x07, 0x00, 0x04,
                                         0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
            const uint8_t feat_set[12] = {0x0C, 0x91, 0x01, 0x02, 0x00, 0x04,
                                          0x00, 0x00, feat, 0x00, 0x00, 0x00};
            const uint8_t feat_en[12] = {0x0C, 0x91, 0x01, 0x04, 0x00, 0x04,
                                         0x00, 0x00, feat, 0x00, 0x00, 0x00};
            [peripheral writeValue:[NSData dataWithBytes:led_cmd length:sizeof(led_cmd)]
                 forCharacteristic:sess.cmd_write_char
                              type:CBCharacteristicWriteWithoutResponse];
            [peripheral writeValue:[NSData dataWithBytes:feat_set length:sizeof(feat_set)]
                 forCharacteristic:sess.cmd_write_char
                              type:CBCharacteristicWriteWithoutResponse];
            [peripheral writeValue:[NSData dataWithBytes:feat_en length:sizeof(feat_en)]
                 forCharacteristic:sess.cmd_write_char
                              type:CBCharacteristicWriteWithoutResponse];
            if (sess.kind == SW2_KIND_JOYCON2_LEFT || sess.kind == SW2_KIND_JOYCON2_RIGHT) {
                std::array<uint8_t, 12> grip_cmd{};
                const size_t glen = sw2_bridge_build_charging_grip_enable_command(
                    true, grip_cmd.data(), grip_cmd.size());
                if (glen > 0) {
                    [peripheral writeValue:[NSData dataWithBytes:grip_cmd.data() length:glen]
                         forCharacteristic:sess.cmd_write_char
                                      type:CBCharacteristicWriteWithoutResponse];
                }
            }
        }

        Sw2ControllerRegistration reg{};
        reg.device_key = sess.device_key;
        reg.vendor_id = sess.vid;
        reg.product_id = sess.pid;
        reg.kind = sess.kind;
        reg.transport = SW2_TRANSPORT_BLE;
        reg.ci_ms = 15.0f;
        reg.conn_latency = 0;
        reg.has_rumble_handle =
            (sess.rumble_char != nil && sess.kind != SW2_KIND_NSO_GAMECUBE) ? 1u : 0u;
        std::snprintf(reg.name, sizeof(reg.name), "%s", NameFromKind(sess.kind));
        sess.slot_index = sw2_bridge_register_device(&reg);
        [self syncScanState];
    }
}

- (void)peripheral:(CBPeripheral*)peripheral
didUpdateValueForCharacteristic:(CBCharacteristic*)characteristic
                          error:(NSError*)error {
    if (error != nil || characteristic.value == nil) {
        return;
    }
    const std::string key_str([[peripheral.identifier UUIDString] UTF8String]);
    int32_t slot = -1;
    {
        std::scoped_lock lk{*self.mutexPtr};
        auto it = self.sessionsPtr->find(key_str);
        if (it != self.sessionsPtr->end() && it->second.input_char == characteristic) {
            slot = it->second.slot_index;
        }
    }
    if (slot >= 0 && characteristic.value.length >= 16) {
        sw2_bridge_ingest_report(static_cast<uint32_t>(slot), 0x05u,
                                 static_cast<const uint8_t*>(characteristic.value.bytes),
                                 static_cast<size_t>(characteristic.value.length), SteadyNowUs());
    }
}

- (void)sendSleepForSession:(const MacPeripheralSession&)sess {
    if (sess.slot_index >= 0) {
        sw2_bridge_mark_intentional_sleep(static_cast<uint32_t>(sess.slot_index));
    }
    if (sess.peripheral != nil && sess.cmd_write_char != nil) {
        std::array<uint8_t, 16> sleep_cmd{};
        const size_t slen = sw2_bridge_build_sleep_command(sleep_cmd.data(), sleep_cmd.size());
        if (slen > 0) {
            [sess.peripheral writeValue:[NSData dataWithBytes:sleep_cmd.data() length:slen]
                      forCharacteristic:sess.cmd_write_char
                                   type:CBCharacteristicWriteWithoutResponse];
        }
        std::array<uint8_t, 20> pwr_off{};
        pwr_off[0] = 0x06u;
        pwr_off[1] = 0x91u;
        pwr_off[2] = 0x01u;
        pwr_off[3] = 0x02u;
        pwr_off[5] = 12u;
        [sess.peripheral writeValue:[NSData dataWithBytes:pwr_off.data() length:pwr_off.size()]
                  forCharacteristic:sess.cmd_write_char
                               type:CBCharacteristicWriteWithoutResponse];
    }
    if (self.central != nil && sess.peripheral != nil) {
        [self.central cancelPeripheralConnection:sess.peripheral];
    }
}

- (void)sleepAll {
    std::vector<MacPeripheralSession> list;
    {
        std::scoped_lock lk{*self.mutexPtr};
        for (const auto& [k, s] : *self.sessionsPtr) {
            list.push_back(s);
        }
    }
    for (const auto& s : list) {
        [self sendSleepForSession:s];
    }
}

- (void)sleepSlot:(uint32_t)slot {
    MacPeripheralSession target{};
    bool found = false;
    {
        std::scoped_lock lk{*self.mutexPtr};
        for (const auto& [k, s] : *self.sessionsPtr) {
            if (s.slot_index == static_cast<int32_t>(slot)) {
                target = s;
                found = true;
                break;
            }
        }
    }
    if (found) {
        [self sendSleepForSession:target];
    }
}

@end

namespace Sw2Bridge::Mac {

struct MacBleTransport::Impl {
    std::atomic<bool> running{false};
    std::atomic<int> bt_state{0};
    std::atomic<bool> scanning_active{false};
    mutable std::mutex mutex;
    std::unordered_map<std::string, MacPeripheralSession> sessions;
    Sw2CoreBluetoothDelegate* delegate{nil};
    std::jthread rumble_thread;
    std::jthread scan_watchdog_thread;

    void RumbleLoop(std::stop_token st) {
        std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE> pkt{};
        while (!st.stop_requested() && running.load(std::memory_order_acquire)) {
            const uint64_t now_us = SteadyNowUs();
            std::vector<MacPeripheralSession> list;
            {
                std::scoped_lock lk{mutex};
                for (const auto& [k, s] : sessions) {
                    if (s.slot_index >= 0 && s.rumble_char != nil &&
                        s.kind != SW2_KIND_NSO_GAMECUBE) {
                        list.push_back(s);
                    }
                }
            }
            for (const auto& s : list) {
                bool prio = false;
                if (!sw2_bridge_has_rumble_work(static_cast<uint32_t>(s.slot_index), &prio)) {
                    continue;
                }
                bool active = false;
                bool neutral = false;
                const size_t len = sw2_bridge_build_rumble_packet(
                    static_cast<uint32_t>(s.slot_index), now_us, pkt.data(), pkt.size(), &active,
                    &neutral);
                if (len > 0 && s.peripheral != nil && s.rumble_char != nil) {
                    const uint64_t t0 = SteadyNowUs();
                    NSData* data = [NSData dataWithBytes:pkt.data() length:len];
                    [s.peripheral writeValue:data
                           forCharacteristic:s.rumble_char
                                        type:CBCharacteristicWriteWithoutResponse];
                    sw2_bridge_record_rumble_tx(static_cast<uint32_t>(s.slot_index), true,
                                                SteadyNowUs() - t0, pkt.data(), len, neutral);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }
};

MacBleTransport::MacBleTransport() : impl_(std::make_unique<Impl>()) {}
MacBleTransport::~MacBleTransport() {
    Stop();
}

void MacBleTransport::Start() {
    if (impl_->running.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    Sw2CoreBluetoothDelegate* del = [[Sw2CoreBluetoothDelegate alloc] init];
    del.mutexPtr = &impl_->mutex;
    del.sessionsPtr = &impl_->sessions;
    del.runningPtr = &impl_->running;
    del.btStatePtr = &impl_->bt_state;
    del.scanningActivePtr = &impl_->scanning_active;
    del.queue = dispatch_queue_create("dev.eglantine.sw2.corebluetooth", DISPATCH_QUEUE_SERIAL);
    del.central = [[CBCentralManager alloc] initWithDelegate:del queue:del.queue];
    impl_->delegate = del;
    impl_->rumble_thread = std::jthread([this](std::stop_token st) { impl_->RumbleLoop(st); });
    impl_->scan_watchdog_thread = std::jthread([this](std::stop_token st) {
        while (!st.stop_requested() && impl_->running.load(std::memory_order_acquire)) {
            if (impl_->delegate != nil) {
                dispatch_async(impl_->delegate.queue, ^{
                    [impl_->delegate syncScanState];
                });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    });
}

void MacBleTransport::Stop() {
    if (!impl_->running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (impl_->scan_watchdog_thread.joinable()) {
        impl_->scan_watchdog_thread.request_stop();
        impl_->scan_watchdog_thread.join();
    }
    if (impl_->rumble_thread.joinable()) {
        impl_->rumble_thread.request_stop();
        impl_->rumble_thread.join();
    }
    if (impl_->delegate != nil) {
        [impl_->delegate stopScan];
        impl_->delegate = nil;
    }
    sw2_stop_scan();
    std::scoped_lock lk{impl_->mutex};
    for (const auto& [k, s] : impl_->sessions) {
        if (s.slot_index >= 0) {
            sw2_bridge_unregister_device(static_cast<uint32_t>(s.slot_index));
        }
    }
    impl_->sessions.clear();
}

void MacBleTransport::TriggerActiveScan(uint32_t duration_ms) {
    sw2_start_scan(duration_ms > 0 ? duration_ms : 30000u, SteadyNowUs());
    if (impl_->delegate != nil) {
        dispatch_async(impl_->delegate.queue, ^{
            [impl_->delegate syncScanState];
        });
    }
}

void MacBleTransport::StopScan() {
    sw2_stop_scan();
    if (impl_->delegate != nil) {
        dispatch_async(impl_->delegate.queue, ^{
            [impl_->delegate syncScanState];
        });
    }
}

void MacBleTransport::SetScanMode(uint32_t mode) {
    sw2_set_scan_mode(mode);
    if (impl_->delegate != nil) {
        dispatch_async(impl_->delegate.queue, ^{
            [impl_->delegate syncScanState];
        });
    }
}

void MacBleTransport::WakeRumbleSlot(uint32_t) {}
void MacBleTransport::WakeAllRumble() {}

void MacBleTransport::SleepAllControllers() {
    if (impl_->delegate != nil) {
        [impl_->delegate sleepAll];
    }
}

void MacBleTransport::SleepSlot(uint32_t slot_index) {
    if (impl_->delegate != nil) {
        [impl_->delegate sleepSlot:slot_index];
    }
}

std::string MacBleTransport::GetDiagnosticsText() const {
    const int st = impl_->bt_state.load(std::memory_order_acquire);
    if (st == static_cast<int>(CBManagerStateUnauthorized)) {
        return "CoreBluetooth permission denied — allow Bluetooth for Eglantine in System Settings > Privacy & Security.";
    }
    if (st == static_cast<int>(CBManagerStatePoweredOff)) {
        return "macOS Bluetooth is turned off — enable Bluetooth in System Settings.";
    }
    size_t count = 0;
    {
        std::scoped_lock lk{impl_->mutex};
        count = impl_->sessions.size();
    }
    return "CoreBluetooth ready (" + std::to_string(count) + " BLE controller(s) active).";
}

}

#endif
