// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sw2_bridge_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>

namespace Sw2BridgeCore {

namespace {

float DecodeFreq10Bit(uint16_t code) {
    return 110.0f * std::exp2((static_cast<float>(code) - 333.0f) / 96.0f);
}

uint16_t EncodeFreq10Bit(float hz, uint16_t default_code) {
    if (!std::isfinite(hz) || hz <= 0.0f) {
        return default_code;
    }
    const float clamped = std::clamp(hz, 9.935f, 3500.0f);
    int32_t c = static_cast<int32_t>(96.0f * std::log2(clamped) - 318.01053f);
    if (c > 0x3FE) {
        return static_cast<uint16_t>(c > 0x3FF ? 0x3FF : c);
    }
    if (c < 0) {
        c = 0;
    }
    const uint16_t lo = static_cast<uint16_t>(c);
    const uint16_t hi = static_cast<uint16_t>(c + 1);
    if (std::fabs(DecodeFreq10Bit(hi) - clamped) < std::fabs(DecodeFreq10Bit(lo) - clamped)) {
        return hi;
    }
    return lo;
}

uint16_t EncodeAmp10Bit(float a) {
    if (!std::isfinite(a) || a <= 0.0f) {
        return 0;
    }
    if (a >= 1.0f) {
        return kMaxAmp;
    }
    const int32_t c = static_cast<int32_t>(a * 1023.0f);
    if (c > 0x3FE) {
        return kMaxAmp;
    }
    const float err_hi = std::fabs(static_cast<float>(c + 1) / 1023.0f - a);
    const float err_lo = std::fabs(static_cast<float>(c) / 1023.0f - a);
    if (err_hi < err_lo) {
        return static_cast<uint16_t>(c + 1);
    }
    return static_cast<uint16_t>(c);
}

float ShapeAmplitude(float a, int32_t nx2_mode, float gain, float weak_boost) {
    if (a <= kNoiseFloor) {
        return 0.0f;
    }
    const float base = nx2_mode == 2 ? std::min(3.5f * std::pow(a, 0.75f), 1.0f)
                                     : std::min(a, 1.0f);
    float boosted = base;
    if (weak_boost > 0.0f && base < 0.35f) {
        const float t = std::clamp((0.35f - base) / 0.35f, 0.0f, 1.0f);
        const float knee = t * t * (3.0f - 2.0f * t);
        const float lifted = 0.35f * std::pow(base / 0.35f, 0.55f);
        boosted = base + (lifted - base) * weak_boost * knee;
    }
    const float scaled = boosted * gain;
    if (gain > 1.0f && scaled > 0.85f) {
        return 0.85f + 0.15f * std::tanh((scaled - 0.85f) / 0.15f);
    }
    return std::clamp(scaled, 0.0f, 1.0f);
}

void WriteBlock0x70(uint8_t* dst, uint8_t packet_id, const std::array<HdRumble2Frame, 3>& slots) {
    bool active = false;
    for (const auto& slot : slots) {
        active = active || slot.IsActive();
    }
    dst[0] = static_cast<uint8_t>((active ? 0x50u : 0x10u) | (packet_id & 0x0Fu));
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto packed = slots[i].Pack();
        std::memcpy(dst + 1 + i * 5, packed.data(), packed.size());
    }
}

bool PreparePacketState(SlotRumbleState& state, bool active) {
    if (!active) {
        if (state.was_active && state.silence_remaining == 0) {
            state.silence_remaining = kSilenceBurst;
        }
        state.was_active = false;
        state.edge_pending = false;
        if (state.silence_remaining == 0) {
            return false;
        }
        state.silence_remaining -= 1;
        return true;
    }
    state.was_active = true;
    state.edge_pending = false;
    state.silence_remaining = 0;
    return true;
}

}

