// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "sw2_input_bridge.h"

namespace Sw2BridgeCore {

constexpr uint16_t kDefaultLfFreq = 385;
constexpr uint16_t kDefaultHfFreq = 481;
constexpr uint16_t kMaxAmp = 1023;
constexpr float kNoiseFloor = 0.001f;
constexpr float kConsoleCap = 0.98f;
constexpr uint16_t kJc2MaxSafeAmp = 450;
constexpr float kJc2Headroom = 450.0f / (1023.0f * kConsoleCap);
constexpr float kPro2Headroom = 1.0f;
constexpr uint8_t kSilenceBurst = 3;
constexpr uint32_t kBleTickPaceUs = 15000;
constexpr uint64_t kBleBurstGapUs = 35000;
constexpr uint64_t kRumbleSlotUs = 5000;
constexpr uint64_t kRumbleBacklog = 5;
constexpr size_t kRumbleLogLen = 64;
constexpr uint64_t kRumbleLagUs = 10000;
constexpr uint64_t kIdleWatchdogUs = 1000000;
constexpr float kAccelLsbPerG = 4096.0f;
constexpr float kGyroLsbPerDpsPro = 14.285714f;
constexpr float kGyroLsbPerDpsJoycon = 16.384f;
constexpr uint16_t kSurfaceMaxThreshold = 1000;
constexpr uint32_t kBleWinUsbHciPaceUs = 8000;
constexpr uint64_t kScanStartupTimeoutUs = 45000000;
constexpr uint64_t kScanRecoveryTimeoutUs = 45000000;
constexpr uint64_t kScanManualDefaultUs = 45000000;
constexpr uint64_t kScanPairIdleTimeoutUs = 45000000;

inline uint32_t FloatBits(float value) {
    return std::bit_cast<uint32_t>(value);
}

inline float BitsFloat(uint32_t bits) {
    return std::bit_cast<float>(bits);
}

inline uint64_t SatSub(uint64_t a, uint64_t b) {
    return a > b ? a - b : 0;
}

inline uint64_t SatAdd(uint64_t a, uint64_t b) {
    return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

Sw2StickCal DefaultStickCal();
Sw2ControllerSnapshot DefaultSnapshot();
Sw2RumbleDiagnostics DefaultDiagnostics();

struct HdRumble2Frame {
    uint16_t lf_freq{kDefaultLfFreq};
    uint16_t lf_amp{0};
    uint16_t hf_freq{kDefaultHfFreq};
    uint16_t hf_amp{0};

    bool IsActive() const {
        return lf_amp > 0 || hf_amp > 0;
    }

    std::array<uint8_t, 5> Pack() const;
    bool operator==(const HdRumble2Frame& other) const {
        return lf_freq == other.lf_freq && lf_amp == other.lf_amp &&
               hf_freq == other.hf_freq && hf_amp == other.hf_amp;
    }
};

HdRumble2Frame EncodeHdRumble2FrameInternal(float low_amp, float low_freq, float high_amp,
                                            float high_freq, int32_t nx2_mode, float headroom,
                                            float user_gain, float weak_boost);

struct DynamicStickState {
    float center_x{2048.0f};
    float center_y{2048.0f};
    float min_x{600.0f};
    float max_x{3496.0f};
    float min_y{600.0f};
    float max_y{3496.0f};
    uint32_t auto_center_samples{0};
    float auto_sum_x{0.0f};
    float auto_sum_y{0.0f};
    bool center_captured{false};
    uint16_t last_good_x{2048};
    uint16_t last_good_y{2048};
    bool has_last_good{false};

    static DynamicStickState FromCal(const Sw2StickCal& cal);
    void RequestRecenter();
    void Normalize(uint16_t raw_x, uint16_t raw_y, float deadzone_percent, float& out_x,
                   float& out_y, bool& out_junk_guarded);
    void NormalizeClean(uint16_t raw_x, uint16_t raw_y, float deadzone_percent, float& out_x,
                        float& out_y) const;
};

struct SlotWriterState {
    Sw2ControllerSnapshot snapshot{};
    DynamicStickState left_stick{};
    DynamicStickState right_stick{};
    uint64_t prev_report_us{0};
    std::deque<uint64_t> rx_window_us{};
    bool mouse_seen{false};
    int16_t prev_mouse_x{0};
    int16_t prev_mouse_y{0};

    SlotWriterState();
};

struct ChannelDspState {
    HdRumble2Frame current_frame{};
    bool active{false};
    uint64_t last_submit_us{0};
    std::array<uint64_t, kRumbleLogLen> log_t{};
    std::array<HdRumble2Frame, kRumbleLogLen> log_f{};
    uint64_t log_n{0};
    uint64_t cur_next{0};
    uint64_t cur_end{0};
    HdRumble2Frame cur_now{};

    void Submit(float low_amp, float low_freq, float high_amp, float high_freq, int32_t nx2_mode,
                float user_gain, float weak_boost, float headroom, uint64_t now_us);
    void ResetStop();
    std::array<HdRumble2Frame, 3> Sample3Slots(uint64_t now_us);
    HdRumble2Frame Frame(uint64_t now_us);
};

struct SlotRumbleState {
    ChannelDspState left{};
    ChannelDspState right{};
    uint8_t packet_id{0};
    uint8_t silence_remaining{0};
    bool was_active{false};
    bool edge_pending{false};
    uint32_t last_pace_us{kBleTickPaceUs};
    uint64_t packets_sent{0};
    uint64_t packets_dropped{0};
    uint64_t write_errors{0};
    uint64_t write_us_sum{0};
    uint64_t max_write_us{0};
    uint64_t neutral_interleaved{0};
    uint64_t max_input_gap_us{0};
    uint64_t first_tx_us{0};
    uint64_t last_tx_us{0};
    uint8_t first_raw_count{0};
    uint8_t first_raw_len{0};
    std::array<std::array<uint8_t, SW2_USB_PRO2_RUMBLE_SIZE>, SW2_DIAG_RAW_PKT_COUNT>
        first_raw_pkts{};
    std::array<char, SW2_DIAG_UUID_LEN> rumble_uuid{};

    void ResetDiagnostics();
    bool HasActiveChannel(uint32_t kind) const;
};

struct ControllerSlot {
    std::atomic<bool> occupied{false};
    std::atomic<uint64_t> device_key{0};
    std::atomic<uint32_t> kind{SW2_KIND_UNKNOWN};
    std::atomic<uint32_t> transport{SW2_TRANSPORT_NONE};
    std::atomic<uint32_t> deadzone_bits{FloatBits(5.0f)};
    std::atomic<uint32_t> ci_ms_bits{FloatBits(15.0f)};
    std::atomic<uint32_t> polling_hz_bits{FloatBits(0.0f)};
    std::atomic<uint16_t> conn_latency{0};
    std::atomic<uint64_t> last_input_gap_us{0};
    std::atomic<uint64_t> max_input_gap_us{0};
    std::atomic<uint64_t> burst_count{0};
    std::atomic<uint64_t> last_report_us{0};
    std::atomic<uint64_t> rx_seq{0};
    std::mutex writer_mutex;
    SlotWriterState writer{};
    std::mutex rumble_mutex;
    SlotRumbleState rumble{};
};

struct ScanState {
    uint32_t mode{SW2_SCAN_MODE_AUTO_STOP};
    bool scanning{false};
    uint32_t reason{SW2_SCAN_REASON_IDLE};
    uint64_t deadline_us{0};
    uint64_t last_now_us{0};
    uint32_t manual_start_ble_count{0};
    std::unordered_set<uint64_t> expected_startup_keys{};
    std::unordered_set<uint64_t> missing_keys{};
    std::unordered_set<uint64_t> intentional_sleep_keys{};
};

struct BridgeCore {
    std::array<ControllerSlot, SW2_MAX_SLOTS> slots{};
    std::mutex reg_lock;
    mutable std::mutex storage_dir_mutex;
    std::optional<std::string> storage_dir{};
    mutable std::mutex player_hints_mutex;
    std::unordered_map<uint64_t, uint8_t> player_hints{};
    std::atomic<bool> test_mode_active{false};
    std::atomic<uint32_t> weak_boost_bits{FloatBits(0.0f)};
    std::mutex scan_mutex;
    ScanState scan{};
    std::atomic<bool> is_scanning_atomic{false};
    std::atomic<uint32_t> scan_reason_atomic{SW2_SCAN_REASON_IDLE};
    std::atomic<uint32_t> scan_mode_atomic{SW2_SCAN_MODE_AUTO_STOP};
    std::atomic<uint64_t> scan_deadline_us_atomic{0};

    std::tuple<uint32_t, uint32_t, uint32_t, uint32_t> BleConnectedBreakdown() const;
    void PublishScanAtomics(const ScanState& state);
    void OnBleConnected(uint64_t device_key);
    void OnBleDisconnected(uint64_t device_key);
    std::optional<std::string> HintsPath() const;
    void LoadHintsFromDisk();
    void SaveHintsToDisk() const;
    uint8_t GetHint(uint64_t key);
    void SetHint(uint64_t key, uint8_t slot);
};

BridgeCore& Core();
uint8_t BatteryMvToPercent(uint16_t mv);
uint32_t Pro2Report09ButtonsToCanonical(uint8_t b0, uint8_t b1, uint8_t b2);
uint32_t GameCubeReport0aButtonsToCanonical(uint8_t b0, uint8_t b1, uint8_t b2);
bool SubmitVibrationInternal(uint32_t slot_index, uint32_t side, float low_amp, float low_freq,
                             float high_amp, float high_freq, int32_t nx2_mode, float user_gain,
                             uint64_t now_us, bool is_test_call);

}
