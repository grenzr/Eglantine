// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sw2_bridge_internal.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <string>
#include <vector>

namespace Sw2BridgeCore {

namespace {

uint16_t ReadU16Le(const uint8_t* data, size_t off) {
    return static_cast<uint16_t>(static_cast<uint16_t>(data[off]) |
                                 (static_cast<uint16_t>(data[off + 1]) << 8));
}

int16_t ReadI16Le(const uint8_t* data, size_t off) {
    return static_cast<int16_t>(ReadU16Le(data, off));
}

uint32_t ReadU32Le(const uint8_t* data, size_t off) {
    return static_cast<uint32_t>(data[off]) | (static_cast<uint32_t>(data[off + 1]) << 8) |
           (static_cast<uint32_t>(data[off + 2]) << 16) |
           (static_cast<uint32_t>(data[off + 3]) << 24);
}

void UnpackStick12Bit(const uint8_t* data, size_t off, uint16_t& out_x, uint16_t& out_y) {
    const uint32_t value = static_cast<uint32_t>(data[off]) |
                           (static_cast<uint32_t>(data[off + 1]) << 8) |
                           (static_cast<uint32_t>(data[off + 2]) << 16);
    out_x = static_cast<uint16_t>(value & 0x0FFF);
    out_y = static_cast<uint16_t>((value >> 12) & 0x0FFF);
}

float NormalizeAxis(float raw, float center, float min, float max) {
    if (raw >= center) {
        const float span = std::max(max - center, 1.0f);
        return std::clamp((raw - center) / span, 0.0f, 1.0f);
    }
    const float span = std::max(center - min, 1.0f);
    return -std::clamp((center - raw) / span, 0.0f, 1.0f);
}

std::string Trim(const std::string& text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

}

Sw2StickCal DefaultStickCal() {
    Sw2StickCal cal{};
    cal.center_x = 2048;
    cal.center_y = 2048;
    cal.min_x = 1448;
    cal.max_x = 1448;
    cal.min_y = 1448;
    cal.max_y = 1448;
    cal.valid = 0;
    return cal;
}

Sw2ControllerSnapshot DefaultSnapshot() {
    Sw2ControllerSnapshot snap{};
    snap.battery_percent = 100;
    snap.player_hint = 0xFF;
    snap.raw_left_x = 2048;
    snap.raw_left_y = 2048;
    snap.raw_right_x = 2048;
    snap.raw_right_y = 2048;
    return snap;
}

Sw2RumbleDiagnostics DefaultDiagnostics() {
    Sw2RumbleDiagnostics diag{};
    diag.pace_us = kBleTickPaceUs;
    diag.health_state = SW2_BLE_HEALTH_NORMAL;
    return diag;
}

std::array<uint8_t, 5> HdRumble2Frame::Pack() const {
    const uint64_t word = static_cast<uint64_t>(lf_freq & 0x3FF) |
                          (static_cast<uint64_t>(lf_amp & 0x3FF) << 10) |
                          (static_cast<uint64_t>(hf_freq & 0x3FF) << 20) |
                          (static_cast<uint64_t>(hf_amp & 0x3FF) << 30);
    return {
        static_cast<uint8_t>(word & 0xFF),
        static_cast<uint8_t>((word >> 8) & 0xFF),
        static_cast<uint8_t>((word >> 16) & 0xFF),
        static_cast<uint8_t>((word >> 24) & 0xFF),
        static_cast<uint8_t>((word >> 32) & 0xFF),
    };
}

DynamicStickState DynamicStickState::FromCal(const Sw2StickCal& cal) {
    DynamicStickState state{};
    const bool valid = cal.valid != 0 && cal.center_x >= 1024 && cal.center_x <= 3072 &&
                       cal.center_y >= 1024 && cal.center_y <= 3072 && cal.min_x >= 300 &&
                       cal.max_x >= 300 && cal.min_y >= 300 && cal.max_y >= 300;
    if (valid) {
        const float cx = static_cast<float>(cal.center_x);
        const float cy = static_cast<float>(cal.center_y);
        state.center_x = cx;
        state.center_y = cy;
        state.min_x = std::max(cx - static_cast<float>(cal.min_x), 100.0f);
        state.max_x = std::min(cx + static_cast<float>(cal.max_x), 4000.0f);
        state.min_y = std::max(cy - static_cast<float>(cal.min_y), 100.0f);
        state.max_y = std::min(cy + static_cast<float>(cal.max_y), 4000.0f);
        state.auto_center_samples = 0;
        state.auto_sum_x = 0.0f;
        state.auto_sum_y = 0.0f;
        state.center_captured = true;
        state.last_good_x = cal.center_x;
        state.last_good_y = cal.center_y;
        state.has_last_good = true;
    } else {
        state.center_x = 2048.0f;
        state.center_y = 2048.0f;
        state.min_x = 600.0f;
        state.max_x = 3496.0f;
        state.min_y = 600.0f;
        state.max_y = 3496.0f;
        state.auto_center_samples = 0;
        state.auto_sum_x = 0.0f;
        state.auto_sum_y = 0.0f;
        state.center_captured = false;
        state.last_good_x = 2048;
        state.last_good_y = 2048;
        state.has_last_good = false;
    }
    return state;
}

void DynamicStickState::RequestRecenter() {
    auto_center_samples = 0;
    auto_sum_x = 0.0f;
    auto_sum_y = 0.0f;
    center_captured = false;
}

void DynamicStickState::Normalize(uint16_t raw_x, uint16_t raw_y, float deadzone_percent,
                                  float& out_x, float& out_y, bool& out_junk_guarded) {
    if ((raw_x == 0 && raw_y == 0) || (raw_x == 0x0FFF && raw_y == 0x0FFF)) {
        const uint16_t gx = has_last_good ? last_good_x : static_cast<uint16_t>(center_x);
        const uint16_t gy = has_last_good ? last_good_y : static_cast<uint16_t>(center_y);
        NormalizeClean(gx, gy, deadzone_percent, out_x, out_y);
        out_junk_guarded = true;
        return;
    }

    last_good_x = raw_x;
    last_good_y = raw_y;
    has_last_good = true;

    if (!center_captured) {
        if (raw_x >= 1200 && raw_x <= 2900 && raw_y >= 1200 && raw_y <= 2900) {
            auto_sum_x += static_cast<float>(raw_x);
            auto_sum_y += static_cast<float>(raw_y);
            auto_center_samples += 1;
            if (auto_center_samples >= 8) {
                center_x = std::clamp(auto_sum_x / static_cast<float>(auto_center_samples), 1200.0f,
                                      2900.0f);
                center_y = std::clamp(auto_sum_y / static_cast<float>(auto_center_samples), 1200.0f,
                                      2900.0f);
                center_captured = true;
            }
        }
    }

    const float fx = static_cast<float>(raw_x);
    const float fy = static_cast<float>(raw_y);
    if (raw_x > 100 && fx < min_x) {
        min_x = fx;
    }
    if (raw_x < 4000 && fx > max_x) {
        max_x = fx;
    }
    if (raw_y > 100 && fy < min_y) {
        min_y = fy;
    }
    if (raw_y < 4000 && fy > max_y) {
        max_y = fy;
    }

    NormalizeClean(raw_x, raw_y, deadzone_percent, out_x, out_y);
    out_junk_guarded = false;
}

void DynamicStickState::NormalizeClean(uint16_t raw_x, uint16_t raw_y, float deadzone_percent,
                                       float& out_x, float& out_y) const {
    const float nx = NormalizeAxis(static_cast<float>(raw_x), center_x, min_x, max_x);
    const float ny = NormalizeAxis(static_cast<float>(raw_y), center_y, min_y, max_y);
    const float safe_dz =
        std::isfinite(deadzone_percent) ? std::clamp(deadzone_percent, 0.0f, 20.0f) : 5.0f;
    const float dz = safe_dz / 100.0f;
    const float mag = std::sqrt(nx * nx + ny * ny);
    if (mag <= dz || mag == 0.0f) {
        out_x = 0.0f;
        out_y = 0.0f;
        return;
    }
    const float clamped_mag = std::min(mag, 1.0f);
    const float scaled_mag =
        std::clamp((clamped_mag - dz) / std::max(1.0f - dz, 0.01f), 0.0f, 1.0f);
    const float scale = scaled_mag / mag;
    out_x = std::clamp(nx * scale, -1.0f, 1.0f);
    out_y = std::clamp(ny * scale, -1.0f, 1.0f);
}

SlotWriterState::SlotWriterState()
    : snapshot{DefaultSnapshot()},
      left_stick{DynamicStickState::FromCal(DefaultStickCal())},
      right_stick{DynamicStickState::FromCal(DefaultStickCal())} {}

uint8_t BatteryMvToPercent(uint16_t mv) {
    if (mv == 0 || mv < 2400 || mv > 4200) {
        return 100;
    }
    static constexpr std::array<std::pair<uint32_t, uint32_t>, 4> curve{{
        {2700, 0},
        {3000, 10},
        {3300, 75},
        {3600, 100},
    }};
    const uint32_t v = mv;
    if (v <= curve[0].first) {
        return 0;
    }
    if (v >= curve[3].first) {
        return 100;
    }
    for (size_t i = 0; i + 1 < curve.size(); ++i) {
        const uint32_t lo_mv = curve[i].first;
        const uint32_t lo_pct = curve[i].second;
        const uint32_t hi_mv = curve[i + 1].first;
        const uint32_t hi_pct = curve[i + 1].second;
        if (v <= hi_mv) {
            const uint32_t num = (v - lo_mv) * (hi_pct - lo_pct);
            const uint32_t den = hi_mv - lo_mv;
            return static_cast<uint8_t>(std::min(lo_pct + (num + den / 2) / den, 100u));
        }
    }
    return 100;
}

uint32_t Pro2Report09ButtonsToCanonical(uint8_t b0, uint8_t b1, uint8_t b2) {
    uint32_t v = 0;
    if ((b0 & 0x01) != 0) v |= SW2_BTN_B;
    if ((b0 & 0x02) != 0) v |= SW2_BTN_A;
    if ((b0 & 0x04) != 0) v |= SW2_BTN_Y;
    if ((b0 & 0x08) != 0) v |= SW2_BTN_X;
    if ((b0 & 0x10) != 0) v |= SW2_BTN_R;
    if ((b0 & 0x20) != 0) v |= SW2_BTN_ZR;
    if ((b0 & 0x40) != 0) v |= SW2_BTN_PLUS;
    if ((b0 & 0x80) != 0) v |= SW2_BTN_R_STICK;
    if ((b1 & 0x01) != 0) v |= SW2_BTN_DOWN;
    if ((b1 & 0x02) != 0) v |= SW2_BTN_RIGHT;
    if ((b1 & 0x04) != 0) v |= SW2_BTN_LEFT;
    if ((b1 & 0x08) != 0) v |= SW2_BTN_UP;
    if ((b1 & 0x10) != 0) v |= SW2_BTN_L;
    if ((b1 & 0x20) != 0) v |= SW2_BTN_ZL;
    if ((b1 & 0x40) != 0) v |= SW2_BTN_MINUS;
    if ((b1 & 0x80) != 0) v |= SW2_BTN_L_STICK;
    if ((b2 & 0x01) != 0) v |= SW2_BTN_HOME;
    if ((b2 & 0x02) != 0) v |= SW2_BTN_CAPTURE;
    if ((b2 & 0x04) != 0) v |= SW2_BTN_GR;
    if ((b2 & 0x08) != 0) v |= SW2_BTN_GL;
    if ((b2 & 0x10) != 0) v |= SW2_BTN_C;
    return v;
}

uint32_t GameCubeReport0aButtonsToCanonical(uint8_t b0, uint8_t b1, uint8_t b2) {
    uint32_t v = 0;
    if ((b0 & 0x01) != 0) v |= SW2_BTN_B;
    if ((b0 & 0x02) != 0) v |= SW2_BTN_A;
    if ((b0 & 0x04) != 0) v |= SW2_BTN_Y;
    if ((b0 & 0x08) != 0) v |= SW2_BTN_X;
    if ((b0 & 0x10) != 0) v |= SW2_BTN_R;
    if ((b0 & 0x20) != 0) v |= SW2_BTN_ZR;
    if ((b0 & 0x40) != 0) v |= SW2_BTN_PLUS;
    if ((b0 & 0x80) != 0) v |= SW2_BTN_R_STICK;
    if ((b1 & 0x01) != 0) v |= SW2_BTN_DOWN;
    if ((b1 & 0x02) != 0) v |= SW2_BTN_RIGHT;
    if ((b1 & 0x04) != 0) v |= SW2_BTN_LEFT;
    if ((b1 & 0x08) != 0) v |= SW2_BTN_UP;
    if ((b1 & 0x10) != 0) v |= SW2_BTN_ZL;
    if ((b1 & 0x20) != 0) v |= SW2_BTN_L;
    if ((b1 & 0x40) != 0) v |= SW2_BTN_MINUS;
    if ((b1 & 0x80) != 0) v |= SW2_BTN_L_STICK;
    if ((b2 & 0x01) != 0) v |= SW2_BTN_HOME;
    if ((b2 & 0x02) != 0) v |= SW2_BTN_CAPTURE;
    if ((b2 & 0x10) != 0) v |= SW2_BTN_C;
    return v;
}

void ScanStateDefaults(ScanState& state) {
    state.mode = SW2_SCAN_MODE_AUTO_STOP;
    state.scanning = false;
    state.reason = SW2_SCAN_REASON_IDLE;
    state.deadline_us = 0;
    state.last_now_us = 0;
    state.manual_start_ble_count = 0;
    state.expected_startup_keys.clear();
    state.missing_keys.clear();
    state.intentional_sleep_keys.clear();
}

std::tuple<uint32_t, uint32_t, uint32_t, uint32_t> BridgeCore::BleConnectedBreakdown() const {
    uint32_t total_ble = 0;
    uint32_t jc_left = 0;
    uint32_t jc_right = 0;
    uint32_t full_pads = 0;
    for (const auto& slot : slots) {
        if (!slot.occupied.load(std::memory_order_acquire)) {
            continue;
        }
        const uint32_t transport = slot.transport.load(std::memory_order_acquire);
        if (transport != SW2_TRANSPORT_BLE && transport != SW2_TRANSPORT_BLE_WINUSB_HCI) {
            continue;
        }
        total_ble += 1;
        switch (slot.kind.load(std::memory_order_acquire)) {
        case SW2_KIND_JOYCON2_LEFT:
            jc_left += 1;
            break;
        case SW2_KIND_JOYCON2_RIGHT:
            jc_right += 1;
            break;
        case SW2_KIND_PRO_CONTROLLER2:
        case SW2_KIND_NSO_GAMECUBE:
        case SW2_KIND_THIRD_PARTY_SW2:
            full_pads += 1;
            break;
        default:
            break;
        }
    }
    return {total_ble, jc_left, jc_right, full_pads};
}

void BridgeCore::PublishScanAtomics(const ScanState& state) {
    is_scanning_atomic.store(state.scanning, std::memory_order_release);
    scan_reason_atomic.store(state.reason, std::memory_order_release);
    scan_mode_atomic.store(state.mode, std::memory_order_release);
    scan_deadline_us_atomic.store(state.deadline_us, std::memory_order_release);
}

void BridgeCore::OnBleConnected(uint64_t device_key) {
    const auto [total_ble, jc_left, jc_right, full_pads] = BleConnectedBreakdown();
    std::lock_guard lock{scan_mutex};
    auto& st = scan;
    st.intentional_sleep_keys.erase(device_key);
    st.missing_keys.erase(device_key);
    st.expected_startup_keys.erase(device_key);
    if (st.mode == SW2_SCAN_MODE_ALWAYS_SCAN) {
        st.scanning = true;
        st.reason = SW2_SCAN_REASON_ALWAYS;
        st.deadline_us = 0;
        PublishScanAtomics(st);
        return;
    }
    if (st.mode == SW2_SCAN_MODE_MANUAL) {
        PublishScanAtomics(st);
        return;
    }
    if (!st.scanning) {
        PublishScanAtomics(st);
        return;
    }
    const bool balanced_jc2 = jc_left == jc_right;
    if (!balanced_jc2) {
        if (st.last_now_us > 0) {
            st.deadline_us = SatAdd(st.last_now_us, kScanPairIdleTimeoutUs);
        }
        PublishScanAtomics(st);
        return;
    }
    const bool has_complete_target =
        (jc_left > 0 && jc_right > 0 && balanced_jc2) || (full_pads > 0 && balanced_jc2);
    switch (st.reason) {
    case SW2_SCAN_REASON_RECOVERY:
        if (st.missing_keys.empty() && balanced_jc2) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
            st.deadline_us = 0;
        }
        break;
    case SW2_SCAN_REASON_MANUAL:
        if (total_ble > st.manual_start_ble_count && balanced_jc2) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
            st.deadline_us = 0;
        }
        break;
    case SW2_SCAN_REASON_STARTUP:
        if (has_complete_target && st.expected_startup_keys.empty()) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
            st.deadline_us = 0;
        } else if (st.last_now_us > 0) {
            st.deadline_us = SatAdd(st.last_now_us, kScanPairIdleTimeoutUs);
        }
        break;
    default:
        break;
    }
    PublishScanAtomics(st);
}