HdRumble2Frame EncodeHdRumble2FrameInternal(float low_amp, float low_freq, float high_amp,
                                            float high_freq, int32_t nx2_mode, float headroom,
                                            float user_gain, float weak_boost) {
    float la = std::isfinite(low_amp) ? std::max(low_amp, 0.0f) : 0.0f;
    float ha = std::isfinite(high_amp) ? std::max(high_amp, 0.0f) : 0.0f;
    if (la <= kNoiseFloor) {
        la = 0.0f;
    }
    if (ha <= kNoiseFloor) {
        ha = 0.0f;
    }
    const float gain = std::isfinite(user_gain) ? std::clamp(user_gain, 0.0f, 1.5f) : 1.0f;
    const float wb = std::isfinite(weak_boost) ? std::clamp(weak_boost, 0.0f, 1.0f) : 0.0f;
    la = ShapeAmplitude(la, nx2_mode, gain, wb);
    ha = ShapeAmplitude(ha, nx2_mode, gain, wb);

    const float eff_headroom = std::clamp(headroom, 0.1f, 1.0f);
    const float budget = kConsoleCap * eff_headroom;
    const float sum = la + ha;
    const float k = sum > 1.0f ? budget / sum : budget;
    la *= k;
    ha *= k;

    uint16_t lf_amp = EncodeAmp10Bit(la);
    uint16_t hf_amp = EncodeAmp10Bit(ha);
    const uint16_t max_total = headroom < 0.6f ? kJc2MaxSafeAmp : 1002;
    const uint32_t total = static_cast<uint32_t>(lf_amp) + static_cast<uint32_t>(hf_amp);
    if (total > max_total) {
        const float scale = static_cast<float>(max_total) / static_cast<float>(total);
        lf_amp = static_cast<uint16_t>(
            std::min<uint32_t>(static_cast<uint32_t>(std::floor(static_cast<float>(lf_amp) * scale)),
                               max_total));
        hf_amp = static_cast<uint16_t>(std::min<uint32_t>(
            static_cast<uint32_t>(std::floor(static_cast<float>(hf_amp) * scale)),
            max_total - lf_amp));
    }
    const uint16_t lf_freq =
        lf_amp > 0 ? EncodeFreq10Bit(low_freq, kDefaultLfFreq) : kDefaultLfFreq;
    const uint16_t hf_freq =
        hf_amp > 0 ? EncodeFreq10Bit(high_freq, kDefaultHfFreq) : kDefaultHfFreq;
    return HdRumble2Frame{lf_freq, lf_amp, hf_freq, hf_amp};
}

void ChannelDspState::Submit(float low_amp, float low_freq, float high_amp, float high_freq,
                             int32_t nx2_mode, float user_gain, float weak_boost, float headroom,
                             uint64_t now_us) {
    const auto frame = EncodeHdRumble2FrameInternal(low_amp, low_freq, high_amp, high_freq,
                                                    nx2_mode, headroom, user_gain, weak_boost);
    current_frame = frame;
    active = frame.IsActive();
    last_submit_us = now_us;
    const size_t idx = static_cast<size_t>(log_n) % kRumbleLogLen;
    log_t[idx] = now_us;
    log_f[idx] = frame;
    log_n = log_n + 1;
}

void ChannelDspState::ResetStop() {
    current_frame = HdRumble2Frame{};
    active = false;
    last_submit_us = 0;
    cur_now = HdRumble2Frame{};
    cur_next = log_n;
    cur_end = 0;
}

