// SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input_common/drivers/switch2_native.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <fmt/format.h>

#include "common/fs/path_util.h"
#include "common/galaxy_mouse.h"
#include "common/joycon2_mouse.h"
#include "common/logging.h"
#include "input_common/drivers/raw_mouse_win.h"
#include "common/param_package.h"
#include "common/settings.h"
#include "common/thread.h"
#include "sw2_bridge_runtime.h"
#include "sw2_input_bridge.h"

namespace InputCommon {
namespace {

std::mutex g_sw2_instance_mutex;
Switch2Native* g_sw2_instance{nullptr};

void Sw2BridgeLogSink(int level, const char* message) {
    if (message == nullptr) {
        return;
    }
    switch (level) {
    case SW2_LOG_LEVEL_ERROR:
        LOG_ERROR(Input, "{}", message);
        break;
    case SW2_LOG_LEVEL_WARNING:
        LOG_WARNING(Input, "{}", message);
        break;
    default:
        LOG_INFO(Input, "{}", message);
        break;
    }
}

enum Sw2BtnId : int {
    BtnY = 0,
    BtnX = 1,
    BtnB = 2,
    BtnA = 3,
    BtnSR_R = 4,
    BtnSL_R = 5,
    BtnR = 6,
    BtnZR = 7,
    BtnMinus = 8,
    BtnPlus = 9,
    BtnStickR = 10,
    BtnStickL = 11,
    BtnHome = 12,
    BtnCapture = 13,
    BtnC = 14,
    BtnDown = 15,
    BtnUp = 16,
    BtnRight = 17,
    BtnLeft = 18,
    BtnSR_L = 19,
    BtnSL_L = 20,
    BtnL = 21,
    BtnZL = 22,
    BtnGR = 23,
    BtnGL = 24,
};

enum Sw2AxisId : int {
    AxisLeftX = 0,
    AxisLeftY = 1,
    AxisRightX = 2,
    AxisRightY = 3,
    AxisTriggerL = 4,
    AxisTriggerR = 5,
};

struct ButtonBitEntry {
    int id;
    std::uint32_t mask;
};

constexpr std::array<ButtonBitEntry, 25> kButtonBits{{
    {BtnY, SW2_BTN_Y},
    {BtnX, SW2_BTN_X},
    {BtnB, SW2_BTN_B},
    {BtnA, SW2_BTN_A},
    {BtnSR_R, SW2_BTN_SR_R},
    {BtnSL_R, SW2_BTN_SL_R},
    {BtnR, SW2_BTN_R},
    {BtnZR, SW2_BTN_ZR},
    {BtnMinus, SW2_BTN_MINUS},
    {BtnPlus, SW2_BTN_PLUS},
    {BtnStickR, SW2_BTN_R_STICK},
    {BtnStickL, SW2_BTN_L_STICK},
    {BtnHome, SW2_BTN_HOME},
    {BtnCapture, SW2_BTN_CAPTURE},
    {BtnC, SW2_BTN_C},
    {BtnDown, SW2_BTN_DOWN},
    {BtnUp, SW2_BTN_UP},
    {BtnRight, SW2_BTN_RIGHT},
    {BtnLeft, SW2_BTN_LEFT},
    {BtnSR_L, SW2_BTN_SR_L},
    {BtnSL_L, SW2_BTN_SL_L},
    {BtnL, SW2_BTN_L},
    {BtnZL, SW2_BTN_ZL},
    {BtnGR, SW2_BTN_GR},
    {BtnGL, SW2_BTN_GL},
}};

std::uint64_t SteadyNowUs() noexcept {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

Common::Input::BatteryLevel BatteryFromPercent(std::uint8_t pct, std::uint8_t charging) noexcept {
    if (charging != 0) {
        return Common::Input::BatteryLevel::Charging;
    }
    if (pct >= 80) {
        return Common::Input::BatteryLevel::Full;
    }
    if (pct >= 50) {
        return Common::Input::BatteryLevel::Medium;
    }
    if (pct >= 25) {
        return Common::Input::BatteryLevel::Low;
    }
    if (pct >= 10) {
        return Common::Input::BatteryLevel::Critical;
    }
    return Common::Input::BatteryLevel::Empty;
}

std::string FormatRawHex(const std::uint8_t* data, std::size_t len) {
    if (!data || len == 0) {
        return "none";
    }
    const std::size_t n = (std::min)(len, static_cast<std::size_t>(17));
    std::string out;
    out.reserve(n * 3);
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        char buf[4]{};
        std::snprintf(buf, sizeof(buf), "%02x", static_cast<unsigned>(data[i]));
        out.append(buf);
    }
    return out;
}

std::string FormatDiagLine(const char* label, std::uint32_t slot, int sw2_gain_pct,
                           const Sw2RumbleDiagnostics& d) {
    const std::string raw0 = d.first_raw_count >= 1
                                 ? FormatRawHex(d.first_raw_pkts[0], d.first_raw_len)
                                 : "none";
    const std::string raw1 = d.first_raw_count >= 2
                                 ? FormatRawHex(d.first_raw_pkts[1], d.first_raw_len)
                                 : "none";
    const std::string raw2 = d.first_raw_count >= 3
                                 ? FormatRawHex(d.first_raw_pkts[2], d.first_raw_len)
                                 : "none";
    return fmt::format(
        "{}(slot={}): sw2_gain={}% uuid={} ci={:.2f}ms lat={} hz={:.1f} pace={}us sent={} "
        "drop={} err={} avg_write_us={} max_write_us={} max_gap_ms={:.1f} burst_count={} "
        "neutral_interleaved={} raw0=[{}] raw1=[{}] raw2=[{}]",
        label, slot, sw2_gain_pct, d.rumble_uuid[0] != '\0' ? d.rumble_uuid : "none", d.ci_ms,
        d.conn_latency, d.polling_hz, d.pace_us, d.packets_sent, d.packets_dropped,
        d.write_errors, d.avg_write_us, d.max_write_us,
        static_cast<double>(d.max_input_gap_us) / 1000.0, d.burst_count, d.neutral_interleaved,
        raw0, raw1, raw2);
}

const char* TestKindName(Sw2RumbleTestKind kind) noexcept {
    switch (kind) {
    case Sw2RumbleTestKind::LeftSweep:
        return "Test Left";
    case Sw2RumbleTestKind::RightSweep:
        return "Test Right";
    case Sw2RumbleTestKind::Pro2Sweep:
        return "Test Pro 2";
    case Sw2RumbleTestKind::BothSyncSweep:
        return "Test Both (Sync)";
    case Sw2RumbleTestKind::Chime1Up:
        return "Test 1-Up Chime";
    case Sw2RumbleTestKind::ChimeCoin:
        return "Test Coin Chime";
    case Sw2RumbleTestKind::Checkup5Part:
        return "5-Part Rumble Check";
    }
    return "Test Switch 2";
}

}

bool IsSwitch2NativeConnected() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->HasConnectedController();
}

std::string GetSwitch2NativeStatusSummary() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (!g_sw2_instance) {
        return {};
    }
    return g_sw2_instance->GetStatusSummary();
}

std::vector<Sw2DeviceInfo> GetSwitch2DeviceInfos() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (!g_sw2_instance) {
        return {};
    }
    return g_sw2_instance->GetDeviceInfos();
}

void TriggerSwitch2ActiveScan(std::uint32_t duration_ms) {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->TriggerActiveScan(duration_ms);
    }
}

void StopSwitch2ActiveScan() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->StopScan();
    }
}

bool IsSwitch2Scanning() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->IsScanning();
}

std::uint32_t GetSwitch2ScanReason() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr ? g_sw2_instance->GetScanReason() : SW2_SCAN_REASON_IDLE;
}

std::uint32_t GetSwitch2ScanRemainingMs() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr ? g_sw2_instance->GetScanRemainingMs() : 0u;
}

bool IsSwitch2AdapterAvailable() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance == nullptr || g_sw2_instance->IsAdapterAvailable();
}

bool HasSwitch2StaleOsPairing() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->HasStaleOsPairing();
}

bool RunSwitch2RumbleTest(Sw2RumbleTestKind kind) {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->StartRumbleTest(kind);
}

bool StartSwitch2FinderTap(std::uint32_t slot) {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->StartFinderMode(slot, Sw2FinderMode::Tap);
}

bool StartSwitch2FinderHold(std::uint32_t slot) {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->StartFinderMode(slot, Sw2FinderMode::Hold);
}

bool StartSwitch2FinderRing(std::uint32_t slot, std::uint32_t duration_ms) {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr &&
           g_sw2_instance->StartFinderMode(slot, Sw2FinderMode::Ring, duration_ms);
}

void StopSwitch2Finder() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->StopFinder();
    }
}

bool IsSwitch2FinderActive() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr && g_sw2_instance->IsFinderActive();
}

std::uint32_t GetSwitch2FinderTargetSlot() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    return g_sw2_instance != nullptr ? g_sw2_instance->GetFinderTargetSlot() : 0u;
}

void StopSwitch2RumbleAll() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->StopAllRumble();
    }
}

void SleepSwitch2Controllers() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->SleepAll();
    }
}

std::string GetSwitch2DiagnosticsText() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (!g_sw2_instance) {
        return "Switch 2 native driver not initialized.";
    }
    return g_sw2_instance->GetDiagnosticsText();
}

void StartSwitch2GyroCalibration() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->BeginGyroCalibration();
    }
}

void StartSwitch2MagCalibration() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->BeginMagCalibration();
    }
}

std::string GetSwitch2CalibrationStatus() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (!g_sw2_instance) {
        return "Idle";
    }
    return g_sw2_instance->GetCalibrationStatus();
}

void ApplySwitch2LiveSettings() {
    std::scoped_lock lk{g_sw2_instance_mutex};
    if (g_sw2_instance) {
        g_sw2_instance->ReloadLiveSettings();
    }
}