void BridgeCore::OnBleDisconnected(uint64_t device_key) {
    std::lock_guard lock{scan_mutex};
    auto& st = scan;
    if (st.intentional_sleep_keys.erase(device_key) != 0) {
        PublishScanAtomics(st);
        return;
    }
    if (st.mode == SW2_SCAN_MODE_ALWAYS_SCAN) {
        st.scanning = true;
        st.reason = SW2_SCAN_REASON_ALWAYS;
        PublishScanAtomics(st);
        return;
    }
    if (st.mode == SW2_SCAN_MODE_MANUAL) {
        PublishScanAtomics(st);
        return;
    }
    if (device_key != 0) {
        st.missing_keys.insert(device_key);
    }
    st.scanning = true;
    st.reason = SW2_SCAN_REASON_RECOVERY;
    st.deadline_us = SatAdd(st.last_now_us, kScanRecoveryTimeoutUs);
    PublishScanAtomics(st);
}

std::optional<std::string> BridgeCore::HintsPath() const {
    std::lock_guard lock{storage_dir_mutex};
    if (!storage_dir.has_value()) {
        return std::nullopt;
    }
    return (std::filesystem::path(*storage_dir) / "sw2_paired_slots.txt").string();
}

void BridgeCore::LoadHintsFromDisk() {
    const auto path = HintsPath();
    if (!path.has_value()) {
        return;
    }
    std::ifstream input(*path);
    if (!input.is_open()) {
        return;
    }
    std::unordered_map<uint64_t, uint8_t> loaded;
    std::string line;
    while (std::getline(input, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key_text = Trim(line.substr(0, eq));
        const std::string value_text = Trim(line.substr(eq + 1));
        uint64_t mac = 0;
        const auto key_result =
            std::from_chars(key_text.data(), key_text.data() + key_text.size(), mac, 16);
        uint32_t slot = 0;
        const auto value_result =
            std::from_chars(value_text.data(), value_text.data() + value_text.size(), slot, 10);
        if (key_result.ec == std::errc{} && value_result.ec == std::errc{} && slot < 8) {
            loaded.emplace(mac, static_cast<uint8_t>(slot));
        }
    }
    std::lock_guard lock{player_hints_mutex};
    player_hints = std::move(loaded);
}

void BridgeCore::SaveHintsToDisk() const {
    const auto path = HintsPath();
    if (!path.has_value()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path file_path(*path);
    if (file_path.has_parent_path()) {
        std::filesystem::create_directories(file_path.parent_path(), ec);
    }
    std::string content;
    {
        std::lock_guard lock{player_hints_mutex};
        for (const auto& [mac, slot] : player_hints) {
            char line[48]{};
            std::snprintf(line, sizeof(line), "%012llx=%u\n",
                          static_cast<unsigned long long>(mac), static_cast<unsigned>(slot));
            content += line;
        }
    }
    std::ofstream output(file_path, std::ios::trunc);
    if (output.is_open()) {
        output << content;
    }
}

uint8_t BridgeCore::GetHint(uint64_t key) {
    std::lock_guard lock{player_hints_mutex};
    const auto it = player_hints.find(key);
    return it == player_hints.end() ? static_cast<uint8_t>(0xFF) : it->second;
}

void BridgeCore::SetHint(uint64_t key, uint8_t slot) {
    if (key == 0) {
        return;
    }
    {
        std::lock_guard lock{player_hints_mutex};
        if (slot < 8) {
            player_hints[key] = slot;
        } else {
            player_hints.erase(key);
        }
    }
    SaveHintsToDisk();
}

BridgeCore& Core() {
    static BridgeCore core;
    return core;
}

}

extern "C" {

uint32_t sw2_bridge_abi_version(void) {
    return SW2_BRIDGE_ABI_VERSION;
}

void sw2_bridge_set_storage_dir(const char* utf8_dir) {
    if (utf8_dir == nullptr) {
        return;
    }
    const std::string dir{utf8_dir};
    if (dir.empty()) {
        return;
    }
    auto& core = Sw2BridgeCore::Core();
    {
        std::lock_guard lock{core.storage_dir_mutex};
        core.storage_dir = dir;
    }
    core.LoadHintsFromDisk();
}

int32_t sw2_bridge_register_device(const Sw2ControllerRegistration* reg) {
    if (reg == nullptr) {
        return -1;
    }
    auto& core = Sw2BridgeCore::Core();
    std::lock_guard reg_lock{core.reg_lock};
    int32_t chosen = -1;
    for (uint32_t i = 0; i < SW2_MAX_SLOTS; ++i) {
        if (core.slots[i].occupied.load(std::memory_order_acquire) && reg->device_key != 0 &&
            core.slots[i].device_key.load(std::memory_order_acquire) == reg->device_key) {
            chosen = static_cast<int32_t>(i);
            break;
        }
    }
    if (chosen < 0) {
        for (uint32_t i = 0; i < SW2_MAX_SLOTS; ++i) {
            if (!core.slots[i].occupied.load(std::memory_order_acquire)) {
                chosen = static_cast<int32_t>(i);
                break;
            }
        }
    }
    if (chosen < 0) {
        return -1;
    }
    auto& slot = core.slots[static_cast<size_t>(chosen)];
    const uint8_t hint = core.GetHint(reg->device_key);

    {
        std::lock_guard lock{slot.writer_mutex};
        auto& w = slot.writer;
        Sw2ControllerSnapshot snap = Sw2BridgeCore::DefaultSnapshot();
        snap.slot_index = static_cast<uint32_t>(chosen);
        snap.device_key = reg->device_key;
        snap.vendor_id = reg->vendor_id;
        snap.product_id = reg->product_id;
        snap.kind = reg->kind;
        snap.transport = reg->transport;
        snap.connected = 1;
        snap.has_rumble_handle = reg->has_rumble_handle;
        snap.player_hint = hint;
        snap.ci_ms = reg->ci_ms;
        snap.conn_latency = reg->conn_latency;
        std::memcpy(snap.serial, reg->serial, SW2_MAX_SERIAL_LEN);
        std::memcpy(snap.name, reg->name, SW2_MAX_NAME_LEN);
        w.snapshot = snap;
        if (reg->kind == SW2_KIND_JOYCON2_RIGHT) {
            w.left_stick = Sw2BridgeCore::DynamicStickState::FromCal(Sw2BridgeCore::DefaultStickCal());
            w.right_stick = Sw2BridgeCore::DynamicStickState::FromCal(reg->primary_cal);
        } else {
            w.left_stick = Sw2BridgeCore::DynamicStickState::FromCal(reg->primary_cal);
            w.right_stick = Sw2BridgeCore::DynamicStickState::FromCal(reg->secondary_cal);
        }
        w.prev_report_us = 0;
        w.rx_window_us.clear();
        w.mouse_seen = false;
        w.prev_mouse_x = 0;
        w.prev_mouse_y = 0;
    }

    slot.device_key.store(reg->device_key, std::memory_order_release);
    slot.kind.store(reg->kind, std::memory_order_release);
    slot.transport.store(reg->transport, std::memory_order_release);
    float init_ci = 15.0f;
    if (std::isfinite(reg->ci_ms) && reg->ci_ms > 0.0f) {
        init_ci = reg->ci_ms;
    } else if (reg->transport == SW2_TRANSPORT_USB) {
        init_ci = 2.0f;
    }
    slot.ci_ms_bits.store(Sw2BridgeCore::FloatBits(init_ci), std::memory_order_release);
    slot.polling_hz_bits.store(Sw2BridgeCore::FloatBits(0.0f), std::memory_order_release);
    slot.conn_latency.store(reg->conn_latency, std::memory_order_release);
    slot.last_input_gap_us.store(0, std::memory_order_release);
    slot.max_input_gap_us.store(0, std::memory_order_release);
    slot.burst_count.store(0, std::memory_order_release);
    slot.last_report_us.store(0, std::memory_order_release);
    slot.rx_seq.store(0, std::memory_order_release);
    {
        std::lock_guard lock{slot.rumble_mutex};
        slot.rumble = Sw2BridgeCore::SlotRumbleState{};
    }
    slot.occupied.store(true, std::memory_order_release);
    if (reg->transport == SW2_TRANSPORT_BLE || reg->transport == SW2_TRANSPORT_BLE_WINUSB_HCI) {
        core.OnBleConnected(reg->device_key);
    }
    return chosen;
}

void sw2_bridge_unregister_device(uint32_t slot_index) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& core = Sw2BridgeCore::Core();
    std::lock_guard reg_lock{core.reg_lock};
    auto& slot = core.slots[slot_index];
    const bool was_occupied = slot.occupied.load(std::memory_order_acquire);
    const uint64_t prev_key = slot.device_key.load(std::memory_order_acquire);
    const uint32_t prev_tr = slot.transport.load(std::memory_order_acquire);
    slot.occupied.store(false, std::memory_order_release);
    slot.device_key.store(0, std::memory_order_release);
    slot.kind.store(SW2_KIND_UNKNOWN, std::memory_order_release);
    slot.transport.store(SW2_TRANSPORT_NONE, std::memory_order_release);
    {
        std::lock_guard lock{slot.writer_mutex};
        auto& snap = slot.writer.snapshot;
        snap.connected = 0;
        snap.buttons = 0;
        snap.left_stick_x = 0.0f;
        snap.left_stick_y = 0.0f;
        snap.right_stick_x = 0.0f;
        snap.right_stick_y = 0.0f;
        snap.seq += 1;
    }
    if (was_occupied &&
        (prev_tr == SW2_TRANSPORT_BLE || prev_tr == SW2_TRANSPORT_BLE_WINUSB_HCI)) {
        core.OnBleDisconnected(prev_key);
    }
}

void sw2_bridge_update_connection_params(uint32_t slot_index, float ci_ms, uint16_t conn_latency,
                                         uint8_t has_rumble_handle) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& core = Sw2BridgeCore::Core();
    auto& slot = core.slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return;
    }
    if (std::isfinite(ci_ms) && ci_ms > 0.0f) {
        slot.ci_ms_bits.store(Sw2BridgeCore::FloatBits(ci_ms), std::memory_order_release);
    }
    slot.conn_latency.store(conn_latency, std::memory_order_release);
    std::lock_guard lock{slot.writer_mutex};
    if (std::isfinite(ci_ms) && ci_ms > 0.0f) {
        slot.writer.snapshot.ci_ms = ci_ms;
    }
    slot.writer.snapshot.conn_latency = conn_latency;
    slot.writer.snapshot.has_rumble_handle = has_rumble_handle;
}