std::array<HdRumble2Frame, 3> ChannelDspState::Sample3Slots(uint64_t now_us) {
    if (active && last_submit_us > 0 &&
        SatSub(now_us, last_submit_us) >= kIdleWatchdogUs) {
        ResetStop();
        return {HdRumble2Frame{}, HdRumble2Frame{}, HdRumble2Frame{}};
    }
    if (!active && cur_next >= log_n && !cur_now.IsActive()) {
        return {HdRumble2Frame{}, HdRumble2Frame{}, HdRumble2Frame{}};
    }
    const uint64_t pkt_span = 3 * kRumbleSlotUs;
    const uint64_t want = SatSub(now_us, kRumbleLagUs + pkt_span);
    if (cur_end == 0 || SatAdd(cur_end, pkt_span) < want || cur_end > SatAdd(want, pkt_span)) {
        cur_end = want;
    }
    const uint64_t late = kRumbleBacklog * kRumbleSlotUs;
    std::array<HdRumble2Frame, 3> out{HdRumble2Frame{}, HdRumble2Frame{}, HdRumble2Frame{}};
    for (size_t slot_i = 0; slot_i < 3; ++slot_i) {
        cur_end = SatAdd(cur_end, kRumbleSlotUs);
        const uint64_t end = cur_end;
        if (cur_next > log_n) {
            cur_next = log_n;
        } else if (log_n - cur_next > kRumbleLogLen) {
            cur_next = log_n - kRumbleLogLen;
        }
        while (cur_next < log_n) {
            const size_t i = static_cast<size_t>(cur_next) % kRumbleLogLen;
            if (log_t[i] > end && log_n > 1) {
                if (cur_now.IsActive()) {
                    break;
                }
            }
            if (cur_next + 1 < log_n) {
                const size_t next_i = static_cast<size_t>(cur_next + 1) % kRumbleLogLen;
                if (SatAdd(log_t[next_i], late) < end) {
                    cur_next += 1;
                    continue;
                }
            }
            const auto cand = log_f[i];
            cur_next += 1;
            if (!(cand == cur_now)) {
                cur_now = cand;
                break;
            }
        }
        out[slot_i] = cur_now.IsActive() ? cur_now : (active ? current_frame : HdRumble2Frame{});
    }
    return out;
}

HdRumble2Frame ChannelDspState::Frame(uint64_t now_us) {
    if (active && last_submit_us > 0 &&
        SatSub(now_us, last_submit_us) >= kIdleWatchdogUs) {
        ResetStop();
        return HdRumble2Frame{};
    }
    return active ? current_frame : HdRumble2Frame{};
}

void SlotRumbleState::ResetDiagnostics() {
    last_pace_us = kBleTickPaceUs;
    packets_sent = 0;
    packets_dropped = 0;
    write_errors = 0;
    write_us_sum = 0;
    max_write_us = 0;
    neutral_interleaved = 0;
    max_input_gap_us = 0;
    first_tx_us = 0;
    last_tx_us = 0;
    first_raw_count = 0;
    first_raw_len = 0;
    for (auto& packet : first_raw_pkts) {
        packet.fill(0);
    }
}

bool SlotRumbleState::HasActiveChannel(uint32_t kind) const {
    switch (kind) {
    case SW2_KIND_JOYCON2_LEFT:
        return left.active;
    case SW2_KIND_JOYCON2_RIGHT:
        return right.active;
    default:
        return left.active || right.active;
    }
}

bool SubmitVibrationInternal(uint32_t slot_index, uint32_t side, float low_amp, float low_freq,
                             float high_amp, float high_freq, int32_t nx2_mode, float user_gain,
                             uint64_t now_us, bool is_test_call) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return false;
    }
    auto& core = Core();
    if (!is_test_call && core.test_mode_active.load(std::memory_order_acquire)) {
        return true;
    }
    auto& slot = core.slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return false;
    }
    const uint32_t kind = slot.kind.load(std::memory_order_acquire);
    const float headroom =
        (kind == SW2_KIND_JOYCON2_LEFT || kind == SW2_KIND_JOYCON2_RIGHT) ? kJc2Headroom
                                                                          : kPro2Headroom;
    const float weak_boost =
        BitsFloat(core.weak_boost_bits.load(std::memory_order_relaxed));
    std::lock_guard lock{slot.rumble_mutex};
    auto& r = slot.rumble;
    const bool was_active_before = r.HasActiveChannel(kind);
    switch (kind) {
    case SW2_KIND_JOYCON2_LEFT:
        if (side == SW2_RUMBLE_SIDE_RIGHT) {
            return true;
        }
        r.left.Submit(low_amp, low_freq, high_amp, high_freq, nx2_mode, user_gain, weak_boost,
                      headroom, now_us);
        break;
    case SW2_KIND_JOYCON2_RIGHT:
        if (side == SW2_RUMBLE_SIDE_LEFT) {
            return true;
        }
        r.right.Submit(low_amp, low_freq, high_amp, high_freq, nx2_mode, user_gain, weak_boost,
                       headroom, now_us);
        break;
    default:
        if (side == SW2_RUMBLE_SIDE_BOTH || side == SW2_RUMBLE_SIDE_LEFT) {
            r.left.Submit(low_amp, low_freq, high_amp, high_freq, nx2_mode, user_gain, weak_boost,
                          headroom, now_us);
        }
        if (side == SW2_RUMBLE_SIDE_BOTH || side == SW2_RUMBLE_SIDE_RIGHT) {
            r.right.Submit(low_amp, low_freq, high_amp, high_freq, nx2_mode, user_gain, weak_boost,
                           headroom, now_us);
        }
        break;
    }
    const bool is_active_now = r.HasActiveChannel(kind);
    if (is_active_now) {
        if (!was_active_before) {
            r.edge_pending = true;
        }
        r.silence_remaining = 0;
    } else if (was_active_before || r.was_active) {
        r.silence_remaining = kSilenceBurst;
        r.edge_pending = false;
    }
    return true;
}

}