Switch2Native::Switch2Native(std::string input_engine_)
    : InputEngine(std::move(input_engine_)), runtime(std::make_unique<Sw2Bridge::Runtime>()) {
    sw2_bridge_set_log_callback(&Sw2BridgeLogSink);
    for (std::size_t port = 0; port < MaxPorts; ++port) {
        for (const auto type :
             {PadType::Left, PadType::Right, PadType::Pro2, PadType::GameCube, PadType::ThirdParty}) {
            PreSetController(MakeIdentifier(port, type));
        }
    }

    const auto cfg_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::ConfigDir);
    storage_dir_utf8 = Common::FS::PathToUTF8String(cfg_dir);
    if (Settings::values.sw2_auto_connect.GetValue()) {
        EnsureRuntimeStarted();
    }

    {
        std::scoped_lock lk{g_sw2_instance_mutex};
        g_sw2_instance = this;
    }

    Common::Input::GalaxyMouseModule::Instance().SetChimeCallback(
        [this](Common::Input::GalaxySlotKind slot_kind) {
            std::uint32_t target_slot = 0;
            bool found = false;
            {
                std::scoped_lock lk{bindings_mutex};
                for (const auto& b : bindings) {
                    if (!b.occupied) {
                        continue;
                    }
                    const bool exact =
                        (slot_kind == Common::Input::GalaxySlotKind::P1Left && b.port == 0 &&
                         b.pad_type == PadType::Left) ||
                        (slot_kind == Common::Input::GalaxySlotKind::P1Right && b.port == 0 &&
                         b.pad_type == PadType::Right) ||
                        (slot_kind == Common::Input::GalaxySlotKind::P2CoStar && b.port == 1);
                    if (exact) {
                        target_slot = b.bridge_slot;
                        found = true;
                        break;
                    }
                }
                if (!found && (slot_kind == Common::Input::GalaxySlotKind::P1Left ||
                               slot_kind == Common::Input::GalaxySlotKind::P1Right)) {
                    for (const auto& b : bindings) {
                        if (b.occupied && b.port == 0 &&
                            (b.pad_type == PadType::Pro2 || b.pad_type == PadType::ThirdParty)) {
                            target_slot = b.bridge_slot;
                            found = true;
                            break;
                        }
                    }
                }
            }
            if (!found) {
                return;
            }
            StartFinderMode(target_slot, Sw2FinderMode::Ring, 720u);
        });

    Common::Input::GalaxyMouseModule::Instance().SetRumbleForwardCallback(
        [this](const Common::Input::GalaxyRumbleSample& sample) {
            struct Target {
                std::uint32_t slot;
                std::uint32_t side;
                bool is_jc2;
            };
            std::vector<Target> targets;
            {
                std::scoped_lock lk{bindings_mutex};
                for (const auto& b : bindings) {
                    if (!b.occupied || b.port != 0 ||
                        (b.has_rumble == 0 && b.transport != SW2_TRANSPORT_USB)) {
                        continue;
                    }
                    const bool is_jc2 =
                        (b.pad_type == PadType::Left || b.pad_type == PadType::Right);
                    const std::uint32_t side = (b.pad_type == PadType::Left)
                                                   ? SW2_RUMBLE_SIDE_LEFT
                                               : (b.pad_type == PadType::Right)
                                                   ? SW2_RUMBLE_SIDE_RIGHT
                                                   : SW2_RUMBLE_SIDE_BOTH;
                    targets.push_back({b.bridge_slot, side, is_jc2});
                }
            }
            if (targets.empty()) {
                return;
            }
            const int nx2_mode = Settings::values.nx2_active_mode.load(std::memory_order_relaxed);
            const u64 now = SteadyNowUs();
            for (const auto& t : targets) {
                const int pct = std::clamp(
                    t.is_jc2 ? Settings::values.switch2_jc2_rumble_strength.GetValue()
                             : Settings::values.switch2_pro2_rumble_strength.GetValue(),
                    0, 150);
                sw2_bridge_submit_vibration(t.slot, t.side, sample.low_amp, sample.low_freq,
                                            sample.high_amp, sample.high_freq, nx2_mode,
                                            static_cast<float>(pct) / 100.0f, now);
                if (runtime) {
                    runtime->WakeRumbleSlot(t.slot);
                }
            }
        });

    ReloadLiveSettings();
    poll_thread = std::jthread([this](std::stop_token st) { PollThread(st); });
    LOG_INFO(Input, "Switch2Native driver started (ABI v{}, passive BLE + wired USB ready)",
             sw2_bridge_abi_version());
}

void Switch2Native::EnsureRuntimeStarted() {
    if (!runtime) {
        return;
    }
    runtime->SetScanMode(static_cast<std::uint32_t>(
        std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2)));
    runtime->SetSleepOnSuspend(Settings::values.sw2_sleep_on_exit.GetValue());
    runtime->SetHostBondEnabled(Settings::values.sw2_bond_to_host.GetValue());
    runtime->SetBleBackend(static_cast<Sw2Bridge::BleBackendKind>(
        std::clamp(Settings::values.sw2_ble_backend.GetValue(), 0, 1)));
    bool expected = false;
    if (runtime_started.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        runtime->Start(storage_dir_utf8);
    }
}

void Switch2Native::ApplyCalibrationsToSlot(SlotDspState& dsp, PadType ptype) const {
    Sw2GyroCalibration gcal{};
    Sw2MagCalibration mcal{};
    if (ptype == PadType::Left) {
        ParseGyroCalibration(Settings::values.sw2_gyro_bias_l.GetValue(), gcal);
        ParseMagCalibration(Settings::values.sw2_mag_cal_l.GetValue(), mcal);
    } else if (ptype == PadType::Right) {
        ParseGyroCalibration(Settings::values.sw2_gyro_bias_r.GetValue(), gcal);
        ParseMagCalibration(Settings::values.sw2_mag_cal_r.GetValue(), mcal);
    } else {
        ParseGyroCalibration(Settings::values.sw2_gyro_bias_pro.GetValue(), gcal);
        ParseMagCalibration(Settings::values.sw2_mag_cal_pro.GetValue(), mcal);
    }
    dsp.gyro.SetGyroCalibration(gcal);
    dsp.gyro.SetMagCalibration(mcal);
}

Switch2Native::~Switch2Native() {
    Common::Input::GalaxyMouseModule::Instance().SetChimeCallback({});
    Common::Input::GalaxyMouseModule::Instance().SetRumbleForwardCallback({});
    test_generation.fetch_add(1, std::memory_order_acq_rel);
    sw2_bridge_set_test_mode(false);
    sw2_bridge_stop_all_vibration(SteadyNowUs());
    if (runtime) {
        runtime->WakeAllRumble();
    }
    if (test_thread.joinable()) {
        test_thread.request_stop();
        test_thread.join();
    }
    {
        std::scoped_lock lk{g_sw2_instance_mutex};
        if (g_sw2_instance == this) {
            g_sw2_instance = nullptr;
        }
    }
    if (poll_thread.joinable()) {
        poll_thread.request_stop();
        poll_thread.join();
    }
    if (runtime) {
        if (Settings::values.sw2_sleep_on_exit.GetValue()) {
            runtime->SleepAllControllers();
        }
        runtime->Stop();
    }
}

PadIdentifier Switch2Native::MakeIdentifier(std::size_t port, PadType type) const {
    const std::array<u8, 16> guid{0x53, 0x57, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00,
                                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, static_cast<u8>(type)};
    return {
        .guid = Common::UUID{guid},
        .port = port,
        .pad = static_cast<std::size_t>(type),
    };
}

Common::ParamPackage Switch2Native::MakeParamPackage(std::size_t port, PadType type) const {
    const auto id = MakeIdentifier(port, type);
    return {
        {"engine", GetEngineName()},
        {"guid", id.guid.RawString()},
        {"port", std::to_string(id.port)},
        {"pad", std::to_string(id.pad)},
    };
}

int Switch2Native::FindBridgeSlotForIdentifier(const PadIdentifier& identifier) const {
    std::scoped_lock lk{bindings_mutex};
    const auto want_type = static_cast<PadType>(identifier.pad);
    for (const auto& b : bindings) {
        if (!b.occupied) {
            continue;
        }
        if (b.pad_type == want_type && b.port == identifier.port) {
            return static_cast<int>(b.bridge_slot);
        }
    }
    return -1;
}

Common::Input::DriverResult Switch2Native::SetVibration(
    const PadIdentifier& identifier, const Common::Input::VibrationStatus& vibration) {
    const int slot = FindBridgeSlotForIdentifier(identifier);
    if (slot < 0) {
        return Common::Input::DriverResult::InvalidHandle;
    }

    const int nx2_mode = Settings::values.nx2_active_mode.load(std::memory_order_relaxed);
    std::uint32_t side = SW2_RUMBLE_SIDE_BOTH;
    const auto pad_type = static_cast<PadType>(identifier.pad);
    const bool is_jc2 = (pad_type == PadType::Left || pad_type == PadType::Right);
    const int strength_pct = std::clamp(
        is_jc2 ? Settings::values.switch2_jc2_rumble_strength.GetValue()
               : Settings::values.switch2_pro2_rumble_strength.GetValue(),
        0, 150);
    const float user_gain = static_cast<float>(strength_pct) / 100.0f;
    const int weak_pct = std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100);
    sw2_bridge_set_rumble_weak_boost(static_cast<float>(weak_pct) / 100.0f);

    if (pad_type == PadType::Left) {
        side = SW2_RUMBLE_SIDE_LEFT;
    } else if (pad_type == PadType::Right) {
        side = SW2_RUMBLE_SIDE_RIGHT;
    } else if (vibration.side == Common::Input::VibrationSide::Left) {
        side = SW2_RUMBLE_SIDE_LEFT;
    } else if (vibration.side == Common::Input::VibrationSide::Right) {
        side = SW2_RUMBLE_SIDE_RIGHT;
    }

    const bool ok = sw2_bridge_submit_vibration(
        static_cast<std::uint32_t>(slot), side, vibration.low_amplitude, vibration.low_frequency,
        vibration.high_amplitude, vibration.high_frequency, nx2_mode, user_gain, SteadyNowUs());
    if (ok && runtime) {
        runtime->WakeRumbleSlot(static_cast<std::uint32_t>(slot));
    }
    return ok ? Common::Input::DriverResult::Success : Common::Input::DriverResult::ErrorWritingData;
}

bool Switch2Native::IsVibrationEnabled(const PadIdentifier& identifier) {
    std::scoped_lock lk{bindings_mutex};
    const auto want_type = static_cast<PadType>(identifier.pad);
    for (const auto& b : bindings) {
        if (b.occupied && b.pad_type == want_type && b.port == identifier.port) {
            return b.has_rumble != 0 || b.transport == SW2_TRANSPORT_USB;
        }
    }
    return false;
}

bool Switch2Native::IsVibrationStreamed(const PadIdentifier& identifier) {
    return IsVibrationEnabled(identifier);
}

bool Switch2Native::HoldsVibration(const PadIdentifier&, Common::Input::VibrationSide) {
    return true;
}