bool sw2_bridge_ingest_report(uint32_t slot_index, uint8_t report_id, const uint8_t* data,
                              size_t len, uint64_t now_us) {
    using namespace Sw2BridgeCore;
    if (slot_index >= SW2_MAX_SLOTS || data == nullptr || len < 11) {
        return false;
    }
    auto& slot = Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return false;
    }
    const float deadzone = BitsFloat(slot.deadzone_bits.load(std::memory_order_relaxed));
    std::lock_guard lock{slot.writer_mutex};
    auto& w = slot.writer;
    if (w.snapshot.connected == 0) {
        return false;
    }
    const uint32_t kind = w.snapshot.kind;
    bool junk_guarded = false;

    switch (report_id) {
    case 0x05: {
        if (len < 16) {
            return false;
        }
        w.snapshot.buttons = ReadU32Le(data, 4) & 0x03FF'FFFFu;
        if (kind == SW2_KIND_JOYCON2_LEFT) {
            uint16_t lx = 0;
            uint16_t ly = 0;
            UnpackStick12Bit(data, 10, lx, ly);
            float nx = 0.0f;
            float ny = 0.0f;
            bool guarded = false;
            w.left_stick.Normalize(lx, ly, deadzone, nx, ny, guarded);
            junk_guarded = junk_guarded || guarded;
            w.snapshot.raw_left_x = lx;
            w.snapshot.raw_left_y = ly;
            w.snapshot.left_stick_x = nx;
            w.snapshot.left_stick_y = ny;
            uint16_t rx_junk = 0;
            uint16_t ry_junk = 0;
            UnpackStick12Bit(data, 13, rx_junk, ry_junk);
            if (rx_junk != 2048 || ry_junk != 2048) {
                junk_guarded = true;
            }
            w.snapshot.raw_right_x = 2048;
            w.snapshot.raw_right_y = 2048;
            w.snapshot.right_stick_x = 0.0f;
            w.snapshot.right_stick_y = 0.0f;
        } else if (kind == SW2_KIND_JOYCON2_RIGHT) {
            uint16_t rx = 0;
            uint16_t ry = 0;
            UnpackStick12Bit(data, 13, rx, ry);
            float nx = 0.0f;
            float ny = 0.0f;
            bool guarded = false;
            w.right_stick.Normalize(rx, ry, deadzone, nx, ny, guarded);
            junk_guarded = junk_guarded || guarded;
            w.snapshot.raw_right_x = rx;
            w.snapshot.raw_right_y = ry;
            w.snapshot.right_stick_x = nx;
            w.snapshot.right_stick_y = ny;
            uint16_t lx_junk = 0;
            uint16_t ly_junk = 0;
            UnpackStick12Bit(data, 10, lx_junk, ly_junk);
            if (lx_junk != 2048 || ly_junk != 2048) {
                junk_guarded = true;
            }
            w.snapshot.raw_left_x = 2048;
            w.snapshot.raw_left_y = 2048;
            w.snapshot.left_stick_x = 0.0f;
            w.snapshot.left_stick_y = 0.0f;
        } else {
            uint16_t lx = 0;
            uint16_t ly = 0;
            uint16_t rx = 0;
            uint16_t ry = 0;
            UnpackStick12Bit(data, 10, lx, ly);
            UnpackStick12Bit(data, 13, rx, ry);
            float nlx = 0.0f;
            float nly = 0.0f;
            float nrx = 0.0f;
            float nry = 0.0f;
            bool gl = false;
            bool gr = false;
            w.left_stick.Normalize(lx, ly, deadzone, nlx, nly, gl);
            w.right_stick.Normalize(rx, ry, deadzone, nrx, nry, gr);
            junk_guarded = junk_guarded || gl || gr;
            w.snapshot.raw_left_x = lx;
            w.snapshot.raw_left_y = ly;
            w.snapshot.left_stick_x = nlx;
            w.snapshot.left_stick_y = nly;
            w.snapshot.raw_right_x = rx;
            w.snapshot.raw_right_y = ry;
            w.snapshot.right_stick_x = nrx;
            w.snapshot.right_stick_y = nry;
        }

        if (len >= 24 && (kind == SW2_KIND_JOYCON2_LEFT || kind == SW2_KIND_JOYCON2_RIGHT)) {
            const int16_t mx = ReadI16Le(data, 16);
            const int16_t my = ReadI16Le(data, 18);
            const uint16_t mq = ReadU16Le(data, 20);
            const uint16_t ms = ReadU16Le(data, 22);
            const bool on_surface = ms < kSurfaceMaxThreshold;
            int16_t dx = 0;
            int16_t dy = 0;
            if (w.mouse_seen && on_surface) {
                dx = static_cast<int16_t>(static_cast<uint16_t>(mx) -
                                          static_cast<uint16_t>(w.prev_mouse_x));
                dy = static_cast<int16_t>(static_cast<uint16_t>(my) -
                                          static_cast<uint16_t>(w.prev_mouse_y));
            }
            w.mouse_seen = on_surface;
            w.prev_mouse_x = mx;
            w.prev_mouse_y = my;
            w.snapshot.mouse_x = mx;
            w.snapshot.mouse_y = my;
            w.snapshot.mouse_dx = dx;
            w.snapshot.mouse_dy = dy;
            w.snapshot.mouse_quality = mq;
            w.snapshot.mouse_surface = ms;
            w.snapshot.mouse_on_surface = on_surface ? 1 : 0;
            w.snapshot.mouse_present = 1;
        }

        if (len >= 31) {
            const int16_t mag_x = ReadI16Le(data, 25);
            const int16_t mag_y = ReadI16Le(data, 27);
            const int16_t mag_z = ReadI16Le(data, 29);
            w.snapshot.mag_raw_x = mag_x;
            w.snapshot.mag_raw_y = mag_y;
            w.snapshot.mag_raw_z = mag_z;
            w.snapshot.mag_valid = (mag_x != 0 || mag_y != 0 || mag_z != 0) ? 1 : 0;
        }

        if (len >= 34) {
            const uint16_t mv = ReadU16Le(data, 31);
            w.snapshot.battery_mv = mv;
            w.snapshot.battery_percent = BatteryMvToPercent(mv);
            w.snapshot.charging =
                (w.snapshot.transport == SW2_TRANSPORT_USB || data[33] == 0x34 || data[33] == 0x20)
                    ? 1
                    : 0;
        }

        if (len >= 60) {
            const float gyro_scale =
                (kind == SW2_KIND_PRO_CONTROLLER2 || kind == SW2_KIND_THIRD_PARTY_SW2)
                    ? kGyroLsbPerDpsPro * 360.0f
                    : kGyroLsbPerDpsJoycon * 360.0f;
            w.snapshot.accel_x = -static_cast<float>(ReadI16Le(data, 48)) / kAccelLsbPerG;
            w.snapshot.accel_y = -static_cast<float>(ReadI16Le(data, 50)) / kAccelLsbPerG;
            w.snapshot.accel_z = -static_cast<float>(ReadI16Le(data, 52)) / kAccelLsbPerG;
            w.snapshot.gyro_x = static_cast<float>(ReadI16Le(data, 54)) / gyro_scale;
            w.snapshot.gyro_y = static_cast<float>(ReadI16Le(data, 56)) / gyro_scale;
            w.snapshot.gyro_z = static_cast<float>(ReadI16Le(data, 58)) / gyro_scale;
        }

        if (len >= 62 && kind == SW2_KIND_NSO_GAMECUBE) {
            w.snapshot.left_trigger = static_cast<float>(data[60]) / 255.0f;
            w.snapshot.right_trigger = static_cast<float>(data[61]) / 255.0f;
        }
        break;
    }
    case 0x09: {
        if (len < 11) {
            return false;
        }
        w.snapshot.buttons = Pro2Report09ButtonsToCanonical(data[2], data[3], data[4]);
        uint16_t lx = 0;
        uint16_t ly = 0;
        uint16_t rx = 0;
        uint16_t ry = 0;
        UnpackStick12Bit(data, 5, lx, ly);
        UnpackStick12Bit(data, 8, rx, ry);
        float nlx = 0.0f;
        float nly = 0.0f;
        float nrx = 0.0f;
        float nry = 0.0f;
        bool gl = false;
        bool gr = false;
        w.left_stick.Normalize(lx, ly, deadzone, nlx, nly, gl);
        w.right_stick.Normalize(rx, ry, deadzone, nrx, nry, gr);
        junk_guarded = junk_guarded || gl || gr;
        w.snapshot.raw_left_x = lx;
        w.snapshot.raw_left_y = ly;
        w.snapshot.left_stick_x = nlx;
        w.snapshot.left_stick_y = nly;
        w.snapshot.raw_right_x = rx;
        w.snapshot.raw_right_y = ry;
        w.snapshot.right_stick_x = nrx;
        w.snapshot.right_stick_y = nry;
        const uint8_t power = data[1];
        const uint8_t level = std::min<uint8_t>((power >> 2) & 0x0F, 9);
        w.snapshot.charging =
            ((power & 0x03) != 0 || w.snapshot.transport == SW2_TRANSPORT_USB) ? 1 : 0;
        w.snapshot.battery_mv = static_cast<uint16_t>(3100 + static_cast<uint16_t>(level) * 110);
        w.snapshot.battery_percent = static_cast<uint8_t>((static_cast<uint32_t>(level) * 100) / 9);
        break;
    }
    case 0x0A: {
        if (len < 11) {
            return false;
        }
        w.snapshot.buttons = GameCubeReport0aButtonsToCanonical(data[2], data[3], data[4]);
        uint16_t lx = 0;
        uint16_t ly = 0;
        uint16_t rx = 0;
        uint16_t ry = 0;
        UnpackStick12Bit(data, 5, lx, ly);
        UnpackStick12Bit(data, 8, rx, ry);
        float nlx = 0.0f;
        float nly = 0.0f;
        float nrx = 0.0f;
        float nry = 0.0f;
        bool gl = false;
        bool gr = false;
        w.left_stick.Normalize(lx, ly, deadzone, nlx, nly, gl);
        w.right_stick.Normalize(rx, ry, deadzone, nrx, nry, gr);
        junk_guarded = junk_guarded || gl || gr;
        w.snapshot.raw_left_x = lx;
        w.snapshot.raw_left_y = ly;
        w.snapshot.left_stick_x = nlx;
        w.snapshot.left_stick_y = nly;
        w.snapshot.raw_right_x = rx;
        w.snapshot.raw_right_y = ry;
        w.snapshot.right_stick_x = nrx;
        w.snapshot.right_stick_y = nry;
        if (len >= 14) {
            w.snapshot.left_trigger = static_cast<float>(data[12]) / 255.0f;
            w.snapshot.right_trigger = static_cast<float>(data[13]) / 255.0f;
        }
        const uint8_t power = data[1];
        const uint8_t level = std::min<uint8_t>((power >> 2) & 0x0F, 9);
        w.snapshot.charging =
            ((power & 0x03) != 0 || w.snapshot.transport == SW2_TRANSPORT_USB) ? 1 : 0;
        w.snapshot.battery_mv = static_cast<uint16_t>(3100 + static_cast<uint16_t>(level) * 110);
        w.snapshot.battery_percent = static_cast<uint8_t>((static_cast<uint32_t>(level) * 100) / 9);
        break;
    }
    default:
        return false;
    }

    if (w.prev_report_us > 0 && now_us > w.prev_report_us) {
        const uint64_t dt_us = now_us - w.prev_report_us;
        w.snapshot.last_input_gap_us = dt_us;
        slot.last_input_gap_us.store(dt_us, std::memory_order_release);
        if (dt_us < 2'000'000) {
            uint64_t cur_max = slot.max_input_gap_us.load(std::memory_order_acquire);
            while (dt_us > cur_max) {
                if (slot.max_input_gap_us.compare_exchange_weak(
                        cur_max, dt_us, std::memory_order_acq_rel, std::memory_order_acquire)) {
                    break;
                }
            }
            if (dt_us > kBleBurstGapUs) {
                slot.burst_count.fetch_add(1, std::memory_order_acq_rel);
            }
        }
        w.snapshot.imu_delta_us = std::clamp<uint64_t>(dt_us, 1'000, 50'000);
    } else {
        w.snapshot.imu_delta_us = 15'000;
    }
    w.rx_window_us.push_back(now_us);
    const uint64_t cutoff = SatSub(now_us, 1'000'000);
    while (!w.rx_window_us.empty() && w.rx_window_us.front() < cutoff) {
        w.rx_window_us.pop_front();
    }
    float rolling_hz = 0.0f;
    if (w.rx_window_us.size() >= 2) {
        const uint64_t span_us = SatSub(now_us, w.rx_window_us.front());
        if (span_us >= 250'000) {
            const float denom_s = static_cast<float>(span_us < 1'000'000 ? 1'000'000 : span_us) /
                                  1'000'000.0f;
            rolling_hz = static_cast<float>(w.rx_window_us.size()) / denom_s;
        } else {
            rolling_hz = static_cast<float>(w.rx_window_us.size());
        }
    }
    w.snapshot.polling_hz = rolling_hz;
    slot.polling_hz_bits.store(FloatBits(rolling_hz), std::memory_order_release);
    slot.last_report_us.store(now_us, std::memory_order_release);
    slot.rx_seq.fetch_add(1, std::memory_order_acq_rel);
    w.prev_report_us = now_us;
    w.snapshot.timestamp_us = now_us;
    w.snapshot.stick_junk_guarded = junk_guarded ? 1 : 0;
    w.snapshot.seq = w.snapshot.seq + 1;
    return true;
}