extern "C" {

bool sw2_bridge_submit_vibration_noop(uint32_t slot_index, uint32_t side, float low_amp,
                                      float low_freq, float high_amp, float high_freq,
                                      int32_t nx2_mode, uint64_t now_us) {
    return Sw2BridgeCore::SubmitVibrationInternal(slot_index, side, low_amp, low_freq, high_amp,
                                                  high_freq, nx2_mode, 1.0f, now_us, false);
}

bool sw2_bridge_submit_vibration(uint32_t slot_index, uint32_t side, float low_amp, float low_freq,
                                 float high_amp, float high_freq, int32_t nx2_mode,
                                 float user_gain, uint64_t now_us) {
    return Sw2BridgeCore::SubmitVibrationInternal(slot_index, side, low_amp, low_freq, high_amp,
                                                  high_freq, nx2_mode, user_gain, now_us, false);
}

void sw2_bridge_set_test_mode(bool active) {
    Sw2BridgeCore::Core().test_mode_active.store(active, std::memory_order_release);
}

bool sw2_bridge_submit_test_vibration(uint32_t slot_index, uint32_t side, float low_amp,
                                      float low_freq, float high_amp, float high_freq,
                                      int32_t nx2_mode, float user_gain, uint64_t now_us) {
    return Sw2BridgeCore::SubmitVibrationInternal(slot_index, side, low_amp, low_freq, high_amp,
                                                  high_freq, nx2_mode, user_gain, now_us, true);
}

void sw2_bridge_stop_all_vibration(uint64_t now_us) {
    (void)now_us;
    auto& slots = Sw2BridgeCore::Core().slots;
    for (auto& slot : slots) {
        if (!slot.occupied.load(std::memory_order_acquire)) {
            continue;
        }
        std::lock_guard lock{slot.rumble_mutex};
        auto& r = slot.rumble;
        const bool had_active =
            r.was_active || r.left.active || r.right.active || r.silence_remaining > 0;
        r.left.ResetStop();
        r.right.ResetStop();
        r.edge_pending = false;
        if (had_active) {
            r.silence_remaining = Sw2BridgeCore::kSilenceBurst;
        }
    }
}

bool sw2_bridge_has_rumble_work(uint32_t slot_index, bool* out_is_priority) {
    using namespace Sw2BridgeCore;
    if (slot_index >= SW2_MAX_SLOTS) {
        return false;
    }
    auto& slot = Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return false;
    }
    const uint32_t kind = slot.kind.load(std::memory_order_acquire);
    if (kind == SW2_KIND_NSO_GAMECUBE) {
        return false;
    }
    bool priority = false;
    bool has_work = false;
    {
        std::lock_guard lock{slot.rumble_mutex};
        const auto& r = slot.rumble;
        const bool active = r.HasActiveChannel(kind);
        const bool has_stop = !active && (r.was_active || r.silence_remaining > 0);
        has_work = active || has_stop;
        priority = has_stop || r.edge_pending;
    }
    if (out_is_priority != nullptr) {
        *out_is_priority = priority;
    }
    return has_work;
}