void Switch2Native::PollThread(std::stop_token st) {
    Common::SetCurrentThreadName("Switch2NativePoll");

    while (!st.stop_requested()) {
        const u64 now_us = SteadyNowUs();
        const bool start_gyro_cal = pending_gyro_cal.exchange(false, std::memory_order_acq_rel);
        const bool start_mag_cal = pending_mag_cal.exchange(false, std::memory_order_acq_rel);
        const bool reload_cfg = pending_settings_reload.exchange(false, std::memory_order_acq_rel);

        const float stick_dz =
            static_cast<float>(std::clamp(Settings::values.sw2_stick_deadzone.GetValue(), 0, 20));
        const auto hand_override = static_cast<Common::Input::MouseHandOverride>(
            std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5));
        const Sw2MouseMode effective_mouse_mode =
            (hand_override == Common::Input::MouseHandOverride::Off)
                ? Sw2MouseMode::Off
                : (hand_override == Common::Input::MouseHandOverride::RightHybrid)
                      ? Sw2MouseMode::RightHybridOverlay
                      : static_cast<Sw2MouseMode>(
                            std::clamp(Settings::values.sw2_mouse_mode.GetValue(), 0, 3));
        const auto mouse_source = static_cast<Common::Input::MouseSource>(
            std::clamp(Settings::values.switch2_mouse_source.GetValue(), 0, 3));
        const bool physical_mouse_allowed =
            mouse_source == Common::Input::MouseSource::AutoPhysicalThenPc ||
            mouse_source == Common::Input::MouseSource::PhysicalOnly;
        const Sw2OpticalConfig opt_base_cfg{
            .enabled = physical_mouse_allowed && Settings::values.sw2_mouse_enabled.GetValue() &&
                       hand_override != Common::Input::MouseHandOverride::Off,
            .mode = effective_mouse_mode,
            .stabilizer = static_cast<Sw2MouseStabilizer>(
                std::clamp(Settings::values.sw2_mouse_stabilizer.GetValue(), 0, 2)),
            .smoothing_1000hz = Settings::values.sw2_mouse_smoothing_1000hz.GetValue(),
            .liftoff_threshold = static_cast<u16>(
                std::clamp(Settings::values.sw2_mouse_liftoff_threshold.GetValue(), 100, 2500)),
            .sensitivity_scale = 1.0f,
        };
        const Sw2GyroConfig gyro_cfg{
            .mode = static_cast<Sw2GyroMode>(
                std::clamp(Settings::values.sw2_gyro_mode.GetValue(), 0, 1)),
            .horizon_lock = Settings::values.sw2_gyro_horizon_lock.GetValue(),
            .soft_deadzone_dps =
                static_cast<f32>(
                    std::clamp(Settings::values.sw2_gyro_soft_deadzone.GetValue(), 0, 50)) *
                0.1f,
        };
        Sw2DjgConfig djg_cfg{
            .enabled = Settings::values.sw2_djg_enabled.GetValue(),
            .dominant_side = static_cast<Sw2DjgDominantSide>(
                std::clamp(Settings::values.sw2_djg_dominant_side.GetValue(), 0, 2)),
            .trigger_action = static_cast<Sw2DjgTriggerAction>(
                std::clamp(Settings::values.sw2_djg_trigger_action.GetValue(), 0, 2)),
            .sub_scale = 1.0f,
        };
        const Sw2ExtraButtonConfig extra_cfg{
            .gl_action = static_cast<Sw2ExtraButtonAction>(
                std::clamp(Settings::values.sw2_btn_gl_action.GetValue(), 0, 23)),
            .gr_action = static_cast<Sw2ExtraButtonAction>(
                std::clamp(Settings::values.sw2_btn_gr_action.GetValue(), 0, 23)),
            .c_action = static_cast<Sw2ExtraButtonAction>(
                std::clamp(Settings::values.sw2_btn_c_action.GetValue(), 0, 23)),
            .gl_chord_mask = Settings::values.sw2_btn_gl_chord.GetValue(),
            .gr_chord_mask = Settings::values.sw2_btn_gr_chord.GetValue(),
            .c_chord_mask = Settings::values.sw2_btn_c_chord.GetValue(),
        };

        const int inactivity_min =
            std::clamp(Settings::values.sw2_inactivity_sleep_min.GetValue(), 0, 120);
        const u64 inactivity_limit_us =
            static_cast<u64>(inactivity_min) * 60ULL * 1'000'000ULL;

        bool any_optical_active = false;
        bool p1_gl_held = false;
        bool p1_gr_held = false;
        bool seen_p1_left_bat = false;
        bool seen_p1_right_bat = false;
        bool seen_p2_bat = false;
        std::array<int, MaxPorts> port_left_slot{};
        std::array<int, MaxPorts> port_right_slot{};
        port_left_slot.fill(-1);
        port_right_slot.fill(-1);

        for (std::uint32_t slot = 0; slot < SW2_MAX_SLOTS; ++slot) {
            Sw2ControllerSnapshot snap{};
            const bool alive = sw2_bridge_read_snapshot(slot, &snap);

            PadIdentifier id{};
            PadType ptype = PadType::None;
            std::size_t assigned_port = 0;
            bool should_emit = false;
            bool newly_connected = false;
            bool disconnected_now = false;
            PadIdentifier disconnected_id{};
            PadType disconnected_type = PadType::None;
            {
                std::scoped_lock lk{bindings_mutex};
                auto& b = bindings[slot];
                if (!alive) {
                    if (b.occupied) {
                        disconnected_now = true;
                        disconnected_id = MakeIdentifier(b.port, b.pad_type);
                        disconnected_type = b.pad_type;
                        if (b.pad_type == PadType::Left || b.pad_type == PadType::Right) {
                            Common::Input::JoyCon2MouseHub::Instance().SetConnected(
                                b.port, b.pad_type == PadType::Right ? 1 : 0, false);
                        }
                        slot_dsp[slot].optical.Reset();
                        slot_dsp[slot].gyro.Reset();
                        slot_dsp[slot].extra_buttons.Reset();
                        slot_dsp[slot].link_stats.Reset();
                        slot_dsp[slot].combo_detector.Reset();
                        slot_dsp[slot].has_motion = false;
                        slot_dsp[slot].logged_motion = false;
                        slot_dsp[slot].last_activity_us = 0;
                        slot_dsp[slot].sleep_sent = false;
                        slot_dsp[slot].shoulder_held = false;
                        slot_dsp[slot].last_output_buttons = 0;
                        slot_dsp[slot].last_injected_buttons = 0;
                        LOG_INFO(Input, "Switch2Native: disconnected '{}' (slot={})", b.name, slot);
                        b = {};
                    }
                    if (disconnected_now) {
                        const std::uint32_t side =
                            (disconnected_type == PadType::Left)    ? SW2_RUMBLE_SIDE_LEFT
                            : (disconnected_type == PadType::Right) ? SW2_RUMBLE_SIDE_RIGHT
                                                                    : SW2_RUMBLE_SIDE_BOTH;
                        sw2_bridge_submit_vibration(slot, side, 0.0f, 160.0f, 0.0f, 320.0f, 0,
                                                    0.0f, now_us);
                    }
                }
            }
            if (disconnected_now) {
                for (const auto& entry : kButtonBits) {
                    SetButton(disconnected_id, entry.id, false);
                }
                SetAxis(disconnected_id, AxisLeftX, 0.0f);
                SetAxis(disconnected_id, AxisLeftY, 0.0f);
                SetAxis(disconnected_id, AxisRightX, 0.0f);
                SetAxis(disconnected_id, AxisRightY, 0.0f);
                continue;
            }
            if (!alive) {
                continue;
            }
            {
                std::scoped_lock lk{bindings_mutex};
                auto& b = bindings[slot];

                switch (snap.kind) {
                case SW2_KIND_JOYCON2_LEFT:
                    ptype = PadType::Left;
                    break;
                case SW2_KIND_JOYCON2_RIGHT:
                    ptype = PadType::Right;
                    break;
                case SW2_KIND_PRO_CONTROLLER2:
                    ptype = PadType::Pro2;
                    break;
                case SW2_KIND_NSO_GAMECUBE:
                    ptype = PadType::GameCube;
                    break;
                default:
                    ptype = PadType::ThirdParty;
                    break;
                }

                if (!b.occupied || b.device_key != snap.device_key || b.pad_type != ptype) {
                    std::array<bool, MaxPorts> used{};
                    for (std::uint32_t j = 0; j < SW2_MAX_SLOTS; ++j) {
                        if (j != slot && bindings[j].occupied && bindings[j].pad_type == ptype &&
                            bindings[j].port < MaxPorts) {
                            used[bindings[j].port] = true;
                        }
                    }
                    assigned_port = 0;
                    if (snap.player_hint < MaxPorts && !used[snap.player_hint]) {
                        assigned_port = snap.player_hint;
                    } else {
                        for (std::size_t p = 0; p < MaxPorts; ++p) {
                            if (!used[p]) {
                                assigned_port = p;
                                break;
                            }
                        }
                    }
                    b.occupied = true;
                    b.bridge_slot = slot;
                    b.device_key = snap.device_key;
                    b.kind = snap.kind;
                    b.transport = snap.transport;
                    b.pad_type = ptype;
                    b.port = assigned_port;
                    b.last_seq = 0;
                    b.has_rumble = snap.has_rumble_handle;
                    b.battery_percent = snap.battery_percent;
                    b.charging = snap.charging;
                    b.ci_ms = snap.ci_ms;
                    b.polling_hz = snap.polling_hz;
                    b.name = snap.name[0] != '\0' ? std::string{snap.name} : "Switch 2 Controller";
                    newly_connected = true;
                    sw2_bridge_set_player_hint(snap.device_key, static_cast<std::uint8_t>(assigned_port));
                    LOG_INFO(Input,
                             "Switch2Native: connected '{}' (slot={}, port={}, transport={}, ci={:.2f}ms)",
                             b.name, slot, assigned_port,
                             snap.transport == SW2_TRANSPORT_USB ? "USB" : "BLE", snap.ci_ms);
                } else {
                    assigned_port = b.port;
                    b.has_rumble = snap.has_rumble_handle;
                    b.battery_percent = snap.battery_percent;
                    b.charging = snap.charging;
                    b.ci_ms = snap.ci_ms;
                    b.polling_hz = snap.polling_hz;
                }

                id = MakeIdentifier(b.port, b.pad_type);
                b.c_pressed = (snap.buttons & SW2_BTN_C) != 0;
                if (snap.seq != b.last_seq) {
                    b.last_seq = snap.seq;
                    should_emit = true;
                }
            }

            auto& dsp = slot_dsp[slot];
            if (newly_connected) {
                dsp.last_activity_us = now_us;
                dsp.sleep_sent = false;
                dsp.link_stats.Reset();
                dsp.combo_detector.Reset();
                const std::uint32_t side =
                    ptype == PadType::Left    ? SW2_RUMBLE_SIDE_LEFT
                    : ptype == PadType::Right ? SW2_RUMBLE_SIDE_RIGHT
                                              : SW2_RUMBLE_SIDE_BOTH;
                PlayConnectionRumble(slot, side);
            }
            if (!dsp.logged_motion && snap.seq != 0) {
                dsp.logged_motion = true;
                LOG_INFO(Input,
                         "Switch2Native: slot={} first motion accel=({:.3f},{:.3f},{:.3f}) "
                         "gyro=({:.4f},{:.4f},{:.4f})",
                         slot, snap.accel_x, snap.accel_y, snap.accel_z, snap.gyro_x, snap.gyro_y,
                         snap.gyro_z);
            }
            if (newly_connected || reload_cfg) {
                sw2_bridge_set_deadzone(slot, stick_dz);
                ApplyCalibrationsToSlot(dsp, ptype);
            }
            if (start_gyro_cal) {
                StartGyroCalibration(dsp.calibrator, now_us);
                std::scoped_lock lk{cal_status_mutex};
                cal_status_text = "Calibrating Gyro (keep stationary for 2 s)...";
            }
            if (start_mag_cal) {
                StartMagCalibration(dsp.calibrator, now_us);
                std::scoped_lock lk{cal_status_mutex};
                cal_status_text = "Calibrating Magnetometer (move in Figure-8 for 7 s)...";
            }

            const bool is_jc2 = (ptype == PadType::Left || ptype == PadType::Right);
            const bool is_right = (ptype == PadType::Right);
            if (is_jc2 && assigned_port < MaxPorts) {
                if (is_right) {
                    port_right_slot[assigned_port] = static_cast<int>(slot);
                } else {
                    port_left_slot[assigned_port] = static_cast<int>(slot);
                }
            }

            auto& pstate = port_state[assigned_port < MaxPorts ? assigned_port : 0];
            Sw2OpticalConfig opt_cfg = opt_base_cfg;
            if (extra_cfg.c_action == Sw2ExtraButtonAction::MouseSensCycle ||
                extra_cfg.gl_action == Sw2ExtraButtonAction::MouseSensCycle ||
                extra_cfg.gr_action == Sw2ExtraButtonAction::MouseSensCycle) {
                const f32 cycle_scale = SensitivityScaleForCycleStep(pstate.sens_cycle_step);
                if (cycle_scale <= 0.0f) {
                    opt_cfg.enabled = false;
                } else {
                    opt_cfg.sensitivity_scale =
                        std::clamp(opt_base_cfg.sensitivity_scale * cycle_scale, 0.01f, 10.00f);
                }
            }

            if (assigned_port == 0) {
                if ((snap.buttons & SW2_BTN_GL) != 0u) {
                    p1_gl_held = true;
                }
                if ((snap.buttons & SW2_BTN_GR) != 0u) {
                    p1_gr_held = true;
                }
                if (ptype == PadType::Left) {
                    seen_p1_left_bat = true;
                } else if (ptype == PadType::Right) {
                    seen_p1_right_bat = true;
                } else {
                    seen_p1_left_bat = true;
                    seen_p1_right_bat = true;
                }
            } else if (assigned_port == 1) {
                seen_p2_bat = true;
            }

            if (!should_emit) {
                if (inactivity_limit_us > 0 && dsp.last_activity_us > 0 && !dsp.sleep_sent &&
                    snap.transport != SW2_TRANSPORT_USB &&
                    now_us >= dsp.last_activity_us + inactivity_limit_us) {
                    dsp.sleep_sent = true;
                    if (runtime) {
                        runtime->SleepSlot(slot);
                    }
                    LOG_INFO(Input, "Switch2Native: slot={} auto-slept after {} min inactivity",
                             slot, inactivity_min);
                    continue;
                }
                if (is_jc2 && opt_cfg.enabled && opt_cfg.smoothing_1000hz &&
                    dsp.optical.IsOnSurface()) {
                    const auto interp = dsp.optical.StepInterpolator(now_us, opt_cfg);
                    if (interp.active && (interp.dx != 0 || interp.dy != 0)) {
                        const u32 mouse_btns = is_right
                                                   ? (((snap.buttons & SW2_BTN_R) != 0 ? 1u : 0u) |
                                                      ((snap.buttons & SW2_BTN_ZR) != 0 ? 2u : 0u))
                                                   : (((snap.buttons & SW2_BTN_L) != 0 ? 1u : 0u) |
                                                      ((snap.buttons & SW2_BTN_ZL) != 0 ? 2u : 0u));
                        Common::Input::JoyCon2MouseHub::Instance().ReportSample(
                            assigned_port, is_right ? 1 : 0, interp.dx, interp.dy,
                            snap.mouse_quality, snap.mouse_surface, interp.on_surface, mouse_btns);
                        const f32 accel_norm = std::sqrt(snap.accel_x * snap.accel_x +
                                                         snap.accel_y * snap.accel_y +
                                                         snap.accel_z * snap.accel_z);
                        const f32 gyro_mag_dps =
                            (std::abs(snap.gyro_x) + std::abs(snap.gyro_y) + std::abs(snap.gyro_z)) *
                            360.0f;
                        const bool rail_match =
                            accel_norm > 0.5f && (std::abs(snap.accel_z) / accel_norm) < 0.85f;
                        Common::Input::GalaxyMouseModule::Instance().FeedJoyCon2Optical(
                            assigned_port, is_right ? 1 : 0, static_cast<f64>(interp.dx),
                            static_cast<f64>(interp.dy), interp.on_surface, rail_match,
                            gyro_mag_dps, accel_norm, mouse_btns, now_us);
                    }
                    any_optical_active = true;
                }
                continue;
            }

            dsp.link_stats.RecordReport(now_us);
            const auto telemetry = dsp.link_stats.Read(now_us);
            {
                std::scoped_lock lk{bindings_mutex};
                bindings[slot].avg_gap_ms = telemetry.avg_gap_ms;
                bindings[slot].worst_gap_ms = telemetry.worst_gap_ms;
                bindings[slot].stalls_per_min = telemetry.stalls_per_min;
            }

            const bool has_stick_activity =
                std::abs(snap.left_stick_x) > 0.15f || std::abs(snap.left_stick_y) > 0.15f ||
                std::abs(snap.right_stick_x) > 0.15f || std::abs(snap.right_stick_y) > 0.15f;
            const bool has_gyro_activity =
                (std::abs(snap.gyro_x) + std::abs(snap.gyro_y) + std::abs(snap.gyro_z)) * 360.0f >
                5.0f;
            if (snap.buttons != 0 || has_stick_activity || has_gyro_activity) {
                dsp.last_activity_us = now_us;
                dsp.sleep_sent = false;
            }

            dsp.shoulder_held = (ptype == PadType::Left)    ? ((snap.buttons & SW2_BTN_L) != 0)
                                : (ptype == PadType::Right) ? ((snap.buttons & SW2_BTN_R) != 0)
                                                            : false;
            bool partner_shoulder = false;
            if (is_jc2 && assigned_port < MaxPorts) {
                const int partner_slot =
                    is_right ? port_left_slot[assigned_port] : port_right_slot[assigned_port];
                if (partner_slot >= 0) {
                    partner_shoulder = slot_dsp[static_cast<std::size_t>(partner_slot)].shoulder_held;
                }
            }
            const auto combo_evt = dsp.combo_detector.Update(
                snap.buttons, ptype == PadType::Left, ptype == PadType::Right, partner_shoulder,
                now_us);
            if (combo_evt == Sw2PairComboEvent::DualPair) {
                LOG_INFO(Input, "Switch2Native: Dual Pair L+R combo detected on port {}",
                         assigned_port + 1);
            } else if (combo_evt == Sw2PairComboEvent::SidewaysSingle) {
                LOG_INFO(Input, "Switch2Native: Sideways Single SL+SR combo detected on port {}",
                         assigned_port + 1);
            } else if (combo_evt == Sw2PairComboEvent::ProFullKey) {
                LOG_INFO(Input, "Switch2Native: FullKey L+R combo detected on port {}",
                         assigned_port + 1);
            }

            const auto btn_res =
                dsp.extra_buttons.Apply(snap.buttons, ptype == PadType::Left, extra_cfg);
            if (btn_res.djg_trigger_edge) {
                pstate.djg.HandleTrigger(btn_res.djg_trigger_from_left, true, djg_cfg);
                Settings::values.sw2_djg_dominant_side.SetValue(
                    static_cast<int>(djg_cfg.dominant_side));
            }
            if (btn_res.mouse_sens_cycle_edge) {
                pstate.sens_cycle_step = (pstate.sens_cycle_step + 1) % 4;
            }
            if (btn_res.mouse_right_overlay_edge) {
                pstate.hybrid_overlay_active = !pstate.hybrid_overlay_active;
            }
            if (btn_res.mouse_hand_override_edge) {
                auto& hub = Common::Input::JoyCon2MouseHub::Instance();
                const auto cur = hub.GetHandOverride();
                const auto next = (cur == Common::Input::MouseHandOverride::Auto)
                                      ? Common::Input::MouseHandOverride::ForceRight
                                  : (cur == Common::Input::MouseHandOverride::ForceRight)
                                      ? Common::Input::MouseHandOverride::ForceLeft
                                      : Common::Input::MouseHandOverride::Auto;
                hub.SetHandOverride(next);
                Settings::values.sw2_mouse_hand_override.SetValue(static_cast<int>(next));
            }

            dsp.last_output_buttons = btn_res.output_buttons;
            dsp.last_injected_buttons = btn_res.injected_buttons;
            u32 emit_buttons = btn_res.output_buttons;
            if (is_jc2 && assigned_port < MaxPorts) {
                const int partner_slot =
                    is_right ? port_left_slot[assigned_port] : port_right_slot[assigned_port];
                if (partner_slot >= 0) {
                    const auto& partner_dsp = slot_dsp[static_cast<std::size_t>(partner_slot)];
                    emit_buttons |= partner_dsp.last_injected_buttons;
                    const PadIdentifier partner_id =
                        MakeIdentifier(assigned_port, is_right ? PadType::Left : PadType::Right);
                    const u32 partner_emit =
                        partner_dsp.last_output_buttons | dsp.last_injected_buttons;
                    for (const auto& entry : kButtonBits) {
                        SetButton(partner_id, entry.id, (partner_emit & entry.mask) != 0);
                    }
                }
            }

            for (const auto& entry : kButtonBits) {
                SetButton(id, entry.id, (emit_buttons & entry.mask) != 0);
            }
            SetAxis(id, AxisLeftX, snap.left_stick_x);
            SetAxis(id, AxisLeftY, snap.left_stick_y);
            SetAxis(id, AxisRightX, snap.right_stick_x);
            SetAxis(id, AxisRightY, snap.right_stick_y);
            if (snap.kind == SW2_KIND_NSO_GAMECUBE) {
                SetAxis(id, AxisTriggerL, snap.left_trigger);
                SetAxis(id, AxisTriggerR, snap.right_trigger);
            }
            SetBattery(id, BatteryFromPercent(snap.battery_percent, snap.charging));
            if (assigned_port == 0 && ptype == PadType::Left) {
                Common::Input::GalaxyMouseModule::Instance().UpdateSlotBattery(
                    Common::Input::GalaxySlotKind::P1Left, snap.battery_percent,
                    snap.charging != 0, true);
            } else if (assigned_port == 0 && ptype == PadType::Right) {
                Common::Input::GalaxyMouseModule::Instance().UpdateSlotBattery(
                    Common::Input::GalaxySlotKind::P1Right, snap.battery_percent,
                    snap.charging != 0, true);
            } else if (assigned_port == 0) {
                Common::Input::GalaxyMouseModule::Instance().UpdateSlotBattery(
                    Common::Input::GalaxySlotKind::P1Left, snap.battery_percent,
                    snap.charging != 0, true);
                Common::Input::GalaxyMouseModule::Instance().UpdateSlotBattery(
                    Common::Input::GalaxySlotKind::P1Right, snap.battery_percent,
                    snap.charging != 0, true);
            } else if (assigned_port == 1) {
                Common::Input::GalaxyMouseModule::Instance().UpdateSlotBattery(
                    Common::Input::GalaxySlotKind::P2CoStar, snap.battery_percent,
                    snap.charging != 0, true);
            }

            if (is_jc2 && snap.mouse_present != 0) {
                const int side = is_right ? 1 : 0;
                const bool hybrid_on =
                    (hand_override == Common::Input::MouseHandOverride::RightHybrid)
                        ? true
                        : pstate.hybrid_overlay_active;
                const f32 side_stick_mag =
                    is_right ? std::max(std::abs(snap.right_stick_x), std::abs(snap.right_stick_y))
                             : std::max(std::abs(snap.left_stick_x), std::abs(snap.left_stick_y));
                const bool dpad_pressed =
                    !is_right &&
                    ((snap.buttons &
                      (SW2_BTN_UP | SW2_BTN_DOWN | SW2_BTN_LEFT | SW2_BTN_RIGHT)) != 0u);
                const Sw2OpticalInput opt_in{
                    .raw_x = snap.mouse_x,
                    .raw_y = snap.mouse_y,
                    .quality_mq = snap.mouse_quality,
                    .surface_ms = snap.mouse_surface,
                    .is_right_side = is_right,
                    .hybrid_overlay_active = hybrid_on,
                    .now_us = now_us,
                    .accel_x = snap.accel_x,
                    .accel_y = snap.accel_y,
                    .accel_z = snap.accel_z,
                    .has_accel = true,
                    .stick_magnitude = side_stick_mag,
                    .dpad_active = dpad_pressed,
                };
                const auto opt_out = dsp.optical.ProcessRaw(opt_in, opt_cfg);
                {
                    std::scoped_lock lk{bindings_mutex};
                    bindings[slot].on_surface = opt_out.on_surface;
                }
                if (opt_cfg.enabled && opt_cfg.mode != Sw2MouseMode::Off &&
                    (opt_cfg.mode != Sw2MouseMode::RightHybridOverlay ||
                     (is_right && hybrid_on))) {
                    u32 mouse_btns = 0;
                    if (opt_out.on_surface) {
                        if (is_right) {
                            if ((btn_res.output_buttons & SW2_BTN_R) != 0) {
                                mouse_btns |= 1u;
                            }
                            if ((btn_res.output_buttons & SW2_BTN_ZR) != 0) {
                                mouse_btns |= 2u;
                            }
                        } else {
                            if ((btn_res.output_buttons & SW2_BTN_L) != 0) {
                                mouse_btns |= 1u;
                            }
                            if ((btn_res.output_buttons & SW2_BTN_ZL) != 0) {
                                mouse_btns |= 2u;
                            }
                        }
                    }
                    Common::Input::JoyCon2MouseHub::Instance().ReportSample(
                        assigned_port, side, opt_out.dx, opt_out.dy, snap.mouse_quality,
                        snap.mouse_surface, opt_out.on_surface, mouse_btns);
                    const f32 accel_norm = std::sqrt(snap.accel_x * snap.accel_x +
                                                     snap.accel_y * snap.accel_y +
                                                     snap.accel_z * snap.accel_z);
                    const f32 gyro_mag_dps =
                        (std::abs(snap.gyro_x) + std::abs(snap.gyro_y) + std::abs(snap.gyro_z)) *
                        360.0f;
                    const bool rail_match =
                        accel_norm > 0.5f && (std::abs(snap.accel_z) / accel_norm) < 0.85f;
                    Common::Input::GalaxyMouseModule::Instance().FeedJoyCon2Optical(
                        assigned_port, side, static_cast<f64>(opt_out.dx),
                        static_cast<f64>(opt_out.dy), opt_out.on_surface, rail_match, gyro_mag_dps,
                        accel_norm, mouse_btns, now_us);
                    if (opt_out.on_surface) {
                        any_optical_active = true;
                    }
                } else {
                    Common::Input::JoyCon2MouseHub::Instance().SetConnected(assigned_port, side,
                                                                            false);
                }
            }

            if (dsp.calibrator.gyro_active) {
                Sw2GyroCalibration new_gcal{};
                if (FeedGyroCalibration(dsp.calibrator, snap.gyro_x * 360.0f, snap.gyro_y * 360.0f,
                                        snap.gyro_z * 360.0f, now_us, new_gcal)) {
                    dsp.gyro.SetGyroCalibration(new_gcal);
                    const std::string encoded = SerializeGyroCalibration(new_gcal);
                    if (ptype == PadType::Left) {
                        Settings::values.sw2_gyro_bias_l.SetValue(encoded);
                    } else if (ptype == PadType::Right) {
                        Settings::values.sw2_gyro_bias_r.SetValue(encoded);
                    } else {
                        Settings::values.sw2_gyro_bias_pro.SetValue(encoded);
                    }
                    std::scoped_lock lk{cal_status_mutex};
                    cal_status_text = fmt::format("Gyro calibrated ({})", encoded);
                }
            }
            if (dsp.calibrator.mag_active) {
                Sw2MagCalibration new_mcal{};
                if (FeedMagCalibration(dsp.calibrator, snap.mag_raw_x, snap.mag_raw_y, snap.mag_raw_z,
                                       snap.mag_valid != 0, now_us, new_mcal)) {
                    dsp.gyro.SetMagCalibration(new_mcal);
                    const std::string encoded = SerializeMagCalibration(new_mcal);
                    if (ptype == PadType::Left) {
                        Settings::values.sw2_mag_cal_l.SetValue(encoded);
                    } else if (ptype == PadType::Right) {
                        Settings::values.sw2_mag_cal_r.SetValue(encoded);
                    } else {
                        Settings::values.sw2_mag_cal_pro.SetValue(encoded);
                    }
                    std::scoped_lock lk{cal_status_mutex};
                    cal_status_text = "Magnetometer calibrated (saved to config)";
                } else if (!dsp.calibrator.mag_active) {
                    std::scoped_lock lk{cal_status_mutex};
                    cal_status_text = "Magnetometer calibration: insufficient samples (6-axis active)";
                }
            }

            const Sw2MotionSample raw_motion{
                .accel_x = snap.accel_x,
                .accel_y = snap.accel_y,
                .accel_z = snap.accel_z,
                .gyro_x = snap.gyro_x,
                .gyro_y = snap.gyro_y,
                .gyro_z = snap.gyro_z,
                .delta_us = snap.imu_delta_us > 0 ? snap.imu_delta_us : 15'000ULL,
            };
            const Sw2MotionSample proc_motion = dsp.gyro.Process(
                raw_motion, snap.mag_raw_x, snap.mag_raw_y, snap.mag_raw_z, snap.mag_valid != 0,
                gyro_cfg);
            dsp.last_motion = proc_motion;
            dsp.has_motion = true;

            Sw2MotionSample final_motion = proc_motion;
            if (is_jc2 && djg_cfg.enabled && assigned_port < MaxPorts) {
                const int l_slot = port_left_slot[assigned_port];
                const int r_slot = port_right_slot[assigned_port];
                const bool l_ok = l_slot >= 0 && slot_dsp[static_cast<std::size_t>(l_slot)].has_motion;
                const bool r_ok = r_slot >= 0 && slot_dsp[static_cast<std::size_t>(r_slot)].has_motion;
                if (l_ok && r_ok) {
                    final_motion = pstate.djg.Fuse(
                        slot_dsp[static_cast<std::size_t>(l_slot)].last_motion, true,
                        slot_dsp[static_cast<std::size_t>(r_slot)].last_motion, true, djg_cfg);
                }
            }

            const BasicMotion motion{
                .gyro_x = final_motion.gyro_x,
                .gyro_y = final_motion.gyro_y,
                .gyro_z = final_motion.gyro_z,
                .accel_x = final_motion.accel_x,
                .accel_y = final_motion.accel_y,
                .accel_z = final_motion.accel_z,
                .delta_timestamp = final_motion.delta_us,
            };
            SetMotion(id, 0, motion);
        }

        auto& galaxy = Common::Input::GalaxyMouseModule::Instance();
        galaxy.SetP1GripButtons(p1_gl_held, p1_gr_held);
        if (!seen_p1_left_bat) {
            galaxy.UpdateSlotBattery(Common::Input::GalaxySlotKind::P1Left, 0, false, false);
        }
        if (!seen_p1_right_bat) {
            galaxy.UpdateSlotBattery(Common::Input::GalaxySlotKind::P1Right, 0, false, false);
        }
        if (!seen_p2_bat) {
            galaxy.UpdateSlotBattery(Common::Input::GalaxySlotKind::P2CoStar, 0, false, false);
        }
        if (galaxy.IsActiveForCurrentTitle()) {
            std::array<std::array<bool, 2>, 2> stops{{
                {galaxy.ConsumePendingRumbleStop(0, 0), galaxy.ConsumePendingRumbleStop(0, 1)},
                {galaxy.ConsumePendingRumbleStop(1, 0), galaxy.ConsumePendingRumbleStop(1, 1)},
            }};
            if (stops[0][0] || stops[0][1] || stops[1][0] || stops[1][1]) {
                std::vector<std::pair<std::uint32_t, std::uint32_t>> stop_targets;
                {
                    std::scoped_lock lk{bindings_mutex};
                    for (const auto& b : bindings) {
                        if (!b.occupied || b.port >= 2) {
                            continue;
                        }
                        const bool stop_l = stops[b.port][0];
                        const bool stop_r = stops[b.port][1];
                        if (b.pad_type == PadType::Left && stop_l) {
                            stop_targets.emplace_back(b.bridge_slot, SW2_RUMBLE_SIDE_LEFT);
                        } else if (b.pad_type == PadType::Right && stop_r) {
                            stop_targets.emplace_back(b.bridge_slot, SW2_RUMBLE_SIDE_RIGHT);
                        } else if (b.pad_type != PadType::Left && b.pad_type != PadType::Right &&
                                   (stop_l || stop_r)) {
                            stop_targets.emplace_back(b.bridge_slot, SW2_RUMBLE_SIDE_BOTH);
                        }
                    }
                }
                for (const auto& [s_slot, s_side] : stop_targets) {
                    sw2_bridge_submit_vibration(s_slot, s_side, 0.0f, 160.0f, 0.0f, 320.0f, 0,
                                                0.0f, now_us);
                    if (runtime) {
                        runtime->WakeRumbleSlot(s_slot);
                    }
                }
            }
        }

        const auto wait_ms = (any_optical_active && opt_base_cfg.smoothing_1000hz)
                                 ? std::chrono::milliseconds{1}
                                 : std::chrono::milliseconds{2};
        Common::StoppableTimedWait(st, wait_ms);
    }
}