uint32_t sw2_bridge_pro2_report09_buttons(uint8_t b0, uint8_t b1, uint8_t b2) {
    return Sw2BridgeCore::Pro2Report09ButtonsToCanonical(b0, b1, b2);
}

void sw2_bridge_set_deadzone(uint32_t slot_index, float deadzone_percent) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    const float clamped =
        std::isfinite(deadzone_percent) ? std::clamp(deadzone_percent, 0.0f, 20.0f) : 5.0f;
    Sw2BridgeCore::Core()
        .slots[slot_index]
        .deadzone_bits.store(Sw2BridgeCore::FloatBits(clamped), std::memory_order_relaxed);
}

void sw2_bridge_recenter_slot(uint32_t slot_index) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    std::lock_guard lock{slot.writer_mutex};
    slot.writer.left_stick.RequestRecenter();
    slot.writer.right_stick.RequestRecenter();
}

bool sw2_bridge_read_snapshot(uint32_t slot_index, Sw2ControllerSnapshot* out_snapshot) {
    if (slot_index >= SW2_MAX_SLOTS || out_snapshot == nullptr) {
        return false;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard lock{slot.writer_mutex};
    *out_snapshot = slot.writer.snapshot;
    return slot.writer.snapshot.connected != 0;
}

uint32_t sw2_bridge_active_slot_count(void) {
    const auto& slots = Sw2BridgeCore::Core().slots;
    uint32_t count = 0;
    for (const auto& slot : slots) {
        if (slot.occupied.load(std::memory_order_acquire)) {
            count += 1;
        }
    }
    return count;
}

uint8_t sw2_bridge_get_player_hint(uint64_t device_key) {
    return Sw2BridgeCore::Core().GetHint(device_key);
}

void sw2_bridge_set_player_hint(uint64_t device_key, uint8_t player_slot) {
    Sw2BridgeCore::Core().SetHint(device_key, player_slot);
}

void sw2_set_scan_mode(uint32_t mode) {
    using namespace Sw2BridgeCore;
    const uint32_t clamped =
        (mode == SW2_SCAN_MODE_ALWAYS_SCAN || mode == SW2_SCAN_MODE_MANUAL) ? mode
                                                                           : SW2_SCAN_MODE_AUTO_STOP;
    auto& core = Core();
    const auto [total_ble, jc_left, jc_right, full_pads] = core.BleConnectedBreakdown();
    (void)total_ble;
    std::lock_guard lock{core.scan_mutex};
    auto& st = core.scan;
    st.mode = clamped;
    if (clamped == SW2_SCAN_MODE_ALWAYS_SCAN) {
        st.scanning = true;
        st.reason = SW2_SCAN_REASON_ALWAYS;
        st.deadline_us = 0;
    } else if (clamped == SW2_SCAN_MODE_MANUAL) {
        if (st.reason == SW2_SCAN_REASON_ALWAYS) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
        }
        st.deadline_us = 0;
    } else if (st.reason == SW2_SCAN_REASON_ALWAYS) {
        const bool balanced = jc_left == jc_right;
        const bool satisfied =
            (jc_left > 0 && jc_right > 0 && balanced) || (full_pads > 0 && balanced);
        if (satisfied) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
            st.deadline_us = 0;
        } else {
            st.scanning = true;
            st.reason = SW2_SCAN_REASON_STARTUP;
            st.deadline_us = SatAdd(st.last_now_us, kScanStartupTimeoutUs);
        }
    }
    core.PublishScanAtomics(st);
}