size_t sw2_bridge_build_rumble_packet(uint32_t slot_index, uint64_t now_us, uint8_t* out_buf,
                                      size_t out_cap, bool* out_is_active, bool* out_is_neutral) {
    using namespace Sw2BridgeCore;
    if (slot_index >= SW2_MAX_SLOTS || out_buf == nullptr) {
        return 0;
    }
    auto& slot = Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return 0;
    }
    const uint32_t kind = slot.kind.load(std::memory_order_acquire);
    const uint32_t transport = slot.transport.load(std::memory_order_acquire);
    if (kind == SW2_KIND_NSO_GAMECUBE) {
        return 0;
    }
    bool is_active = false;
    size_t packet_len = 0;
    {
        std::lock_guard lock{slot.rumble_mutex};
        auto& r = slot.rumble;
        if (kind == SW2_KIND_JOYCON2_LEFT || kind == SW2_KIND_JOYCON2_RIGHT) {
            if (out_cap < SW2_BLE_JC2_RUMBLE_SIZE) {
                return 0;
            }
            auto& channel = kind == SW2_KIND_JOYCON2_LEFT ? r.left : r.right;
            const auto slots = channel.Sample3Slots(now_us);
            is_active = false;
            for (const auto& frame : slots) {
                if (frame.IsActive()) {
                    is_active = true;
                    break;
                }
            }
            if (!PreparePacketState(r, is_active)) {
                return 0;
            }
            const uint8_t pid = r.packet_id;
            r.packet_id = static_cast<uint8_t>((r.packet_id + 1) & 0x0Fu);
            std::memset(out_buf, 0, SW2_BLE_JC2_RUMBLE_SIZE);
            out_buf[0] = 0x00;
            WriteBlock0x70(out_buf + 1, pid, slots);
            packet_len = SW2_BLE_JC2_RUMBLE_SIZE;
        } else if (transport == SW2_TRANSPORT_USB) {
            if (out_cap < SW2_USB_PRO2_RUMBLE_SIZE) {
                return 0;
            }
            const auto lf = r.left.Frame(now_us);
            const auto rf = r.right.Frame(now_us);
            is_active = lf.IsActive() || rf.IsActive();
            if (!PreparePacketState(r, is_active)) {
                return 0;
            }
            const uint8_t pid = r.packet_id;
            r.packet_id = static_cast<uint8_t>((r.packet_id + 1) & 0x0Fu);
            std::memset(out_buf, 0, SW2_USB_PRO2_RUMBLE_SIZE);
            out_buf[0] = 0x02;
            WriteBlock0x70(out_buf + 1, pid, {lf, lf, lf});
            WriteBlock0x70(out_buf + 17, pid, {rf, rf, rf});
            packet_len = SW2_USB_PRO2_RUMBLE_SIZE;
        } else {
            if (out_cap < SW2_BLE_PRO2_RUMBLE_SIZE) {
                return 0;
            }
            const auto l_slots = r.left.Sample3Slots(now_us);
            const auto r_slots = r.right.Sample3Slots(now_us);
            is_active = false;
            for (const auto& frame : l_slots) {
                if (frame.IsActive()) {
                    is_active = true;
                    break;
                }
            }
            if (!is_active) {
                for (const auto& frame : r_slots) {
                    if (frame.IsActive()) {
                        is_active = true;
                        break;
                    }
                }
            }
            if (!PreparePacketState(r, is_active)) {
                return 0;
            }
            const uint8_t pid = r.packet_id;
            r.packet_id = static_cast<uint8_t>((r.packet_id + 1) & 0x0Fu);
            std::memset(out_buf, 0, SW2_BLE_PRO2_RUMBLE_SIZE);
            out_buf[0] = 0x00;
            WriteBlock0x70(out_buf + 1, pid, l_slots);
            WriteBlock0x70(out_buf + 17, pid, r_slots);
            packet_len = SW2_BLE_PRO2_RUMBLE_SIZE;
        }
    }
    if (out_is_active != nullptr) {
        *out_is_active = is_active;
    }
    if (out_is_neutral != nullptr) {
        *out_is_neutral = !is_active;
    }
    return packet_len;
}