std::vector<Common::ParamPackage> Switch2Native::GetInputDevices() const {
    std::vector<Common::ParamPackage> devices;
    std::scoped_lock lk{bindings_mutex};

    std::array<bool, MaxPorts> has_left{};
    std::array<bool, MaxPorts> has_right{};

    for (const auto& b : bindings) {
        if (!b.occupied) {
            continue;
        }
        auto param = MakeParamPackage(b.port, b.pad_type);
        const char* tr = (b.transport == SW2_TRANSPORT_USB) ? "USB" : "BLE";
        param.Set("display", fmt::format("{} {} ({})", b.name, b.port + 1, tr));
        devices.emplace_back(std::move(param));

        if (b.pad_type == PadType::Left && b.port < MaxPorts) {
            has_left[b.port] = true;
        } else if (b.pad_type == PadType::Right && b.port < MaxPorts) {
            has_right[b.port] = true;
        }
    }

    for (std::size_t port = 0; port < MaxPorts; ++port) {
        if (!has_left[port] || !has_right[port]) {
            continue;
        }
        auto dual_param = MakeParamPackage(port, PadType::Left);
        const auto right_param = MakeParamPackage(port, PadType::Right);
        dual_param.Set("display", fmt::format("Joy-Con 2 (Dual) {}", port + 1));
        dual_param.Set("guid2", right_param.Get("guid", ""));
        dual_param.Set("pad", std::to_string(static_cast<std::size_t>(PadType::Dual)));
        devices.emplace_back(std::move(dual_param));
    }

    return devices;
}