uint32_t sw2_get_scan_mode(void) {
    return Sw2BridgeCore::Core().scan_mode_atomic.load(std::memory_order_acquire);
}

void sw2_start_scan(uint32_t duration_ms, uint64_t now_us) {
    using namespace Sw2BridgeCore;
    auto& core = Core();
    const auto [total_ble, jc_left, jc_right, full_pads] = core.BleConnectedBreakdown();
    (void)jc_left;
    (void)jc_right;
    (void)full_pads;
    std::lock_guard lock{core.scan_mutex};
    auto& st = core.scan;
    if (now_us > 0) {
        st.last_now_us = now_us;
    }
    const uint64_t dur_us = duration_ms > 0 ? static_cast<uint64_t>(duration_ms) * 1'000
                                            : kScanManualDefaultUs;
    st.scanning = true;
    st.reason = st.mode == SW2_SCAN_MODE_ALWAYS_SCAN ? SW2_SCAN_REASON_ALWAYS
                                                     : SW2_SCAN_REASON_MANUAL;
    st.manual_start_ble_count = total_ble;
    st.deadline_us = (st.mode == SW2_SCAN_MODE_ALWAYS_SCAN || st.mode == SW2_SCAN_MODE_MANUAL)
                         ? 0
                         : SatAdd(st.last_now_us, dur_us);
    core.PublishScanAtomics(st);
}