uint32_t sw2_bridge_ble_joycon2_count(void) {
    const auto& slots = Sw2BridgeCore::Core().slots;
    uint32_t count = 0;
    for (const auto& slot : slots) {
        if (!slot.occupied.load(std::memory_order_acquire) ||
            slot.transport.load(std::memory_order_acquire) != SW2_TRANSPORT_BLE) {
            continue;
        }
        const uint32_t kind = slot.kind.load(std::memory_order_acquire);
        if (kind == SW2_KIND_JOYCON2_LEFT || kind == SW2_KIND_JOYCON2_RIGHT) {
            count += 1;
        }
    }
    return count;
}

uint32_t sw2_bridge_recommended_ble_pace_us(uint32_t slot_index, uint64_t now_us) {
    (void)now_us;
    uint32_t pace = Sw2BridgeCore::kBleTickPaceUs;
    if (slot_index >= SW2_MAX_SLOTS) {
        return pace;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return pace;
    }
    {
        std::lock_guard lock{slot.writer_mutex};
        if (slot.writer.snapshot.transport == SW2_TRANSPORT_BLE_WINUSB_HCI) {
            pace = Sw2BridgeCore::kBleWinUsbHciPaceUs;
        }
    }
    {
        std::lock_guard lock{slot.rumble_mutex};
        slot.rumble.last_pace_us = pace;
    }
    return pace;
}

void sw2_bridge_set_rumble_uuid(uint32_t slot_index, const char* uuid_utf8) {
    if (slot_index >= SW2_MAX_SLOTS || uuid_utf8 == nullptr) {
        return;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    std::lock_guard lock{slot.rumble_mutex};
    slot.rumble.rumble_uuid.fill(0);
    const size_t length = std::strlen(uuid_utf8);
    const size_t count = std::min(length, static_cast<size_t>(SW2_DIAG_UUID_LEN - 1));
    std::memcpy(slot.rumble.rumble_uuid.data(), uuid_utf8, count);
}

void sw2_bridge_record_rumble_tx(uint32_t slot_index, bool ok, uint64_t write_us,
                                 const uint8_t* pkt, size_t len, bool is_neutral) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    std::lock_guard lock{slot.rumble_mutex};
    auto& r = slot.rumble;
    if (ok) {
        r.packets_sent += 1;
        r.write_us_sum += write_us;
        if (write_us > r.max_write_us) {
            r.max_write_us = write_us;
        }
    } else {
        r.write_errors += 1;
    }
    if (is_neutral && r.was_active) {
        r.neutral_interleaved += 1;
    }
    if (pkt != nullptr && len > 0 && r.first_raw_count < SW2_DIAG_RAW_PKT_COUNT) {
        const size_t copy_len = std::min<size_t>(len, SW2_USB_PRO2_RUMBLE_SIZE);
        const size_t slot_i = r.first_raw_count;
        r.first_raw_pkts[slot_i].fill(0);
        std::memcpy(r.first_raw_pkts[slot_i].data(), pkt, copy_len);
        r.first_raw_len = static_cast<uint8_t>(copy_len);
        r.first_raw_count += 1;
    }
    const uint64_t now = slot.last_report_us.load(std::memory_order_acquire);
    if (r.first_tx_us == 0) {
        r.first_tx_us = now;
    }
    r.last_tx_us = now;
}

void sw2_bridge_record_rumble_drop(uint32_t slot_index) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    std::lock_guard lock{slot.rumble_mutex};
    slot.rumble.packets_dropped += 1;
}