ButtonMapping Switch2Native::GetButtonMappingForDevice(const Common::ParamPackage& params) {
    static constexpr std::array<std::tuple<Settings::NativeButton::Values, int, bool>, 18>
        kStandardButtons{{
            {Settings::NativeButton::A, BtnA, true},
            {Settings::NativeButton::B, BtnB, true},
            {Settings::NativeButton::X, BtnX, true},
            {Settings::NativeButton::Y, BtnY, true},
            {Settings::NativeButton::DLeft, BtnLeft, false},
            {Settings::NativeButton::DUp, BtnUp, false},
            {Settings::NativeButton::DRight, BtnRight, false},
            {Settings::NativeButton::DDown, BtnDown, false},
            {Settings::NativeButton::L, BtnL, false},
            {Settings::NativeButton::R, BtnR, true},
            {Settings::NativeButton::ZL, BtnZL, false},
            {Settings::NativeButton::ZR, BtnZR, true},
            {Settings::NativeButton::Plus, BtnPlus, true},
            {Settings::NativeButton::Minus, BtnMinus, false},
            {Settings::NativeButton::Home, BtnHome, true},
            {Settings::NativeButton::Screenshot, BtnCapture, false},
            {Settings::NativeButton::LStick, BtnStickL, false},
            {Settings::NativeButton::RStick, BtnStickR, true},
        }};

    if (!params.Has("port")) {
        return {};
    }
    const std::size_t port = static_cast<std::size_t>(params.Get("port", 0));
    const auto req_pad = static_cast<PadType>(params.Get("pad", 0));

    ButtonMapping mapping;
    for (const auto& [native_btn, btn_id, is_right] : kStandardButtons) {
        const PadType target_pad =
            (req_pad == PadType::Dual) ? (is_right ? PadType::Right : PadType::Left) : req_pad;
        auto p = MakeParamPackage(port, target_pad);
        p.Set("button", btn_id);
        mapping.insert_or_assign(native_btn, std::move(p));
    }

    if (req_pad == PadType::Left || req_pad == PadType::Dual) {
        auto sl = MakeParamPackage(port, PadType::Left);
        auto sr = MakeParamPackage(port, PadType::Left);
        sl.Set("button", BtnSL_L);
        sr.Set("button", BtnSR_L);
        mapping.insert_or_assign(Settings::NativeButton::SLLeft, std::move(sl));
        mapping.insert_or_assign(Settings::NativeButton::SRLeft, std::move(sr));
    }
    if (req_pad == PadType::Right || req_pad == PadType::Dual) {
        auto sl = MakeParamPackage(port, PadType::Right);
        auto sr = MakeParamPackage(port, PadType::Right);
        sl.Set("button", BtnSL_R);
        sr.Set("button", BtnSR_R);
        mapping.insert_or_assign(Settings::NativeButton::SLRight, std::move(sl));
        mapping.insert_or_assign(Settings::NativeButton::SRRight, std::move(sr));
    }

    return mapping;
}