void sw2_stop_scan(void) {
    using namespace Sw2BridgeCore;
    auto& core = Core();
    std::lock_guard lock{core.scan_mutex};
    auto& st = core.scan;
    st.scanning = false;
    st.reason = SW2_SCAN_REASON_IDLE;
    st.deadline_us = 0;
    st.missing_keys.clear();
    st.expected_startup_keys.clear();
    core.PublishScanAtomics(st);
}

bool sw2_is_scanning(void) {
    return Sw2BridgeCore::Core().is_scanning_atomic.load(std::memory_order_acquire);
}

uint32_t sw2_get_scan_reason(void) {
    return Sw2BridgeCore::Core().scan_reason_atomic.load(std::memory_order_acquire);
}

uint32_t sw2_bridge_get_scan_remaining_ms(uint64_t now_us) {
    auto& core = Sw2BridgeCore::Core();
    if (!core.is_scanning_atomic.load(std::memory_order_acquire)) {
        return 0;
    }
    const uint64_t deadline = core.scan_deadline_us_atomic.load(std::memory_order_acquire);
    if (deadline == 0 || now_us >= deadline) {
        return 0;
    }
    const uint64_t rem_us = deadline - now_us;
    return static_cast<uint32_t>(
        std::min<uint64_t>((rem_us + 999) / 1'000, std::numeric_limits<uint32_t>::max()));
}

void sw2_bridge_notify_scan_startup(uint64_t now_us) {
    using namespace Sw2BridgeCore;
    auto& core = Core();
    const auto [total_ble, jc_left, jc_right, full_pads] = core.BleConnectedBreakdown();
    (void)total_ble;
    std::vector<uint64_t> remembered;
    {
        std::lock_guard lock{core.player_hints_mutex};
        remembered.reserve(core.player_hints.size());
        for (const auto& [key, slot] : core.player_hints) {
            (void)slot;
            if (key != 0) {
                remembered.push_back(key);
            }
        }
    }
    std::lock_guard lock{core.scan_mutex};
    auto& st = core.scan;
    st.last_now_us = now_us;
    st.missing_keys.clear();
    st.intentional_sleep_keys.clear();
    st.expected_startup_keys.clear();
    for (const uint64_t key : remembered) {
        bool already_connected = false;
        for (const auto& slot : core.slots) {
            if (slot.occupied.load(std::memory_order_acquire) &&
                slot.device_key.load(std::memory_order_acquire) == key) {
                already_connected = true;
                break;
            }
        }
        if (!already_connected) {
            st.expected_startup_keys.insert(key);
        }
    }
    if (st.mode == SW2_SCAN_MODE_ALWAYS_SCAN) {
        st.scanning = true;
        st.reason = SW2_SCAN_REASON_ALWAYS;
        st.deadline_us = 0;
    } else if (st.mode == SW2_SCAN_MODE_MANUAL) {
        st.scanning = false;
        st.reason = SW2_SCAN_REASON_IDLE;
        st.deadline_us = 0;
    } else {
        const bool balanced = jc_left == jc_right;
        const bool satisfied =
            ((jc_left > 0 && jc_right > 0 && balanced) || (full_pads > 0 && balanced)) &&
            st.expected_startup_keys.empty();
        if (satisfied) {
            st.scanning = false;
            st.reason = SW2_SCAN_REASON_IDLE;
            st.deadline_us = 0;
        } else {
            st.scanning = true;
            st.reason = SW2_SCAN_REASON_STARTUP;
            st.deadline_us = SatAdd(now_us, kScanStartupTimeoutUs);
        }
    }
    core.PublishScanAtomics(st);
}

bool sw2_bridge_poll_scan_wanted(uint64_t now_us) {
    using namespace Sw2BridgeCore;
    auto& core = Core();
    std::lock_guard lock{core.scan_mutex};
    auto& st = core.scan;
    if (now_us > st.last_now_us) {
        st.last_now_us = now_us;
    }
    if (st.mode == SW2_SCAN_MODE_ALWAYS_SCAN) {
        if (st.reason == SW2_SCAN_REASON_ALWAYS) {
            st.scanning = true;
        }
        core.PublishScanAtomics(st);
        return st.scanning;
    }
    if (st.mode == SW2_SCAN_MODE_MANUAL) {
        core.PublishScanAtomics(st);
        return st.scanning;
    }
    if (st.scanning && st.deadline_us > 0 && now_us >= st.deadline_us) {
        st.scanning = false;
        st.reason = SW2_SCAN_REASON_IDLE;
        st.deadline_us = 0;
        st.missing_keys.clear();
        st.expected_startup_keys.clear();
    }
    core.PublishScanAtomics(st);
    return st.scanning;
}

void sw2_bridge_mark_intentional_sleep(uint32_t slot_index) {
    using namespace Sw2BridgeCore;
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& core = Core();
    const uint64_t key = core.slots[slot_index].device_key.load(std::memory_order_acquire);
    if (key == 0) {
        return;
    }
    std::lock_guard lock{core.scan_mutex};
    core.scan.intentional_sleep_keys.insert(key);
    core.scan.missing_keys.erase(key);
}

void sw2_bridge_reset_scanner_for_test(uint64_t now_us) {
    using namespace Sw2BridgeCore;
    auto& core = Core();
    std::lock_guard lock{core.scan_mutex};
    ScanStateDefaults(core.scan);
    core.scan.last_now_us = now_us;
    core.PublishScanAtomics(core.scan);
}

bool sw2_bridge_classify_winusb_dongle(uint16_t vendor_id, uint16_t product_id, char* out_reason,
                                       size_t out_reason_cap) {
    bool compatible = false;
    const char* reason = nullptr;
    if (vendor_id == 0x0A12 && product_id == 0x0001) {
        compatible = true;
        reason = "CSR8510 on-chip firmware dongle compatible with WinUSB HCI (133 Hz).";
    } else if (vendor_id == 0x8087) {
        reason = "Intel built-in Bluetooth requires Windows host firmware — use Standard WinRT.";
    } else if (vendor_id == 0x2357 && product_id == 0x0604) {
        reason = "TP-Link UB500 (Realtek) requires Windows host firmware — use Standard WinRT.";
    } else if (vendor_id == 0x0BDA) {
        reason = "Realtek Bluetooth requires Windows host firmware — use Standard WinRT.";
    } else if (vendor_id == 0x0E8D || vendor_id == 0x13D3) {
        reason = "MediaTek built-in Bluetooth requires Windows host firmware — use Standard WinRT.";
    } else if (vendor_id == 0x0CF3 || vendor_id == 0x0489) {
        reason = "Qualcomm/Atheros built-in Bluetooth requires Windows host firmware — use Standard WinRT.";
    } else if (vendor_id == 0x33FA && product_id == 0x0001) {
        reason = "Barrot brbtusb filter driver blocks WinUSB (Code 10) — use Standard WinRT.";
    } else {
        reason = "Unverified chipset for raw WinUSB HCI — use Standard WinRT.";
    }
    if (out_reason != nullptr && out_reason_cap > 0) {
        const size_t length = std::strlen(reason);
        const size_t count = std::min(length, out_reason_cap - 1);
        std::memcpy(out_reason, reason, count);
        out_reason[count] = '\0';
    }
    return compatible;
}

size_t sw2_bridge_build_le_create_conn_133hz(uint64_t peer_addr, bool random_addr, uint8_t* out_buf,
                                             size_t out_cap) {
    constexpr size_t kPktLen = 28;
    if (out_buf == nullptr || out_cap < kPktLen) {
        return 0;
    }
    out_buf[0] = 0x0D;
    out_buf[1] = 0x20;
    out_buf[2] = 25;
    out_buf[3] = 0x60;
    out_buf[4] = 0x00;
    out_buf[5] = 0x30;
    out_buf[6] = 0x00;
    out_buf[7] = 0x00;
    out_buf[8] = random_addr ? 1 : 0;
    for (size_t b = 0; b < 6; ++b) {
        out_buf[9 + b] = static_cast<uint8_t>((peer_addr >> (b * 8)) & 0xFF);
    }
    out_buf[15] = 0x00;
    out_buf[16] = 0x06;
    out_buf[17] = 0x00;
    out_buf[18] = 0x0C;
    out_buf[19] = 0x00;
    out_buf[20] = 0x00;
    out_buf[21] = 0x00;
    out_buf[22] = 0x90;
    out_buf[23] = 0x01;
    out_buf[24] = 0x00;
    out_buf[25] = 0x00;
    out_buf[26] = 0x00;
    out_buf[27] = 0x00;
    return kPktLen;
}

size_t sw2_bridge_build_sleep_command(uint8_t* out_buf, size_t out_cap) {
    constexpr size_t kPktLen = 9;
    if (out_buf == nullptr || out_cap < kPktLen) {
        return 0;
    }
    static constexpr std::array<uint8_t, kPktLen> kCommand{0x01, 0x91, 0x01, 0x06, 0x00,
                                                           0x01, 0x00, 0x00, 0x00};
    std::memcpy(out_buf, kCommand.data(), kPktLen);
    return kPktLen;
}

size_t sw2_bridge_build_charging_grip_enable_command(bool is_ble, uint8_t* out_buf,
                                                     size_t out_cap) {
    constexpr size_t kPktLen = 12;
    if (out_buf == nullptr || out_cap < kPktLen) {
        return 0;
    }
    const std::array<uint8_t, kPktLen> command{
        0x08, 0x91, static_cast<uint8_t>(is_ble ? 0x01 : 0x00), 0x02, 0x00, 0x04,
        0x00, 0x00, 0x01,                                    0x00, 0x00, 0x00};
    std::memcpy(out_buf, command.data(), kPktLen);
    return kPktLen;
}

}