void sw2_bridge_reset_rumble_diagnostics(uint32_t slot_index) {
    if (slot_index >= SW2_MAX_SLOTS) {
        return;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    slot.max_input_gap_us.store(0, std::memory_order_release);
    slot.burst_count.store(0, std::memory_order_release);
    std::lock_guard lock{slot.rumble_mutex};
    slot.rumble.ResetDiagnostics();
}

bool sw2_bridge_get_rumble_diagnostics(uint32_t slot_index, Sw2RumbleDiagnostics* out_diag) {
    if (slot_index >= SW2_MAX_SLOTS || out_diag == nullptr) {
        return false;
    }
    auto& slot = Sw2BridgeCore::Core().slots[slot_index];
    if (!slot.occupied.load(std::memory_order_acquire)) {
        return false;
    }
    std::lock_guard lock{slot.rumble_mutex};
    const auto& r = slot.rumble;
    Sw2RumbleDiagnostics diag = Sw2BridgeCore::DefaultDiagnostics();
    diag.packets_sent = r.packets_sent;
    diag.packets_dropped = r.packets_dropped;
    diag.packets_dedup_skipped = 0;
    diag.packets_rx_paused = 0;
    diag.write_errors = r.write_errors;
    diag.avg_write_us = r.packets_sent > 0 ? r.write_us_sum / r.packets_sent : 0;
    diag.max_write_us = r.max_write_us;
    diag.neutral_interleaved = r.neutral_interleaved;
    diag.last_input_gap_us = slot.last_input_gap_us.load(std::memory_order_acquire);
    diag.max_input_gap_us = std::max(
        r.max_input_gap_us, slot.max_input_gap_us.load(std::memory_order_acquire));
    diag.burst_count = slot.burst_count.load(std::memory_order_acquire);
    diag.ci_ms = Sw2BridgeCore::BitsFloat(slot.ci_ms_bits.load(std::memory_order_acquire));
    diag.polling_hz =
        Sw2BridgeCore::BitsFloat(slot.polling_hz_bits.load(std::memory_order_acquire));
    diag.pace_us = r.last_pace_us;
    diag.conn_latency = slot.conn_latency.load(std::memory_order_acquire);
    diag.last_packet_id = r.packet_id;
    diag.health_state = SW2_BLE_HEALTH_NORMAL;
    diag.effective_hz = r.last_pace_us > 0
                            ? 1'000'000.0f / static_cast<float>(r.last_pace_us)
                            : 62.5f;
    diag.first_raw_count = r.first_raw_count;
    diag.first_raw_len = r.first_raw_len;
    for (size_t i = 0; i < SW2_DIAG_RAW_PKT_COUNT; ++i) {
        std::memcpy(diag.first_raw_pkts[i], r.first_raw_pkts[i].data(),
                    SW2_USB_PRO2_RUMBLE_SIZE);
    }
    std::memcpy(diag.rumble_uuid, r.rumble_uuid.data(), SW2_DIAG_UUID_LEN);
    *out_diag = diag;
    return true;
}

void sw2_bridge_set_rumble_weak_boost(float weak_boost_0_to_1) {
    const float clamped = std::isfinite(weak_boost_0_to_1)
                              ? std::clamp(weak_boost_0_to_1, 0.0f, 1.0f)
                              : 0.0f;
    Sw2BridgeCore::Core().weak_boost_bits.store(Sw2BridgeCore::FloatBits(clamped),
                                                std::memory_order_release);
}

float sw2_bridge_get_rumble_weak_boost(void) {
    return Sw2BridgeCore::BitsFloat(
        Sw2BridgeCore::Core().weak_boost_bits.load(std::memory_order_acquire));
}

void sw2_bridge_encode_hd_rumble2_frame(float low_amp, float low_freq, float high_amp,
                                        float high_freq, int32_t nx2_mode, float headroom,
                                        uint8_t out_frame5[5]) {
    if (out_frame5 == nullptr) {
        return;
    }
    const auto frame = Sw2BridgeCore::EncodeHdRumble2FrameInternal(
        low_amp, low_freq, high_amp, high_freq, nx2_mode, headroom, 1.0f, 0.0f);
    const auto packed = frame.Pack();
    std::memcpy(out_frame5, packed.data(), packed.size());
}

void sw2_bridge_encode_hd_rumble2_frame_ex(float low_amp, float low_freq, float high_amp,
                                           float high_freq, int32_t nx2_mode, float headroom,
                                           float user_gain, float weak_boost,
                                           uint8_t out_frame5[5]) {
    if (out_frame5 == nullptr) {
        return;
    }
    const auto frame = Sw2BridgeCore::EncodeHdRumble2FrameInternal(
        low_amp, low_freq, high_amp, high_freq, nx2_mode, headroom, user_gain, weak_boost);
    const auto packed = frame.Pack();
    std::memcpy(out_frame5, packed.data(), packed.size());
}

}