AnalogMapping Switch2Native::GetAnalogMappingForDevice(const Common::ParamPackage& params) {
    if (!params.Has("port")) {
        return {};
    }
    const std::size_t port = static_cast<std::size_t>(params.Get("port", 0));
    const auto req_pad = static_cast<PadType>(params.Get("pad", 0));
    const PadType left_pad = (req_pad == PadType::Dual) ? PadType::Left : req_pad;
    const PadType right_pad = (req_pad == PadType::Dual) ? PadType::Right : req_pad;

    AnalogMapping mapping;
    auto lstick = MakeParamPackage(port, left_pad);
    lstick.Set("axis_x", AxisLeftX);
    lstick.Set("axis_y", AxisLeftY);
    lstick.Set("deadzone", 0.05f);
    lstick.Set("range", 1.0f);
    mapping.insert_or_assign(Settings::NativeAnalog::LStick, std::move(lstick));

    auto rstick = MakeParamPackage(port, right_pad);
    rstick.Set("axis_x", AxisRightX);
    rstick.Set("axis_y", AxisRightY);
    rstick.Set("deadzone", 0.05f);
    rstick.Set("range", 1.0f);
    mapping.insert_or_assign(Settings::NativeAnalog::RStick, std::move(rstick));

    return mapping;
}

MotionMapping Switch2Native::GetMotionMappingForDevice(const Common::ParamPackage& params) {
    if (!params.Has("port")) {
        return {};
    }
    const std::size_t port = static_cast<std::size_t>(params.Get("port", 0));
    const auto req_pad = static_cast<PadType>(params.Get("pad", 0));
    const PadType left_pad = (req_pad == PadType::Dual) ? PadType::Left : req_pad;
    const PadType right_pad = (req_pad == PadType::Dual) ? PadType::Right : req_pad;

    MotionMapping mapping;
    auto m1 = MakeParamPackage(port, left_pad);
    m1.Set("motion", 0);
    mapping.insert_or_assign(Settings::NativeMotion::MotionLeft, std::move(m1));

    auto m2 = MakeParamPackage(port, right_pad);
    m2.Set("motion", 0);
    mapping.insert_or_assign(Settings::NativeMotion::MotionRight, std::move(m2));
    return mapping;
}

Common::Input::ButtonNames Switch2Native::GetUIName(const Common::ParamPackage& params) const {
    if (!params.Has("button")) {
        return Common::Input::ButtonNames::Engine;
    }
    switch (params.Get("button", -1)) {
    case BtnA:
        return Common::Input::ButtonNames::ButtonA;
    case BtnB:
        return Common::Input::ButtonNames::ButtonB;
    case BtnX:
        return Common::Input::ButtonNames::ButtonX;
    case BtnY:
        return Common::Input::ButtonNames::ButtonY;
    case BtnLeft:
        return Common::Input::ButtonNames::ButtonLeft;
    case BtnRight:
        return Common::Input::ButtonNames::ButtonRight;
    case BtnUp:
        return Common::Input::ButtonNames::ButtonUp;
    case BtnDown:
        return Common::Input::ButtonNames::ButtonDown;
    case BtnL:
        return Common::Input::ButtonNames::TriggerL;
    case BtnR:
        return Common::Input::ButtonNames::TriggerR;
    case BtnZL:
        return Common::Input::ButtonNames::TriggerZL;
    case BtnZR:
        return Common::Input::ButtonNames::TriggerZR;
    case BtnSL_L:
    case BtnSL_R:
        return Common::Input::ButtonNames::TriggerSL;
    case BtnSR_L:
    case BtnSR_R:
        return Common::Input::ButtonNames::TriggerSR;
    case BtnPlus:
        return Common::Input::ButtonNames::ButtonPlus;
    case BtnMinus:
        return Common::Input::ButtonNames::ButtonMinus;
    case BtnHome:
        return Common::Input::ButtonNames::ButtonHome;
    case BtnCapture:
        return Common::Input::ButtonNames::ButtonCapture;
    case BtnStickL:
        return Common::Input::ButtonNames::ButtonStickL;
    case BtnStickR:
        return Common::Input::ButtonNames::ButtonStickR;
    case BtnC:
        return Common::Input::ButtonNames::ButtonC;
    case BtnGL:
        return Common::Input::ButtonNames::ButtonGL;
    case BtnGR:
        return Common::Input::ButtonNames::ButtonGR;
    default:
        return Common::Input::ButtonNames::Value;
    }
}

void Switch2Native::TriggerActiveScan(std::uint32_t duration_ms) {
    EnsureRuntimeStarted();
    if (runtime) {
        runtime->TriggerActiveScan(duration_ms);
    }
}

void Switch2Native::StopScan() {
    if (runtime) {
        runtime->StopScan();
    } else {
        sw2_stop_scan();
    }
}

bool Switch2Native::IsScanning() const {
    return runtime ? runtime->IsScanning() : sw2_is_scanning();
}

std::uint32_t Switch2Native::GetScanReason() const {
    return runtime ? runtime->GetScanReason() : sw2_get_scan_reason();
}

std::uint32_t Switch2Native::GetScanRemainingMs() const {
    const std::uint64_t now = SteadyNowUs();
    return runtime ? runtime->GetScanRemainingMs(now) : sw2_bridge_get_scan_remaining_ms(now);
}

bool Switch2Native::IsAdapterAvailable() const {
    return !runtime || runtime->IsAdapterAvailable();
}

bool Switch2Native::HasStaleOsPairing() const {
    return runtime && runtime->HasStaleOsPairing();
}

void Switch2Native::BeginGyroCalibration() {
    pending_gyro_cal.store(true, std::memory_order_release);
}

void Switch2Native::BeginMagCalibration() {
    pending_mag_cal.store(true, std::memory_order_release);
}

std::string Switch2Native::GetCalibrationStatus() const {
    std::scoped_lock lk{cal_status_mutex};
    return cal_status_text;
}

void Switch2Native::ReloadLiveSettings() {
    if (runtime) {
        runtime->SetScanMode(static_cast<std::uint32_t>(
            std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2)));
        runtime->SetSleepOnSuspend(Settings::values.sw2_sleep_on_exit.GetValue());
        runtime->SetHostBondEnabled(Settings::values.sw2_bond_to_host.GetValue());
        runtime->SetBleBackend(static_cast<Sw2Bridge::BleBackendKind>(
            std::clamp(Settings::values.sw2_ble_backend.GetValue(), 0, 1)));
    } else {
        sw2_set_scan_mode(static_cast<std::uint32_t>(
            std::clamp(Settings::values.sw2_ble_scan_mode.GetValue(), 0, 2)));
    }
    if (Settings::values.sw2_auto_connect.GetValue()) {
        EnsureRuntimeStarted();
    }
    const auto hand_override = static_cast<Common::Input::MouseHandOverride>(
        std::clamp(Settings::values.sw2_mouse_hand_override.GetValue(), 0, 5));
    const auto mouse_source = static_cast<Common::Input::MouseSource>(
        std::clamp(Settings::values.switch2_mouse_source.GetValue(), 0, 3));
    const auto pc_cursor_mode = static_cast<Common::Input::PcMouseCursorMode>(
        std::clamp(Settings::values.switch2_pc_mouse_cursor_mode.GetValue(), 0, 1));
    auto& hub = Common::Input::JoyCon2MouseHub::Instance();
    hub.SetHandOverride(hand_override);
    hub.SetMouseSource(mouse_source);
    hub.SetPcCursorMode(pc_cursor_mode);
    hub.SetPcClickMappingEnabled(Settings::values.switch2_pc_mouse_click_map.GetValue());
    hub.SetPcWasdEnabled(Settings::values.switch2_pc_wasd_stick.GetValue());
    hub.SetSensorEnabled(Settings::values.sw2_mouse_enabled.GetValue() &&
                         hand_override != Common::Input::MouseHandOverride::Off);
    hub.SetSensitivityPercent(
        std::clamp(Settings::values.sw2_mouse_sensitivity.GetValue(), 1, 1000));
    hub.SetAllSlotConfigs(Common::Input::JoyCon2MouseHub::DeserializeSlotConfigs(
        Settings::values.sw2_mouse_slots_config.GetValue()));
    if (hub.HasAnyRawPcMouseSlotConfigured() ||
        Common::Input::GalaxyMouseModule::Instance().IsActiveForCurrentTitle()) {
        RawMouseManager::Instance().Start();
    }
    const int weak_pct = std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100);
    sw2_bridge_set_rumble_weak_boost(static_cast<float>(weak_pct) / 100.0f);
    pending_settings_reload.store(true, std::memory_order_release);
}

std::vector<Sw2DeviceInfo> Switch2Native::GetDeviceInfos() const {
    std::scoped_lock lk{bindings_mutex};
    std::vector<Sw2DeviceInfo> out;
    for (const auto& b : bindings) {
        if (!b.occupied) {
            continue;
        }
        out.push_back({
            .slot = b.bridge_slot,
            .port = b.port,
            .kind = b.kind,
            .transport = b.transport,
            .battery_percent = b.battery_percent,
            .charging = b.charging,
            .ci_ms = b.ci_ms,
            .polling_hz = b.polling_hz,
            .avg_gap_ms = b.avg_gap_ms,
            .worst_gap_ms = b.worst_gap_ms,
            .stalls_per_min = b.stalls_per_min,
            .on_surface = b.on_surface,
            .c_pressed = b.c_pressed,
            .name = b.name,
        });
    }
    return out;
}

void Switch2Native::PlayConnectionRumble(std::uint32_t slot, std::uint32_t side) {
    if (!runtime) {
        return;
    }
    const std::uint32_t gen = test_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (test_thread.joinable()) {
        test_thread.request_stop();
        test_thread.join();
    }
    test_thread = std::jthread([this, slot, side, gen](std::stop_token st) {
        Common::SetCurrentThreadName("Switch2ConnectRumble");
        sw2_bridge_set_test_mode(true);
        const auto running = [&] {
            return !st.stop_requested() &&
                   test_generation.load(std::memory_order_acquire) == gen;
        };
        const auto pulse = [&](int duration_ms) {
            const auto end =
                std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
            while (running() && std::chrono::steady_clock::now() < end) {
                sw2_bridge_submit_test_vibration(slot, side, 0.55f, 180.0f, 0.20f, 360.0f, 0,
                                                 1.0f, SteadyNowUs());
                runtime->WakeRumbleSlot(slot);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        };
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        if (running()) {
            pulse(90);
        }
        if (running()) {
            sw2_bridge_submit_test_vibration(slot, side, 0.0f, 160.0f, 0.0f, 320.0f, 0, 1.0f,
                                             SteadyNowUs());
            runtime->WakeRumbleSlot(slot);
            std::this_thread::sleep_for(std::chrono::milliseconds(70));
        }
        if (running()) {
            pulse(120);
        }
        sw2_bridge_stop_all_vibration(SteadyNowUs());
        runtime->WakeAllRumble();
        std::this_thread::sleep_for(std::chrono::milliseconds(85));
        sw2_bridge_set_test_mode(false);
    });
}

void Switch2Native::StopAllRumble() {
    test_generation.fetch_add(1, std::memory_order_acq_rel);
    sw2_bridge_set_test_mode(false);
    sw2_bridge_stop_all_vibration(SteadyNowUs());
    if (runtime) {
        runtime->WakeAllRumble();
    }
}

void Switch2Native::SleepAll() {
    StopAllRumble();
    if (runtime) {
        runtime->SleepAllControllers();
    }
}

std::string Switch2Native::GetDiagnosticsText() const {
    if (!runtime) {
        return "Switch 2 native runtime unavailable.";
    }
    return runtime->GetDiagnosticsText();
}

bool Switch2Native::HasConnectedController() const {
    std::scoped_lock lk{bindings_mutex};
    for (const auto& b : bindings) {
        if (b.occupied) {
            return true;
        }
    }
    return false;
}

std::string Switch2Native::GetStatusSummary() const {
    std::scoped_lock lk{bindings_mutex};
    std::string out;
    for (const auto& b : bindings) {
        if (!b.occupied) {
            continue;
        }
        if (!out.empty()) {
            out += ", ";
        }
        out += fmt::format("{} ({}, ci={:.1f}ms, {:.0f}Hz)", b.name,
                           b.transport == SW2_TRANSPORT_USB ? "USB" : "BLE", b.ci_ms, b.polling_hz);
    }
    return out;
}

bool Switch2Native::StartRumbleTest(Sw2RumbleTestKind kind) {
    struct Target {
        std::uint32_t slot;
        std::uint32_t side;
        const char* label;
        bool is_pro;
    };
    std::vector<Target> targets;
    {
        std::scoped_lock lk{bindings_mutex};
        for (const auto& b : bindings) {
            if (!b.occupied || (b.has_rumble == 0 && b.transport != SW2_TRANSPORT_USB)) {
                continue;
            }
            const bool is_l = b.pad_type == PadType::Left;
            const bool is_r = b.pad_type == PadType::Right;
            const bool is_pro = b.pad_type == PadType::Pro2 || b.pad_type == PadType::ThirdParty;
            switch (kind) {
            case Sw2RumbleTestKind::LeftSweep:
                if (is_l) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_LEFT, "L", false});
                }
                break;
            case Sw2RumbleTestKind::RightSweep:
                if (is_r) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_RIGHT, "R", false});
                }
                break;
            case Sw2RumbleTestKind::Pro2Sweep:
                if (is_pro) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_BOTH, "Pro2", true});
                }
                break;
            case Sw2RumbleTestKind::BothSyncSweep:
                if (is_l) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_LEFT, "L", false});
                } else if (is_r) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_RIGHT, "R", false});
                }
                break;
            case Sw2RumbleTestKind::Chime1Up:
            case Sw2RumbleTestKind::ChimeCoin:
            case Sw2RumbleTestKind::Checkup5Part:
                if (is_l) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_LEFT, "L", false});
                } else if (is_r) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_RIGHT, "R", false});
                } else if (is_pro) {
                    targets.push_back({b.bridge_slot, SW2_RUMBLE_SIDE_BOTH, "Pro2", true});
                }
                break;
            }
        }
    }
    if (targets.empty()) {
        LOG_WARNING(Input, "[SW2 Rumble Diag] {}: no matching Switch 2 controller connected",
                    TestKindName(kind));
        return false;
    }

    const std::uint32_t gen = test_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (test_thread.joinable()) {
        test_thread.request_stop();
        test_thread.join();
    }

    test_thread = std::jthread([this, kind, targets = std::move(targets), gen](std::stop_token st) {
        Common::SetCurrentThreadName("Switch2RumbleTest");
        for (const auto& t : targets) {
            sw2_bridge_reset_rumble_diagnostics(t.slot);
        }
        sw2_bridge_set_test_mode(true);

        const auto still_running = [&] {
            return !st.stop_requested() &&
                   test_generation.load(std::memory_order_acquire) == gen;
        };
        const auto live_gain_for = [](const Target& t) -> float {
            const int pct = std::clamp(
                t.is_pro ? Settings::values.switch2_pro2_rumble_strength.GetValue()
                         : Settings::values.switch2_jc2_rumble_strength.GetValue(),
                0, 150);
            const int weak =
                std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100);
            sw2_bridge_set_rumble_weak_boost(static_cast<float>(weak) / 100.0f);
            return static_cast<float>(pct) / 100.0f;
        };

        if (kind == Sw2RumbleTestKind::Chime1Up || kind == Sw2RumbleTestKind::ChimeCoin) {
            struct Note {
                float freq_hz;
                int dur_ms;
                int gap_ms;
            };
            const std::vector<Note> notes =
                (kind == Sw2RumbleTestKind::Chime1Up)
                    ? std::vector<Note>{{659.25f, 110, 20},  {783.99f, 110, 20},
                                        {1318.51f, 110, 20}, {1046.50f, 110, 20},
                                        {1174.66f, 110, 20}, {1567.98f, 220, 40}}
                    : std::vector<Note>{{987.77f, 95, 10}, {1318.51f, 360, 40}};

            for (const auto& note : notes) {
                if (!still_running()) {
                    break;
                }
                const auto note_end =
                    std::chrono::steady_clock::now() + std::chrono::milliseconds(note.dur_ms);
                while (still_running() && std::chrono::steady_clock::now() < note_end) {
                    const std::uint64_t now_us = SteadyNowUs();
                    for (const auto& t : targets) {
                        sw2_bridge_submit_test_vibration(t.slot, t.side, 0.70f, note.freq_hz,
                                                         0.35f, (std::min)(note.freq_hz * 2.0f, 3500.0f),
                                                         0, live_gain_for(t), now_us);
                        if (runtime) {
                            runtime->WakeRumbleSlot(t.slot);
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                if (note.gap_ms > 0 && still_running()) {
                    const std::uint64_t now_us = SteadyNowUs();
                    for (const auto& t : targets) {
                        sw2_bridge_submit_test_vibration(t.slot, t.side, 0.0f, 160.0f, 0.0f, 320.0f,
                                                         0, live_gain_for(t), now_us);
                        if (runtime) {
                            runtime->WakeRumbleSlot(t.slot);
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(note.gap_ms));
                }
            }
        } else if (kind == Sw2RumbleTestKind::Checkup5Part) {
            constexpr int kTotalMs = 3850;
            constexpr int kStepMs = 10;
            for (int ms = 0; ms < kTotalMs && still_running(); ms += kStepMs) {
                float la = 0.0f, lf = 160.0f, ha = 0.0f, hf = 320.0f;
                if (ms < 150) {
                    la = 0.7f;
                    lf = 160.0f;
                    ha = 0.7f;
                    hf = 320.0f;
                } else if (ms >= 300 && ms < 1100) {
                    const float p = static_cast<float>(ms - 300) / 800.0f;
                    la = 0.5f;
                    lf = 40.0f * std::pow(4.0f, p);
                } else if (ms >= 1200 && ms < 2400) {
                    static constexpr std::array<float, 4> kNotes{160.0f, 240.0f, 320.0f, 480.0f};
                    ha = 0.5f;
                    hf = kNotes[static_cast<std::size_t>((ms - 1200) / 300) % 4];
                } else if (ms >= 2500 && ms < 3700) {
                    static constexpr std::array<float, 4> kSteps{0.25f, 0.5f, 0.75f, 1.0f};
                    la = kSteps[static_cast<std::size_t>((ms - 2500) / 300) % 4];
                    lf = 160.0f;
                }
                const std::uint64_t now_us = SteadyNowUs();
                for (const auto& t : targets) {
                    sw2_bridge_submit_test_vibration(t.slot, t.side, la, lf, ha, hf, 0,
                                                     live_gain_for(t), now_us);
                    if (runtime) {
                        runtime->WakeRumbleSlot(t.slot);
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(kStepMs));
            }
        } else {
            constexpr int kTotalMs = 1500;
            constexpr int kStepMs = 10;
            for (int ms = 0; ms < kTotalMs && still_running(); ms += kStepMs) {
                const float frac = static_cast<float>(ms) / static_cast<float>(kTotalMs);
                const float env = std::sin(frac * 3.14159265f);
                const float lf_hz = 80.0f + 220.0f * frac;
                const float hf_hz = 200.0f + 400.0f * frac;
                const float lf_amp = 0.25f + 0.55f * env;
                const float hf_amp = 0.15f + 0.35f * env;
                const std::uint64_t now_us = SteadyNowUs();
                for (const auto& t : targets) {
                    sw2_bridge_submit_test_vibration(t.slot, t.side, lf_amp, lf_hz, hf_amp, hf_hz,
                                                     0, live_gain_for(t), now_us);
                    if (runtime) {
                        runtime->WakeRumbleSlot(t.slot);
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(kStepMs));
            }
        }

        sw2_bridge_stop_all_vibration(SteadyNowUs());
        if (runtime) {
            runtime->WakeAllRumble();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(85));
        sw2_bridge_set_test_mode(false);

        std::string summary;
        for (const auto& t : targets) {
            Sw2RumbleDiagnostics diag{};
            if (sw2_bridge_get_rumble_diagnostics(t.slot, &diag)) {
                if (!summary.empty()) {
                    summary += " | ";
                }
                const int pct = std::clamp(
                    t.is_pro ? Settings::values.switch2_pro2_rumble_strength.GetValue()
                             : Settings::values.switch2_jc2_rumble_strength.GetValue(),
                    0, 150);
                summary += FormatDiagLine(t.label, t.slot, pct, diag);
            }
        }
        LOG_INFO(Input, "[SW2 Rumble Diag] {} | {}", TestKindName(kind), summary);
    });
    return true;
}

bool Switch2Native::StartFinderMode(std::uint32_t slot, Sw2FinderMode mode,
                                    std::uint32_t duration_ms) {
    std::uint32_t target_kind = SW2_KIND_UNKNOWN;
    bool found = false;
    {
        std::scoped_lock lk{bindings_mutex};
        for (const auto& b : bindings) {
            if (!b.occupied || b.bridge_slot != slot) {
                continue;
            }
            if (b.kind == SW2_KIND_NSO_GAMECUBE || b.has_rumble == 0) {
                return false;
            }
            target_kind = b.kind;
            found = true;
            break;
        }
    }
    if (!found || mode == Sw2FinderMode::Idle) {
        return false;
    }

    const std::uint32_t gen = test_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (test_thread.joinable()) {
        test_thread.request_stop();
        test_thread.join();
    }

    finder_target_slot.store(slot, std::memory_order_release);
    finder_active.store(true, std::memory_order_release);

    test_thread = std::jthread([this, slot, target_kind, mode, duration_ms, gen](std::stop_token st) {
        Common::SetCurrentThreadName("Switch2Finder");
        Sw2FinderStateMachine sm{};
        const std::uint64_t t0 = SteadyNowUs();
        if (mode == Sw2FinderMode::Tap) {
            sm.StartTap(slot, target_kind, t0);
        } else if (mode == Sw2FinderMode::Hold) {
            sm.StartHold(slot, target_kind, t0);
        } else {
            sm.StartRing(slot, target_kind, duration_ms, t0);
        }

        const bool is_pro = Sw2FinderStateMachine::IsProKind(target_kind);
        sw2_bridge_set_test_mode(true);

        const auto still_connected = [this, slot]() -> bool {
            std::scoped_lock lk{bindings_mutex};
            for (const auto& b : bindings) {
                if (b.occupied && b.bridge_slot == slot) {
                    return true;
                }
            }
            return false;
        };

        const auto live_gain = [is_pro]() -> float {
            const int pct = std::clamp(
                is_pro ? Settings::values.switch2_pro2_rumble_strength.GetValue()
                       : Settings::values.switch2_jc2_rumble_strength.GetValue(),
                0, 150);
            const int weak =
                std::clamp(Settings::values.switch2_rumble_weak_boost.GetValue(), 0, 100);
            sw2_bridge_set_rumble_weak_boost(static_cast<float>(weak) / 100.0f);
            return static_cast<float>(pct) / 100.0f;
        };

        while (!st.stop_requested() && test_generation.load(std::memory_order_acquire) == gen) {
            const std::uint64_t now_us = SteadyNowUs();
            if (!still_connected()) {
                sm.NotifyDisconnected(slot, now_us);
            }
            const Sw2FinderSample sample = sm.Sample(now_us);
            if (sample.neutral_stop) {
                sw2_bridge_submit_test_vibration(sample.slot, sample.side, 0.0f, 160.0f, 0.0f,
                                                 320.0f, 0, live_gain(), now_us);
                if (runtime) {
                    runtime->WakeRumbleSlot(sample.slot);
                }
                break;
            }
            if (!sample.active) {
                break;
            }
            sw2_bridge_submit_test_vibration(sample.slot, sample.side, sample.low_amp,
                                             sample.low_freq, sample.high_amp, sample.high_freq, 0,
                                             live_gain(), now_us);
            if (runtime) {
                runtime->WakeRumbleSlot(sample.slot);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        const std::uint64_t stop_us = SteadyNowUs();
        sw2_bridge_submit_test_vibration(slot, Sw2FinderStateMachine::SideForKind(target_kind),
                                         0.0f, 160.0f, 0.0f, 320.0f, 0, 1.0f, stop_us);
        sw2_bridge_stop_all_vibration(stop_us);
        if (runtime) {
            runtime->WakeRumbleSlot(slot);
            runtime->WakeAllRumble();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        if (test_generation.load(std::memory_order_acquire) == gen) {
            sw2_bridge_set_test_mode(false);
            finder_active.store(false, std::memory_order_release);
        }
    });
    return true;
}

void Switch2Native::StopFinder() {
    if (!finder_active.load(std::memory_order_acquire)) {
        return;
    }
    test_generation.fetch_add(1, std::memory_order_acq_rel);
    finder_active.store(false, std::memory_order_release);
    if (test_thread.joinable()) {
        test_thread.request_stop();
        test_thread.join();
    }
    sw2_bridge_stop_all_vibration(SteadyNowUs());
    if (runtime) {
        runtime->WakeAllRumble();
    }
    sw2_bridge_set_test_mode(false);
}

bool Switch2Native::IsFinderActive() const {
    return finder_active.load(std::memory_order_acquire);
}

std::uint32_t Switch2Native::GetFinderTargetSlot() const {
    return finder_target_slot.load(std::memory_order_acquire);
}

}
